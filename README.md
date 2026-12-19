# BBR Online

Experimental online-multiplayer compatibility project for **Beach Buggy Racing (mobile, BBR1)**.

> Status: foundation only. This repository does not yet contain a modified game APK or a working in-game multiplayer patch.

## Goal

Allow two Android players, each running their own copy of BBR1, to join the same online race. First milestone: reliable room/session transport. The exact ARM64 build has been inspected. A candidate pre-update input hook and a host-testable native adapter core are now documented, but no hook is installed and no second car has been spawned.

## Layout

- `server/` — WebSocket room server, validated input-action relay and protocol.
- `docs/` — compatibility investigation, APF extraction path and integration plan.
  - [APF extraction research](docs/apf-extraction-path.md)
- `android/bridge/` — host-testable C++ remote-input adapter and Android `libfmob.so` bridge.
- `tools/patch_bbr1_dex_load.py` — layout-preserving patcher for the target MainActivity DEX library-load string.
- `tools/build_test_xapk.py` — creates a separately signed, separately named Android hook-smoke-test XAPK from the supplied original split package. It does not create multiplayer gameplay.

## Milestones

1. Room transport: create rooms and join by code. (Implemented; CI-tested.)
2. Input relay: exchange validated BBR1 named actions (`Steering`, `DirectSteering`, `Throttle`, `Brake`, `PowerUp`, `PowerSlide`, `UseAbility`). (Implemented; CI-tested.)
3. Native integration: host tests, DEX patcher tests and Android `arm64-v8a` bridge artifact pass CI. The patcher can replace the original four-byte DEX load string with `fmob` without changing DEX layout. Rebuilding/signing the split package, device validation and second-car spawning remain open.
4. Gameplay synchronization: race start, movement, items, checkpoints, collisions and finish.
5. Android packaging, signing and two-device testing.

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
