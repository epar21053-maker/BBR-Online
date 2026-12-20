import { createServer } from "node:http";
import { readFile } from "node:fs/promises";
import { randomInt, randomUUID } from "node:crypto";
import { WebSocketServer, WebSocket } from "ws";

const PORT = Number(process.env.PORT || 8080);
const MAX_ROOM_SIZE = 2;
const MAX_CONNECTIONS = Number(process.env.MAX_CONNECTIONS || 1000);
const MAX_ROOMS = Number(process.env.MAX_ROOMS || 500);
const MESSAGE_RATE = Number(process.env.MESSAGE_RATE || 60);
const MESSAGE_BURST = Number(process.env.MESSAGE_BURST || 120);
const ALPHABET = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
const FLOAT_INPUT_ACTIONS = new Set(["Steering", "DirectSteering", "Throttle", "Brake", "PowerUp"]);
const BUTTON_INPUT_ACTIONS = new Set(["PowerSlide", "UseAbility"]);
const rooms = new Map();
const clients = new Map();

function send(ws, type, payload = {}) {
  if (ws.readyState === WebSocket.OPEN) ws.send(JSON.stringify({ type, ...payload }));
}
function fail(ws, code, message) { send(ws, "error", { code, message }); }
function roomCode() {
  for (let n = 0; n < 30; n++) {
    let code = "";
    for (let i = 0; i < 6; i++) code += ALPHABET[randomInt(ALPHABET.length)];
    if (!rooms.has(code)) return code;
  }
  throw new Error("Room code allocation failed");
}
function broadcast(room, type, payload, except = null) {
  for (const p of room.players.values()) if (p.id !== except) send(p.ws, type, payload);
}
function cleanName(value) {
  return typeof value === "string" ? value.trim().replace(/[<>\u0000-\u001f]/g, "").slice(0, 20) || "Player" : "Player";
}
function makePlayer(id, ws, name) {
  return {
    id, ws, name,
    state: null, actions: null,
    stateSeq: 0, inputSeq: 0,
    stateUpdatedAt: 0, inputUpdatedAt: 0
  };
}
function publicPlayer(player) {
  return {
    id: player.id,
    name: player.name,
    state: player.state,
    actions: player.actions,
    stateSeq: player.stateSeq,
    inputSeq: player.inputSeq,
    stateUpdatedAt: player.stateUpdatedAt,
    inputUpdatedAt: player.inputUpdatedAt
  };
}
function leave(ws) {
  const s = clients.get(ws);
  if (!s) return;
  clients.delete(ws);
  const room = rooms.get(s.roomCode);
  if (!room) return;
  room.players.delete(s.playerId);
  broadcast(room, "player_left", { playerId: s.playerId });
  if (!room.players.size) rooms.delete(room.code);
  else {
    room.status = "waiting";
    broadcast(room, "room_status", { status: "waiting", players: room.players.size });
  }
}
function number(v) { return typeof v === "number" && Number.isFinite(v) && Math.abs(v) <= 100000; }
function cleanState(s) {
  if (!s || typeof s !== "object") return null;
  const keys = ["x", "y", "z", "rotation", "speed"];
  if (!keys.every(k => number(s[k]))) return null;
  return Object.fromEntries(keys.map(k => [k, s[k]]));
}
function cleanInputActions(actions) {
  if (!actions || typeof actions !== "object" || Array.isArray(actions)) return null;
  const keys = Object.keys(actions);
  const requiredKeys = [...FLOAT_INPUT_ACTIONS, ...BUTTON_INPUT_ACTIONS];
  if (keys.length !== requiredKeys.length ||
      requiredKeys.some(key => !Object.prototype.hasOwnProperty.call(actions, key)) ||
      keys.some(key => !FLOAT_INPUT_ACTIONS.has(key) && !BUTTON_INPUT_ACTIONS.has(key))) return null;

  const clean = {};
  for (const key of keys) {
    const value = actions[key];
    if (FLOAT_INPUT_ACTIONS.has(key)) {
      if (typeof value !== "number" || !Number.isFinite(value) || value < -1 || value > 1) return null;
      clean[key] = value;
    } else {
      if (typeof value !== "boolean") return null;
      clean[key] = value;
    }
  }
  return clean;
}
function cleanEvent(e) {
  const allowed = new Set(["ready", "start", "checkpoint", "item", "finish"]);
  if (!e || typeof e.kind !== "string" || !allowed.has(e.kind)) return null;
  return { kind: e.kind, ...(typeof e.value === "string" ? { value: e.value.slice(0, 64) } : {}) };
}
function handle(ws, msg) {
  const s = clients.get(ws);
  if (msg.type === "create_room") {
    if (s) return fail(ws, "ALREADY_IN_ROOM", "Leave the current room first");
    if (rooms.size >= MAX_ROOMS) return fail(ws, "SERVER_BUSY", "Room capacity reached; try again later");
    const id = randomUUID(), code = roomCode();
    const room = { code, status: "waiting", players: new Map() };
    room.players.set(id, makePlayer(id, ws, cleanName(msg.name)));
    rooms.set(code, room);
    clients.set(ws, { roomCode: code, playerId: id });
    return send(ws, "room_created", { roomCode: code, playerId: id, maxPlayers: MAX_ROOM_SIZE });
  }
  if (msg.type === "join_room") {
    if (s) return fail(ws, "ALREADY_IN_ROOM", "Leave the current room first");
    const code = String(msg.roomCode || "").trim().toUpperCase(), room = rooms.get(code);
    if (!room) return fail(ws, "ROOM_NOT_FOUND", "Room does not exist");
    if (room.players.size >= MAX_ROOM_SIZE) return fail(ws, "ROOM_FULL", "Room is full");
    const id = randomUUID(), name = cleanName(msg.name);
    room.players.set(id, makePlayer(id, ws, name));
    clients.set(ws, { roomCode: code, playerId: id });
    // Include cached snapshots so a late joiner can reconstruct both cars
    // immediately instead of waiting for the next input/state tick.
    send(ws, "room_joined", {
      roomCode: code,
      playerId: id,
      players: [...room.players.values()].map(publicPlayer),
      serverTime: Date.now()
    });
    broadcast(room, "player_joined", { player: publicPlayer(room.players.get(id)) }, id);
    if (room.players.size === MAX_ROOM_SIZE) {
      room.status = "ready";
      broadcast(room, "room_status", { status: "ready", players: room.players.size });
    }
    return;
  }
  if (!s) return fail(ws, "NOT_IN_ROOM", "Create or join a room first");
  const room = rooms.get(s.roomCode);
  if (!room) return fail(ws, "ROOM_NOT_FOUND", "Room no longer exists");
  if (msg.type === "player_state") {
    const state = cleanState(msg.state);
    if (!state) return fail(ws, "INVALID_STATE", "Expected finite x, y, z, rotation and speed values");
    const player = room.players.get(s.playerId);
    const serverTime = Date.now();
    player.state = state;
    player.stateSeq += 1;
    player.stateUpdatedAt = serverTime;
    return broadcast(room, "player_state", {
      playerId: s.playerId, state, sequence: player.stateSeq,
      sentAt: serverTime, serverTime
    }, s.playerId);
  }
  if (msg.type === "input_state") {
    const actions = cleanInputActions(msg.actions);
    if (!actions) return fail(ws, "INVALID_INPUT", "Expected known action names with normalized float or boolean values");
    const player = room.players.get(s.playerId);
    const serverTime = Date.now();
    player.actions = actions;
    player.inputSeq += 1;
    player.inputUpdatedAt = serverTime;
    return broadcast(room, "input_state", {
      playerId: s.playerId, actions, sequence: player.inputSeq,
      sentAt: serverTime, serverTime
    }, s.playerId);
  }
  if (msg.type === "race_event") {
    const event = cleanEvent(msg.event);
    if (!event) return fail(ws, "INVALID_EVENT", "Unsupported race event");
    return broadcast(room, "race_event", { playerId: s.playerId, event, sentAt: Date.now() }, s.playerId);
  }
  if (msg.type === "leave_room") {
    leave(ws);
    return send(ws, "left_room");
  }
  fail(ws, "UNKNOWN_MESSAGE", "Unsupported message type");
}

const server = createServer(async (req, res) => {
  const pathname = new URL(req.url || "/", "http://localhost").pathname;
  // Public test-room links should open the same lobby as the root URL.
  if (pathname === "/" || pathname === "/index.html" || pathname === "/test-room" || pathname === "/test-room/" || pathname === "/test") {
    try {
      const page = await readFile(new URL("./lobby.html", import.meta.url));
      res.writeHead(200, { "content-type": "text/html; charset=utf-8", "cache-control": "no-store" });
      return res.end(page);
    } catch (error) {
      console.error("Lobby page could not be read", error);
      res.writeHead(500); return res.end("Lobby unavailable");
    }
  }
  if (req.url === "/health") {
    res.writeHead(200, { "content-type": "application/json" });
    return res.end(JSON.stringify({ ok: true, service: "bbr-online-server", rooms: rooms.size, clients: clients.size }));
  }
  res.writeHead(404); res.end("Not found");
});
const wss = new WebSocketServer({ noServer: true, maxPayload: 16384, perMessageDeflate: false });
server.on("upgrade", (req, socket, head) => {
  if (req.url !== "/ws") { socket.write("HTTP/1.1 404 Not Found\r\n\r\n"); return socket.destroy(); }
  wss.handleUpgrade(req, socket, head, ws => wss.emit("connection", ws, req));
});
wss.on("connection", ws => {
  if (wss.clients.size > MAX_CONNECTIONS) { ws.close(1013, "Server capacity reached"); return; }
  ws.isAlive = true;
  ws.rateTokens = MESSAGE_BURST;
  ws.rateUpdatedAt = Date.now();
  ws.on("pong", () => { ws.isAlive = true; });
  ws.on("message", data => {
    const now = Date.now();
    const elapsed = Math.max(0, now - ws.rateUpdatedAt) / 1000;
    ws.rateTokens = Math.min(MESSAGE_BURST, ws.rateTokens + elapsed * MESSAGE_RATE);
    ws.rateUpdatedAt = now;
    if (ws.rateTokens < 1) { fail(ws, "RATE_LIMITED", "Too many messages; slow down"); return; }
    ws.rateTokens -= 1;
    try {
      if (data.length > 16384) throw new Error("Message too large");
      const msg = JSON.parse(data.toString());
      if (!msg || typeof msg.type !== "string") throw new Error("Invalid message");
      handle(ws, msg);
    } catch (e) { fail(ws, "BAD_MESSAGE", e.message || "Invalid message"); }
  });
  ws.on("close", () => leave(ws));
  ws.on("error", () => leave(ws));
});
const timer = setInterval(() => {
  for (const ws of wss.clients) {
    if (!ws.isAlive) { ws.terminate(); continue; }
    ws.isAlive = false; ws.ping();
  }
}, 30000);
server.listen(PORT, "0.0.0.0", () => console.log(`BBR Online server listening on :${PORT}`));
function shutdown() {
  clearInterval(timer);
  for (const ws of wss.clients) ws.close(1001, "Server shutting down");
  server.close(() => process.exit(0));
}
process.on("SIGTERM", shutdown);
process.on("SIGINT", shutdown);
