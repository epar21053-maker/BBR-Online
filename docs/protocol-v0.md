# WebSocket protocol v0

Endpoint: `ws(s)://<host>/ws`. Rooms support two players.

## Client messages

- `{"type":"create_room","name":"Player"}`
- `{"type":"join_room","roomCode":"ABC234","name":"Player"}`
- `{"type":"player_state","state":{"x":0,"y":0,"z":0,"rotation":0,"speed":0}}`
- `{"type":"race_event","event":{"kind":"ready"}}`
- `{"type":"leave_room"}`

Race event kinds: `ready`, `start`, `checkpoint`, `item`, `finish`.

## Server messages

`room_created`, `room_joined`, `player_joined`, `player_left`, `room_status`, `player_state`, `race_event`, `left_room`, `error`.

## Limitation

This only relays room and state messages. It does not yet connect to Beach Buggy Racing's physics, item system, track state or rendering.
