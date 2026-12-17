# Static inspection notes — supplied Android build

Inspected artifact: `com.vectorunit.purple.googleplay-220_arm64-v8a.xapk`

## Package metadata

Read from the XAPK's `info.json` and `manifest.json`:

- Package: `com.vectorunit.purple.googleplay`
- Display label: `BB Racing`
- Version name: `2026.11.02`
- Version code: `220`
- Minimum SDK: 24
- Target SDK: 36
- ABI: `arm64-v8a`
- APK set: `base.apk`, `split_config.arm64_v8a.apk`, `split_config.ru.apk`, `split_config.xxhdpi.apk`, `split_gpdeku.apk`, `split_gpdeku.config.arm64_v8a.apk`

The XAPK container also includes `info.json`, `manifest.json` and `icon.png`.

## Native code layout

The base APK contains five DEX files and `assets/Assets.apf`; the native libraries are in the ABI split.

Relevant native libraries include:

- `libmain.so` (~9.17 MB)
- `libSDL3.so` (~1.75 MB)
- `libfmod.so`, `libfmodstudio.so`
- `libpglarmor.so`
- `libbuffer_pgl.so`
- `libgpdeku.so` (in the game-specific split)

ELF inspection identifies `libmain.so` as AArch64 ELF64. Its dynamic dependencies include SDL3, FMOD, Android system libraries and the C++ runtime.

This supports describing the build as a native C++ game using SDL3, rather than a typical Unity APK. It does not by itself identify the full game engine architecture.

## Strong multiplayer-related evidence

Printable strings in `libmain.so` include:

- `VuNearbyConnectionManager`
- `VuNearbyConnectionManager::Listener` (mangled type string)
- `OnNearbyConnectionConnectionResponse`
- `OnNearbyConnectionEndpointLost`
- `OnNearbyConnectionMessageReceived`
- `OnNearbyConnectionDisconnected`
- `OnNearbyConnectionEndpointFound`
- `OnNearbyConnectionConnected`
- `VuSplitScreenGameMode`
- `VuSplitScreenRaceGame`
- `OnStartSplitScreenGame`
- `VuSplitScreenSelectEntity`
- `VuSplitScreenConfigEntity`

The native library also imports POSIX `socket` and `connect` functions. Those imports alone are not proof of game-to-game networking; they may serve other network features.

## What this establishes — and what it does not

The supplied binary contains native game code with named callbacks and a manager for nearby connections, plus explicit split-screen race classes. This is a meaningful lead: the next reverse-engineering task should identify how `VuNearbyConnectionManager` is implemented and what transport/API backs it.

It does **not** prove that the build has internet multiplayer, that nearby connections are compatible with an internet relay, or that a second remote car can be rendered in a normal single-screen race. Split-screen classes may be local-only.

A quick scan of the Android DEX files did not find an obvious Google Nearby Connections Java client implementation. The nearby manager may therefore be implemented in native code or supplied through another native bridge; this remains unresolved.

## Next investigation steps

1. Recover native symbol/string cross-references around `VuNearbyConnectionManager` and its callback functions.
2. Identify the nearby transport provider and lifecycle (discovery, advertising, connection, payload/message send).
3. Find the serialization format and message types used by the manager.
4. Trace the split-screen race setup to determine whether player/controller slots can be driven by a remote state source.
5. Only then choose between bridging the existing transport and adding a separate network layer.

## Handling

The original XAPK was inspected locally and was not committed to this repository. Do not upload the game package, extracted assets or proprietary binaries here.
