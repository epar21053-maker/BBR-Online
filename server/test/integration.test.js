import test from "node:test";
import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import { createServer } from "node:net";
import WebSocket from "ws";
import vm from "node:vm";

async function freePort() {
  const probe = createServer();
  await new Promise((resolve, reject) => probe.listen(0, "127.0.0.1", resolve).once("error", reject));
  const port = probe.address().port;
  await new Promise((resolve, reject) => probe.close(error => error ? reject(error) : resolve()));
  return port;
}

function waitMessage(ws, predicate = () => true, timeoutMs = 5000) {
  return new Promise((resolve, reject) => {
    const timer = setTimeout(() => {
      ws.off("message", onMessage);
      reject(new Error("Timed out waiting for WebSocket message"));
    }, timeoutMs);
    function onMessage(raw) {
      let message;
      try { message = JSON.parse(raw.toString()); } catch { return; }
      if (!predicate(message)) return;
      clearTimeout(timer);
      ws.off("message", onMessage);
      resolve(message);
    }
    ws.on("message", onMessage);
  });
}

async function connect(url) {
  const ws = new WebSocket(url);
  await new Promise((resolve, reject) => {
    ws.once("open", resolve);
    ws.once("error", reject);
  });
  return ws;
}

test("two clients can create a room and exchange validated race messages", async t => {
  const port = await freePort();
  const child = spawn(process.execPath, ["src/index.js"], {
    cwd: process.cwd(),
    env: { ...process.env, PORT: String(port) },
    stdio: "ignore"
  });
  t.after(async () => {
    if (child.exitCode === null) {
      child.kill("SIGTERM");
      await new Promise(resolve => child.once("exit", resolve));
    }
  });

  let healthy = false;
  for (let attempt = 0; attempt < 50; attempt++) {
    try {
      const response = await fetch(`http://127.0.0.1:${port}/health`);
      if (response.ok) { healthy = true; break; }
    } catch {}
    await new Promise(resolve => setTimeout(resolve, 100));
  }
  assert.equal(healthy, true, "server should expose /health");

  const lobbyResponse = await fetch(`http://127.0.0.1:${port}/`);
  assert.equal(lobbyResponse.status, 200, "server should serve the browser lobby");
  assert.match(lobbyResponse.headers.get("content-type") || "", /text\/html/);
  const lobbyHtml = await lobbyResponse.text();
  assert.match(lobbyHtml, /BBR ONLINE \/ TEST LOBBY/);
  assert.match(lobbyHtml, /id="network-controls"/);
  assert.match(lobbyHtml, /id="remote-values"/);
  const inlineScript = lobbyHtml.match(/<script>([\\s\\S]*?)<\\/script>/)?.[1];
  assert.ok(inlineScript, "lobby should contain its client script");
  assert.doesNotThrow(() => new vm.Script(inlineScript), "lobby client script should parse");

  const a = await connect(`ws://127.0.0.1:${port}/ws`);
  const b = await connect(`ws://127.0.0.1:${port}/ws`);
  t.after(() => { a.close(); b.close(); });

  const createdWait = waitMessage(a, m => m.type === "room_created");
  a.send(JSON.stringify({ type: "create_room", name: "Driver A" }));
  const created = await createdWait;
  assert.match(created.roomCode, /^[A-HJ-NP-Z2-9]{6}$/);

  const initialState = { x: 11, y: 2, z: -4, rotation: 90, speed: 37 };
  const initialActions = {
    Steering: -0.25,
    DirectSteering: 0.1,
    Throttle: 0.7,
    Brake: 0,
    PowerUp: 0,
    PowerSlide: false,
    UseAbility: false
  };
  a.send(JSON.stringify({ type: "player_state", state: initialState }));
  a.send(JSON.stringify({ type: "input_state", actions: initialActions }));

  const joinedWait = waitMessage(b, m => m.type === "room_joined");
  const joinedAWait = waitMessage(a, m => m.type === "player_joined");
  const statusWait = waitMessage(a, m => m.type === "room_status" && m.status === "ready");
  b.send(JSON.stringify({ type: "join_room", roomCode: created.roomCode, name: "Driver B" }));
  const joined = await joinedWait;
  assert.equal(joined.players.length, 2);
  const hostSnapshot = joined.players.find(player => player.id === created.playerId);
  assert.deepEqual(hostSnapshot.state, initialState);
  assert.deepEqual(hostSnapshot.actions, initialActions);
  assert.equal(hostSnapshot.stateSeq, 1);
  assert.equal(hostSnapshot.inputSeq, 1);
  assert.ok(hostSnapshot.stateUpdatedAt > 0);
  assert.ok(hostSnapshot.inputUpdatedAt > 0);
  await joinedAWait;
  await statusWait;

  const stateWait = waitMessage(b, m => m.type === "player_state");
  a.send(JSON.stringify({ type: "player_state", state: { x: 1, y: 2, z: 3, rotation: 90, speed: 42 } }));
  const state = await stateWait;
  assert.equal(state.playerId, created.playerId);
  assert.deepEqual(state.state, { x: 1, y: 2, z: 3, rotation: 90, speed: 42 });
  assert.equal(state.sequence, 2);
  assert.ok(state.serverTime > 0);

  const inputActions = {
    Steering: 0.35,
    DirectSteering: -0.1,
    Throttle: 0.8,
    Brake: 0,
    PowerUp: 0.5,
    PowerSlide: false,
    UseAbility: true
  };
  const inputWait = waitMessage(b, m => m.type === "input_state");
  a.send(JSON.stringify({ type: "input_state", actions: inputActions }));
  const input = await inputWait;
  assert.equal(input.playerId, created.playerId);
  assert.deepEqual(input.actions, inputActions);
  assert.equal(input.sequence, 2);
  assert.ok(input.serverTime > 0);

  const invalidInputWait = waitMessage(a, m => m.type === "error" && m.code === "INVALID_INPUT");
  a.send(JSON.stringify({ type: "input_state", actions: { Steering: 1.5 } }));
  await invalidInputWait;

  const partialInputWait = waitMessage(a, m => m.type === "error" && m.code === "INVALID_INPUT");
  a.send(JSON.stringify({ type: "input_state", actions: { Steering: 0.2 } }));
  await partialInputWait;

  const unknownInputWait = waitMessage(a, m => m.type === "error" && m.code === "INVALID_INPUT");
  a.send(JSON.stringify({ type: "input_state", actions: { Nitro: 1 } }));
  await unknownInputWait;

  const eventWait = waitMessage(b, m => m.type === "race_event");
  a.send(JSON.stringify({ type: "race_event", event: { kind: "checkpoint", value: "cp-1" } }));
  const event = await eventWait;
  assert.deepEqual(event.event, { kind: "checkpoint", value: "cp-1" });

  const invalidWait = waitMessage(a, m => m.type === "error" && m.code === "INVALID_STATE");
  a.send(JSON.stringify({ type: "player_state", state: { x: "bad", y: 0, z: 0, rotation: 0, speed: 0 } }));
  await invalidWait;
});


test("per-client token bucket rejects message bursts", async t => {
  const port = await freePort();
  const child = spawn(process.execPath, ["src/index.js"], {
    cwd: process.cwd(),
    env: { ...process.env, PORT: String(port), MESSAGE_RATE: "1", MESSAGE_BURST: "1" },
    stdio: "ignore"
  });
  t.after(async () => {
    if (child.exitCode === null) {
      child.kill("SIGTERM");
      await new Promise(resolve => child.once("exit", resolve));
    }
  });

  let healthy = false;
  for (let attempt = 0; attempt < 50; attempt++) {
    try {
      const response = await fetch(`http://127.0.0.1:${port}/health`);
      if (response.ok) { healthy = true; break; }
    } catch {}
    await new Promise(resolve => setTimeout(resolve, 100));
  }
  assert.equal(healthy, true, "server should start");

  const ws = await connect(`ws://127.0.0.1:${port}/ws`);
  t.after(() => ws.close());

  const firstWait = waitMessage(ws, m => m.type === "error" && m.code === "NOT_IN_ROOM");
  ws.send(JSON.stringify({ type: "player_state", state: { x: 0, y: 0, z: 0, rotation: 0, speed: 0 } }));
  await firstWait;

  const limitedWait = waitMessage(ws, m => m.type === "error" && m.code === "RATE_LIMITED");
  ws.send(JSON.stringify({ type: "player_state", state: { x: 0, y: 0, z: 0, rotation: 0, speed: 0 } }));
  await limitedWait;
});


test("room enforces two-player capacity and reopens its slot after disconnect", async t => {
  const port = await freePort();
  const child = spawn(process.execPath, ["src/index.js"], {
    cwd: process.cwd(),
    env: { ...process.env, PORT: String(port) },
    stdio: "ignore"
  });
  t.after(async () => {
    if (child.exitCode === null) {
      child.kill("SIGTERM");
      await new Promise(resolve => child.once("exit", resolve));
    }
  });

  let healthy = false;
  for (let attempt = 0; attempt < 50; attempt++) {
    try {
      const response = await fetch(`http://127.0.0.1:${port}/health`);
      if (response.ok) { healthy = true; break; }
    } catch {}
    await new Promise(resolve => setTimeout(resolve, 100));
  }
  assert.equal(healthy, true, "server should start");

  const host = await connect(`ws://127.0.0.1:${port}/ws`);
  const guest = await connect(`ws://127.0.0.1:${port}/ws`);
  const waiting = await connect(`ws://127.0.0.1:${port}/ws`);
  t.after(() => { host.close(); guest.close(); waiting.close(); });

  const createdWait = waitMessage(host, m => m.type === "room_created");
  host.send(JSON.stringify({ type: "create_room", name: "Host" }));
  const created = await createdWait;

  const joinedWait = waitMessage(guest, m => m.type === "room_joined");
  guest.send(JSON.stringify({ type: "join_room", roomCode: created.roomCode, name: "Guest" }));
  await joinedWait;

  const fullWait = waitMessage(waiting, m => m.type === "error" && m.code === "ROOM_FULL");
  waiting.send(JSON.stringify({ type: "join_room", roomCode: created.roomCode, name: "Waiting" }));
  await fullWait;

  const leftWait = waitMessage(host, m => m.type === "player_left");
  const statusWait = waitMessage(host, m => m.type === "room_status" && m.status === "waiting");
  guest.close();
  await leftWait;
  await statusWait;

  const rejoinedWait = waitMessage(waiting, m => m.type === "room_joined");
  waiting.send(JSON.stringify({ type: "join_room", roomCode: created.roomCode, name: "Waiting" }));
  await rejoinedWait;
});
