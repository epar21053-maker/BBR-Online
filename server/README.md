# BBR Online server

Node.js 20+ WebSocket relay prototype.

```bash
npm install
npm start
```

Set `PORT` to change the listening port. `GET /health` returns a health check. WebSocket endpoint: `/ws`.

Two clients can connect, create/join a six-character room code, then exchange validated `player_state` and `race_event` messages. Rooms are currently in-memory and limited to two players.

This is not yet a production service and is not connected to the game's vehicle simulation or renderer.
