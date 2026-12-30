import assert from "node:assert/strict";
import { randomBytes } from "node:crypto";
import { test } from "node:test";

// 서울의 server.py 와 새 중계에 같은 시험을 돌린다.
const url = process.env.KASA_FACE_TEST_RELAY_URL ?? "ws://127.0.0.1:8788/socket";
const pairing = () => ({ room: randomBytes(16).toString("hex"), key: randomBytes(32).toString("hex") });

async function join(hello) {
  const socket = new WebSocket(url);
  const inbox = [];
  const waiting = [];
  const push = (value) => (waiting.length ? waiting.shift()(value) : inbox.push(value));
  socket.onmessage = (event) => {
    const value = JSON.parse(event.data);
    if (value.type !== "keepalive") push(value);
  };
  socket.onclose = (event) => push({ closed: event.code });
  await new Promise((resolve, reject) => {
    socket.onopen = resolve;
    socket.onerror = () => reject(new Error("연결 실패"));
  });
  if (hello) socket.send(JSON.stringify(hello));
  return { socket, next: () => (inbox.length ? Promise.resolve(inbox.shift()) : new Promise((resolve) => waiting.push(resolve))) };
}

test("등록한 폰의 얼굴값과 확인 응답이 오가고 끊김을 알린다", async () => {
  const pair = pairing();
  const host = await join({ ...pair, role: "host" });
  assert.deepEqual(await host.next(), { type: "ready", role: "host" });
  const denied = await join({ ...pair, key: "c".repeat(64), role: "phone" });
  assert.deepEqual(await denied.next(), { closed: 4403 });
  const phone = await join({ ...pair, role: "phone" });
  assert.deepEqual(await phone.next(), { type: "ready", role: "phone" });
  assert.deepEqual(await host.next(), { type: "peer", connected: true });
  const frame = { version: 1, sequence: 1, type: "frame", tracked: true };
  phone.socket.send(JSON.stringify(frame));
  assert.deepEqual(await host.next(), frame);
  host.socket.send(JSON.stringify({ type: "ack", sequence: 1 }));
  assert.deepEqual(await phone.next(), { type: "ack", sequence: 1 });
  phone.socket.close();
  assert.deepEqual(await host.next(), { type: "peer", connected: false });
  host.socket.close();
});

test("수신기가 없거나 폰이 이미 있으면 거절하고 수신기가 나가면 폰도 닫는다", async () => {
  const pair = pairing();
  const offline = await join({ ...pair, role: "phone" });
  assert.deepEqual(await offline.next(), { closed: 4404 });
  const host = await join({ ...pair, role: "host" });
  await host.next();
  const first = await join({ ...pair, role: "phone" });
  await first.next();
  await host.next();
  const second = await join({ ...pair, role: "phone" });
  assert.deepEqual(await second.next(), { closed: 4409 });
  const otherHost = await join({ ...pair, role: "host" });
  assert.deepEqual(await otherHost.next(), { closed: 4409 });
  host.socket.close();
  assert.deepEqual(await first.next(), { closed: 4404 });
});

test("인사가 없거나 형식이 틀린 연결을 닫는다", async () => {
  const silent = await join();
  assert.deepEqual(await silent.next(), { closed: 4403 });
  const pair = pairing();
  const host = await join({ ...pair, role: "host" });
  await host.next();
  const phone = await join({ ...pair, role: "phone" });
  await phone.next();
  phone.socket.send(JSON.stringify({ version: 2, sequence: 1, type: "frame" }));
  assert.deepEqual(await phone.next(), { closed: 4403 });
  host.socket.close();
});
