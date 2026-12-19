# BBR1 compatibility investigation

## Target details reported in this conversation

- Android package: `com.vectorunit.purple.googleplay`
- Version label: `2026.11.02`
- Version code: `220`
- ABI: `arm64-v8a`
- Supplied filename: `com.vectorunit.purple.googleplay-220_arm64-v8a.xapk`

These details still need confirmation from the actual package metadata. The XAPK is intentionally not stored in this repository.

## Investigation checklist

1. Enumerate APK/split contents and verify package, version, signatures and ABI. (Package/version/ABI confirmed; signing certificate comparison remains pending.)
2. Identify engine/runtime and native libraries.
3. Verify whether the nearby-connection and split-screen symbols mentioned in preliminary discussion exist in this exact build.
4. Locate race lifecycle and vehicle-state representation. (FollowLeader recording assets and a native resource loader have now been found; the recording payload schema is still unknown.)
5. Determine whether existing nearby transport can be bridged to an internet relay.
6. Establish reversible testing that leaves the original installation intact.

## Guardrails

- Never commit proprietary APK/XAPK files, extracted assets, signing keys or credentials.
- Do not infer online multiplayer support merely from nearby-connection or split-screen symbols.
- Start with static inspection; do not execute untrusted APKs on a development machine.
- Do not redistribute modified game packages or assets without permission.


## New evidence

See [recording-assets-2026.11.02.md](recording-assets-2026.11.02.md) for the validated APF v5 parse, all 3,378 entry checksum results, the 14 recording resources, and the native FollowLeader resource-loader cross-reference. See [ghost-recorder-vtable-2026.11.02.md](ghost-recorder-vtable-2026.11.02.md) for the callback-wrapper RTTI referring to a VuGhostRecorder method, plus the separate native recording.bin file-write path. A concrete VuGhostRecorder class/vtable and a connection between that writer and the recorder have not been established. These findings do not establish a live multiplayer injection path.


See [ghost-playback-update-2026.11.02.md](ghost-playback-update-2026.11.02.md) for the GhostCar resource setup and timer/callback update path. The inspected update routine does not expose a verified vehicle-transform write or live injection point.

See [car-entity-transform-methods-2026.11.02.md](car-entity-transform-methods-2026.11.02.md) for a promising pair of adjacent VuCarEntity virtual methods that appear to get and set a 0x40-byte transform-like structure. This is currently the strongest lead for moving a remote vehicle, but object creation, safe update timing, and the exact structure layout remain unknown.

See [racegame-car-lifecycle-2026.12.19.md](racegame-car-lifecycle-2026.12.19.md) for the confirmed VuRaceGame car-pointer array, the AiCar/SpawnedCar lookup passes, ownership/teardown behavior, and the still-unresolved scene creation/insertion path. The race-game array contains retained live car entities, but the object creation and scene/physics registration steps happen earlier and remain under investigation.


See [entity-factory-registration-2026.12.19.md](entity-factory-registration-2026.12.19.md) for the distinction between the native class-name-to-constructor callback registry and the APF EntityFactoryDB short-name aliases. VuCarEntity's allocator is registered, but the generic entity-loader call path and post-construction scene/physics insertion remain unresolved.


See [car-factory-and-driver-init-2026.12.19.md](car-factory-and-driver-init-2026.12.19.md) for the EntityFactoryDB `VuCarEntity` / `Car` record, the native car allocation wrapper, and the Human-versus-AI controller initialization path. This confirms the dependencies a valid car object needs, but the normal race loader and scene/world registration chain remain unresolved.
