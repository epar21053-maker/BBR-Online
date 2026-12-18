# BBR Online

Experimental online-multiplayer compatibility project for **Beach Buggy Racing (mobile, BBR1)**.

> Status: foundation only. This repository does not yet contain a modified game APK or a working in-game multiplayer patch.

## Goal

Allow two Android players, each running their own copy of BBR1, to join the same online race. First milestone: reliable room/session transport. Game integration follows only after inspecting the exact installed build and verifying its existing local multiplayer/network interfaces.

## Layout

- `server/` — WebSocket room server and protocol.
- `docs/` — compatibility investigation, APF extraction path and integration plan.
  - [APF extraction research](docs/apf-extraction-path.md)
- `android/` — reserved for a future Android bridge or companion app.

## Milestones

1. Transport prototype: create rooms, join by code, exchange player state.
2. Build investigation: identify the game binary, native libraries and existing nearby-connection code.
3. Integration proof: demonstrate two clients exchanging race state.
4. Gameplay synchronization: movement, items, collisions, race start and finish.
5. Android packaging and device testing.

## Run server

Requires Node.js 20+.

```bash
cd server
npm install
npm start
```

Default port: `8080`; WebSocket endpoint: `/ws`; health endpoint: `/health`.

## Safety

Do not commit proprietary game APKs, extracted assets, signing keys, credentials or private player data. Keep the original game installation untouched. Any modified package must be distributed only where legally permitted.
