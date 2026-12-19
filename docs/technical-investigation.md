# BBR1 compatibility investigation

## Target details reported in this conversation

- Android package: `com.vectorunit.purple.googleplay`
- Version label: `2026.11.02`
- Version code: `220`
- ABI: `arm64-v8a`
- Supplied filename: `com.vectorunit.purple.googleplay-220_arm64-v8a.xapk`

These details were confirmed against the supplied package metadata. The XAPK is intentionally not stored in this repository.

## Investigation checklist

1. Enumerate APK/split contents and verify package, version, signatures and ABI. (Package/version/ABI confirmed; signing certificate comparison remains pending.)
2. Identify engine/runtime and native libraries.
3. Verify whether the nearby-connection and split-screen symbols mentioned in preliminary discussion exist in this exact build.
4. Locate race lifecycle and vehicle-state representation. (FollowLeader recording assets, native resource loading, normal car creation/runtime registration, and the QuickRace start-grid transform path have now been found; the recording payload schema and all manager semantics remain unknown.)
5. Determine whether existing nearby transport can be bridged to an internet relay.
6. Establish reversible testing that leaves the original installation intact.

## Guardrails

- Never commit proprietary APK/XAPK files, extracted assets, signing keys or credentials.
- Do not infer online multiplayer support merely from nearby-connection or split-screen symbols.
- Start with static inspection; do not execute untrusted APKs on a development machine.
- Do not redistribute modified game packages or assets without permission.

## Native investigation notes

See [recording-assets-2026.11.02.md](recording-assets-2026.11.02.md) for the validated APF v5 parse, all 3,378 entry checksum results, the 14 recording resources, and the native FollowLeader resource-loader cross-reference. The recording payload schema is still unknown.

See [ghost-recorder-vtable-2026.11.02.md](ghost-recorder-vtable-2026.11.02.md) for the callback-wrapper RTTI referring to a VuGhostRecorder method, plus the separate native recording.bin file-write path. A concrete VuGhostRecorder class/vtable and a connection between that writer and the recorder have not been established.

See [ghost-playback-update-2026.11.02.md](ghost-playback-update-2026.11.02.md) for the GhostCar resource setup and timer/callback update path. The inspected update routine does not expose a verified vehicle-transform write or live injection point.

See [car-entity-transform-methods-2026.11.02.md](car-entity-transform-methods-2026.11.02.md) for the VuCarEntity transform getter/setter candidates. The 0x40-byte matrix convention and safe per-frame update timing remain unverified.

See [racegame-car-creation-registration-2026.12.19.md](racegame-car-creation-registration-2026.12.19.md) for the traced path from the VuEntityFactory singleton and the VuCarEntity constructor callback through role-specific OnCreate and runtime-manager registration.

See [quickrace-start-grid-transform-path-2026.12.19.md](quickrace-start-grid-transform-path-2026.12.19.md) for the connection between the BeachA StartingGrid asset, VuGridPositionEntity manager registration, and the VuQuickRaceGame method that pairs the ordered grid positions with car entities and applies each start transform. The serialized position units and the manager's exact source-level class remain unknown.

See [racegame-car-lifecycle-2026.12.19.md](racegame-car-lifecycle-2026.12.19.md) for the retained VuRaceGame car-pointer array and the normal setup flow that fills it with newly created, initialized, and positioned car entities.

See [entity-factory-registration-2026.12.19.md](entity-factory-registration-2026.12.19.md) for the distinction between the VuEntityFactory's native class-name-to-constructor callback table and the APF EntityFactoryDB alias layer.

See [car-factory-and-driver-init-2026.12.19.md](car-factory-and-driver-init-2026.12.19.md) for constructor allocation details and the AI-versus-Human controller initialization path.


See [driver-controller-runtime-2026.12.19.md](driver-controller-runtime-2026.12.19.md) for the VuAiDriver active transform/update path, the VuHumanDriver input-service polling path, and the unresolved per-controller input seam needed for a remote player. No network-backed driver or externally injected control has been implemented.


The corrected [driver/controller runtime report](driver-controller-runtime-2026.12.19.md) now records the separate controller-slot and named-action providers used by `VuHumanDriver`. Exact action keys include `Brake`, `Steering`, `DirectSteering`, `PowerUp`, `Throttle`, `PowerSlide`, and `UseAbility`. The service write-side and concrete provider classes are still unresolved; no remote input has been injected.


See [VuInputManagerImpl action reads and writes](input-manager-implementation-2026.12.19.md) for the concrete class behind the Human driver's named-action provider, its per-controller storage layout, the exact action names used by HumanDriver, and confirmed write-side methods. This is a candidate network-input seam; slot provisioning and live injection remain unverified.


See [input-manager frame queue and SDL slots](input-manager-frame-queue-and-sdl-slots-2026.12.19.md) for the confirmed eight physical SDL gamepad slots, the per-frame additive float accumulator, and one-update button latch. This rules out treating index 1 as a ready-made remote player, while identifying a potential game-thread input seam that still requires runtime timing verification.


See [empty SDL slot and remote-input hook path](empty-sdl-slot-remote-input-hook-2026.12.19.md) for the combined HumanDriver branch and InputManager update analysis. Although the eight slots belong to physical SDL gamepads, an unused slot has a valid initialized record and the inspected HumanDriver path continues named-action queries when its type is zero. A hook at the start of `0x515C40` could feed the one-frame input accumulators before they are consumed. This remains a static-analysis design; no hook or second car has been tested in-game.


The native bridge now includes a GNU Build ID parser and `dl_iterate_phdr` lookup for the loaded `libmain.so`; it verifies the loaded image before resolving internal addresses. The CMake target is a shared library, and CI now has a dedicated Android `arm64-v8a` build/artifact job. This still does not load the library into the original game process or modify/package an APK.


## Android bridge build and bootstrap status

The `arm64-v8a` shared library has been built and ELF-verified in GitHub Actions run [50464612064](https://github.com/epar21053-maker/BBR-Online/actions/runs/50464612064). The artifact `bbr-remote-input-arm64` contains `libbbr_remote_input.so`. The output is AArch64 ELF64, targets Android API 24, and has no `libc++_shared.so` dependency. The original XAPK's `libmain.so` Build ID was independently re-read as `227943f23e818c588b4f626bc2eeb84e`, matching the bridge target.

An Android-only `JNI_OnLoad` bootstrap has now been added. When the bridge is loaded, it attempts to locate the loaded `libmain.so`, verify the GNU Build ID, and install the Dobby hook at the input-manager update. This code has not yet been run on a device. The missing step is to make the BBR1 Java/SDL startup path load the bridge before the game's update loop begins; no APK has been patched or signed yet.


See [Android startup hook integration](android-startup-hook-integration-2026.12.19.md) for the MainActivity/SDLActivity load order, the proposed bridge load insertion after the superclass `onCreate`, required JNI methods, split packaging/signing constraints, and the still-missing APK rebuild.


The latest Android bridge, including the FMOD `JNI_OnLoad` compatibility forwarder, passed CI in run [50466429055](https://github.com/epar21053-maker/BBR-Online/actions/runs/50466429055). The artifact's ELF Build ID is `19339384c04834b35f2f6df3132fa6dd0d884922`; SHA-256 is `efefb889271bcbc307b49e29185bcf85a2e6d3de5f59c08412c2a42d07961bb3`. The startup report now documents a minimal DEX strategy that repurposes the original `System.loadLibrary("fmod")` call after SDL has loaded `libmain.so`. This is not yet rebuilt or device-tested.
