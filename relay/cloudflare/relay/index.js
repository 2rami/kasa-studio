import { DurableObject } from "cloudflare:workers";
import { createHash, timingSafeEqual } from "node:crypto";

const MAX_CONNECTIONS = 128;
const MAX_PER_ADDRESS = 8;
const MAX_ROOMS = 64;
const MAX_FAILURES = 12;
const MAX_MESSAGES_PER_SECOND = 90;
const HELLO_MS = 5000;
const KEEPALIVE_MS = 20000;
// 이만큼 조용한 자리는 같은 열쇠를 가진 새 연결에 내준다. 서버가 프로토콜 ping 을 보낼 수 없어
// 망을 갈아탄 폰의 옛 연결이 살아 있는 것처럼 남기 때문이다.
const SILENT_MS = 10000;

const sameDigest = (a, b) => timingSafeEqual(Buffer.from(a, "hex"), Buffer.from(b, "hex"));

export class FaceRelay extends DurableObject {
  constructor(ctx, env) {
    super(ctx, env);
    this.rooms = new Map();
    this.states = new Map();
    this.failures = new Map();
    for (const socket of ctx.getWebSockets()) {
      const state = { ...socket.deserializeAttachment(), seen: 0, recent: [] };
      if (state.role) this.seat(socket, state);
      else this.states.set(socket, state);
    }
  }

  async fetch(request) {
    const address = request.headers.get("CF-Connecting-IP") ?? "unknown";
    const open = (tag) => this.ctx.getWebSockets(tag).filter((socket) => socket.readyState === WebSocket.OPEN).length;
    if (open(address) >= MAX_PER_ADDRESS || open() >= MAX_CONNECTIONS || this.recentFailures(address).length >= MAX_FAILURES) {
      return new Response("Too Many Requests", { status: 429 });
    }
    const { 0: client, 1: socket } = new WebSocketPair();
    const now = Date.now();
    this.ctx.acceptWebSocket(socket, [address]);
    socket.serializeAttachment({ address, at: now });
    this.states.set(socket, { address, at: now, seen: now, recent: [] });
    const alarm = await this.ctx.storage.getAlarm();
    if (alarm === null || alarm > now + HELLO_MS) await this.ctx.storage.setAlarm(now + HELLO_MS);
    return new Response(null, { status: 101, webSocket: client });
  }

  webSocketMessage(socket, text) {
    const state = this.states.get(socket);
    if (!state || typeof text !== "string") return;
    if (text.length > 16384) return this.drop(socket, 1009, "message too big");
    let packet;
    try {
      packet = JSON.parse(text);
    } catch {
      return this.fail(socket);
    }
    if (typeof packet !== "object" || packet === null) return this.fail(socket);
    if (!state.role) return this.join(socket, state, packet);

    const now = Date.now();
    state.seen = now;
    state.recent = state.recent.filter((at) => now - at <= 1000);
    state.recent.push(now);
    if (state.recent.length > MAX_MESSAGES_PER_SECOND) return this.drop(socket, 4429, "rate limit");

    const room = this.rooms.get(state.room);
    const kind = packet.type ?? "frame";
    if (state.role === "phone" && (kind === "frame" || kind === "stop")) {
      if (packet.version !== 1 || !Number.isInteger(packet.sequence) || text.length > 8192) return this.fail(socket);
      this.send(room.host, text);
    } else if (state.role === "host" && kind === "ack") {
      this.send(room.phone, text);
    } else {
      this.fail(socket);
    }
  }

  webSocketClose(socket) {
    this.leave(socket);
  }

  webSocketError(socket) {
    this.leave(socket);
  }

  // 인사가 없는 연결은 닫는다. 자리에 앉은 연결에는 앱이 모르는 종류라 버리는 글을 보내,
  // 프로토콜 ping 대신 공유기와 URLSession 의 유휴 끊김을 막는다.
  async alarm() {
    const now = Date.now();
    let next = now + KEEPALIVE_MS;
    for (const [socket, state] of [...this.states]) {
      if (state.role) this.send(socket, '{"type":"keepalive"}');
      else if (now - state.at >= HELLO_MS) this.fail(socket);
      else next = Math.min(next, state.at + HELLO_MS);
    }
    if (this.states.size) await this.ctx.storage.setAlarm(next);
  }

  join(socket, state, { room: id, key, role }) {
    if (!/^[a-f0-9]{32}$/.test(id) || !/^[a-f0-9]{64}$/.test(key) || (role !== "host" && role !== "phone")) return this.fail(socket);
    const digest = createHash("sha256").update(key).digest("hex");
    const room = this.rooms.get(id);
    if (room && !sameDigest(room.digest, digest)) return this.fail(socket);
    if (role === "phone" && !room) return this.drop(socket, 4404, "receiver offline");
    const seated = room?.[role];
    if (seated) {
      if (Date.now() - this.states.get(seated).seen < SILENT_MS) {
        return this.drop(socket, 4409, role === "host" ? "receiver already connected" : "phone already connected");
      }
      this.drop(seated, 4409, "replaced");
    }
    if (role === "host" && this.rooms.size >= MAX_ROOMS) return this.drop(socket, 4429, "capacity");
    socket.serializeAttachment({ room: id, role, digest, address: state.address });
    this.seat(socket, { ...state, room: id, role, digest });
    if (role === "phone") this.send(this.rooms.get(id).host, '{"type":"peer","connected":true}');
    this.send(socket, JSON.stringify({ type: "ready", role }));
  }

  seat(socket, state) {
    this.states.set(socket, state);
    const room = this.rooms.get(state.room) ?? { digest: state.digest };
    room[state.role] = socket;
    this.rooms.set(state.room, room);
  }

  leave(socket) {
    const state = this.states.get(socket);
    if (!state) return;
    this.states.delete(socket);
    const room = this.rooms.get(state.room);
    if (!room || room[state.role] !== socket) return;
    if (state.role === "host") {
      this.rooms.delete(state.room);
      if (room.phone) this.drop(room.phone, 4404, "receiver offline");
    } else {
      room.phone = undefined;
      this.send(room.host, '{"type":"peer","connected":false}');
    }
  }

  send(socket, text) {
    if (!socket) return;
    try {
      socket.send(text);
    } catch {
      this.leave(socket);
    }
  }

  drop(socket, code, reason) {
    this.leave(socket);
    try {
      socket.close(code, reason);
    } catch {
      // 이미 끊긴 연결이다.
    }
  }

  fail(socket) {
    const address = this.states.get(socket)?.address;
    if (address) this.failures.set(address, [...this.recentFailures(address), Date.now()]);
    this.drop(socket, 4403, "invalid connection");
  }

  recentFailures(address) {
    const recent = (this.failures.get(address) ?? []).filter((at) => Date.now() - at <= 60000);
    if (!recent.length) this.failures.delete(address);
    return recent;
  }
}

export default {
  fetch() {
    return new Response("Not Found", { status: 404 });
  },
};
