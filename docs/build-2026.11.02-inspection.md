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

The base APK contains five DEX files and `assets/Assets.apf`; native libraries are in the ABI split. Relevant libraries include:

- `libmain.so` (~9.17 MB)
- `libSDL3.so` (~1.75 MB)
- `libfmod.so`, `libfmodstudio.so`
- `libpglarmor.so`
- `libbuffer_pgl.so`
- `libgpdeku.so` (in the game-specific split)

ELF inspection identifies `libmain.so` as AArch64 ELF64. Its dynamic dependencies include SDL3, FMOD, Android system libraries and the C++ runtime. The binary is best described as native C++ code using SDL3; the available evidence does not establish the complete engine architecture.

## Findings from the second static pass

A scan of all extracted ARM64 shared libraries found the nearby/split-screen strings concentrated in `libmain.so`, including:

- `VuNearbyConnectionManager`
- `VuNearbyConnectionManager::Listener` (RTTI/type-name evidence)
- `VuStubNearbyConnectionManager`
- `OnNearbyConnectionConnectionResponse`
- `OnNearbyConnectionEndpointLost`
- `OnNearbyConnectionMessageReceived`
- `OnNearbyConnectionDisconnected`
- `OnNearbyConnectionEndpointFound`
- `OnNearbyConnectionConnected`
- `EndpointDiscovered`
- `VuSplitScreenGameMode`, `VuSplitScreenRaceGame`
- `OnStartSplitScreenGame`, `VuSplitScreenSelectEntity`, `VuSplitScreenConfigEntity`

The scan did not find these nearby-manager strings in the other extracted game/runtime shared libraries. A raw scan of the game's DEX files did not reveal the usual Google Nearby Connections Java class names (for example, `ConnectionsClient` or `AdvertisingOptions`). The one-off text hit for `Payload` is too generic to identify a transport.

The ARM64 `.text` section contains code references to the nearby callback strings, not just inert text occurrences. In particular, a block around virtual address `0x52bd04` constructs the addresses of `OnNearbyConnectionEndpointFound`, `OnNearbyConnectionEndpointLost`, `OnNearbyConnectionConnectionResponse`, `OnNearbyConnectionConnected`, `OnNearbyConnectionDisconnected` and `OnNearbyConnectionMessageReceived`, then passes them through a common registration helper at `0x4c0688`. `EndpointDiscovered` also has code references in a separate registration block around `0x3edebc`/`0x3ee700`. This is evidence that the callback names participate in native registration code; the stripped binary and unresolved helper prevent us from assigning the registration block to a specific runtime object with confidence.\n\nRelocation entries in `.rela.dyn` point to the mangled RTTI names for `VuNearbyConnectionManager::Listener` (relocation at `0x818cb8`) and `VuStubNearbyConnectionManager` (at `0x84ba38`). That confirms native type metadata for these classes is present. It still does not establish which implementation is instantiated on Android or whether the stub is the active implementation.\n\nThe native binary also contains generic socket, TCP, proxy and HTTP/TLS-related strings and imports such as `socket` and `connect`. These can belong to embedded HTTP/networking libraries and are not evidence that the racing simulation uses those sockets for peer traffic.

## What this establishes — and what it does not

The supplied build contains named native nearby-connection manager/callback artifacts and split-screen race classes. That is a credible lead for further reverse engineering, but it is not proof of a working nearby multiplayer mode, a particular transport provider, or a protocol that can be tunneled over the internet.

The current static pass has **not** identified:
- the implementation or call sites of the nearby manager;
- whether discovery/advertising uses Bluetooth, Wi-Fi, Google Play services, or a vendor API;
- the message framing/serialization format;
- whether the nearby connection carries race state or only device/session discovery;
- whether a remote player can be inserted into a normal single-screen race.

No obvious Java-side Nearby Connections client was found in the DEX scan. This does not rule out a native implementation or a dynamically loaded/obfuscated bridge.

## Next reverse-engineering steps

1. Map the RTTI/type-info references and callback string references in `libmain.so` to native code.
2. Inspect imports, relocations and relevant code paths for the nearby manager, rather than relying on string presence.
3. Identify the transport provider and lifecycle (discovery, advertising, connection, payload/message send).
4. Trace split-screen race setup and determine whether player/controller slots can be driven by a remote state source.
5. Choose between bridging the existing transport and adding a separate network layer only after those points are understood.

## Handling

The original XAPK was inspected locally and was not committed to this repository. Do not upload the game package, extracted assets or proprietary binaries here.
