export default {
  fetch(request, env) {
    const { pathname } = new URL(request.url);
    if (pathname === "/health") return Response.json({ ok: true, service: "kasa-face-relay", version: 1 });
    if (pathname !== "/socket") return new Response("Not Found", { status: 404 });
    if (request.headers.get("Upgrade")?.toLowerCase() !== "websocket") return new Response("Upgrade Required", { status: 426 });
    return env.RELAY.getByName("relay").fetch(request);
  },
};
