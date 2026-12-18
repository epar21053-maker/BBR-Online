# BBR Online server

Node.js 20+ WebSocket relay prototype.

```bash
npm install
npm start
```

Set `PORT` to change the listening port. `GET /health` returns a health check. WebSocket endpoint: `/ws`.

Two clients can connect, create/join a six-character room code, then exchange validated `player_state` and `race_event` messages. Rooms are in-memory and limited to two players. The relay also has configurable process-wide limits (`MAX_CONNECTIONS`, default 1000; `MAX_ROOMS`, default 500) and a per-connection token-bucket message limit (`MESSAGE_RATE`, default 60 messages/second; `MESSAGE_BURST`, default 120). A rate-limited client receives `RATE_LIMITED`; room creation is rejected with `SERVER_BUSY` when capacity is reached.

This is not yet a production service and is not connected to the game's vehicle simulation or renderer.


These are basic abuse guards, not production-grade DDoS protection. They are per process and do not provide distributed limits, authentication, persistence, reconnect recovery, or authoritative race simulation.
