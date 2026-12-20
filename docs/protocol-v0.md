# WebSocket protocol v0

Endpoint: `ws(s)://<host>/ws`. Rooms support two players.

## Client messages

- `{"type":"create_room","name":"Player"}`
- `{"type":"join_room","roomCode":"ABC234","name":"Player"}`
- `{"type":"player_state","state":{"x":0,"y":0,"z":0,"rotation":0,"speed":0}}`
- `{"type":"input_state","actions":{"Steering":0.0,"Throttle":1.0,"Brake":0.0,"PowerSlide":false}}`
- `{"type":"race_event","event":{"kind":"ready"}}`
- `{"type":"leave_room"}`

Race event kinds: `ready`, `start`, `checkpoint`, `item`, `finish`.

## Player snapshots and sequence numbers

Each player record maintains the most recent validated `state` and `actions`, plus independent `stateSeq` and `inputSeq` counters and server receipt timestamps. On `room_joined`, the server returns a `players` array containing the latest snapshot for every player already in the room. A newly joined client can therefore initialize the opponent immediately without waiting for another movement packet. A snapshot field is `null` until that player has sent its first update.

Live `player_state` and `input_state` messages include a per-player `sequence` and server-side `serverTime` (also retained as `sentAt` for compatibility). Clients should discard a packet if its sequence is not newer than the last sequence processed for that player.

## Input-state actions

`input_state` carries a complete action snapshot, not a partial action map. Allowed numeric actions are `Steering`, `DirectSteering`, `Throttle`, `Brake`, and `PowerUp`; each must be a finite number in the normalized range `-1..1`. Allowed button actions are `PowerSlide` and `UseAbility`; each must be boolean. Unknown keys or invalid values are rejected with `INVALID_INPUT`.

The native investigation found these exact action names in `VuHumanDriver`. This relay message only transports values; it does not yet write them into the game's native input manager. A client should send fresh input packets continuously (initial target: 30 Hz) and clear held buttons when controls are released or the connection is lost.

## Server messages

`room_created`, `room_joined`, `player_joined`, `player_left`, `room_status`, `player_state`, `input_state`, `race_event`, `left_room`, `error`.

## Limitation

This relays rooms, race-state snapshots, normalized control actions, and race events. It does not yet connect to Beach Buggy Racing's native input manager, physics, item system, track state or rendering.
