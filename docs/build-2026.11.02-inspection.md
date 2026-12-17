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

The ARM64 `.text` section contains code references to the nearby callback strings, not just inert text occurrences. In particular, a block around virtual address `0x52bd04` constructs the addresses of `OnNearbyConnectionEndpointFound`, `OnNearbyConnectionEndpointLost`, `OnNearbyConnectionConnectionResponse`, `OnNearbyConnectionConnected`, `OnNearbyConnectionDisconnected` and `OnNearbyConnectionMessageReceived`, then passes them through a common registration helper at `0x4c0688`. `EndpointDiscovered` also has code references in a separate registration block around `0x3edebc`/`0x3ee700`. This is evidence that the callback names participate in native registration code; the stripped binary and unresolved helper prevent us from assigning the registration block to a specific runtime object with confidence.

A closer disassembly of the helper at `0x4c0688` shows that it computes a 32-bit FNV-1a-style hash of the supplied callback name (offset basis `0x811c9dc5`, multiplier `0x01000193`), searches/creates an entry in a hash table, and stores the supplied callback record. The registration block at `0x52bd04` allocates callback records and registers the six nearby callback names through this helper. This supports the interpretation that these strings are keys in a native callback/event registry. It still does not reveal the underlying connection transport or prove that a live Nearby provider is selected.

Relocation entries in `.rela.dyn` point to the mangled RTTI names for `VuNearbyConnectionManager::Listener` (relocation at `0x818cb8`) and `VuStubNearbyConnectionManager` (at `0x84ba38`). That confirms native type metadata for these classes is present. It still does not establish which implementation is instantiated on Android or whether the stub is the active implementation. A further RTTI relationship is now resolved: the `VuStubNearbyConnectionManager` type-info record at `0x84ba30` points to the base type-info record at `0x844098`, whose name is `VuNearbyConnectionManager` (name relocation at `0x8440a0`). Under the Itanium C++ ABI this identifies the stub as a derived class of the nearby manager. This proves the stub is part of the same native class hierarchy, but does not show whether it is the selected runtime implementation. The relocation at `0x84b9c8` points to the stub's RTTI record and is followed by a vtable function-pointer sequence. Several associated targets are visibly trivial in disassembly: `0x2b4b4c`, `0x2b4b50`, `0x2b4b54`, and `0x52cba8` through `0x52cbb8` are single-instruction returns; `0x52cba0` returns the constant `1`; `0x52cb90` clears a global pointer. The destructor-like routine at `0x52c9e8` tears down stored members and restores the base-class vptr. This is consistent with a deliberately inert/stub implementation, not evidence of an operational discovery/connection transport. The class hierarchy scan so far found this stub as the identified derived implementation, but it is not yet a complete proof that no dynamically selected or externally supplied implementation exists.

### Constructor and selection path traced

The next pass traced the constructor call site rather than stopping at RTTI. At `0x42c5f8`, an initialization routine checks a byte flag at offset `0x190` in its configuration/registration object. If the flag is set, it calls `0x63eb28`. That routine allocates `0x68` bytes, calls `0x52bd04` to initialize/register the six nearby callback names, then loads the vtable base through the global at `0x8840e0`, adds `0x10`, writes that address into the new object, and stores the object through the global pointer slot at `0x87c048` (which relocates to `0x989788`).

The global at `0x8840e0` relocates to `0x84b9c0`; the installed vptr is therefore `0x84b9d0`, whose preceding vtable metadata points to RTTI at `0x84ba30`. That RTTI names `VuStubNearbyConnectionManager`. In other words, this specific initialization path does not instantiate an unknown real provider: when its feature flag is enabled, it explicitly constructs an object with the `VuStubNearbyConnectionManager` vtable. The stub's vtable methods inspected above are mostly trivial returns/no-ops.

This is strong static evidence that the supplied build's registered nearby-manager path uses the stub implementation. The remaining uncertainty is whether another code path can replace this global pointer later, or whether the flag is enabled in the user's runtime configuration. Static inspection alone cannot establish the runtime value of the flag or prove all possible dynamic paths absent. A scan of `.text` for references to the global slot `0x989788` found the constructor store, a clear in the stub teardown path at `0x52cb90`, and read/use sites at `0x2b05b4`, `0x3ee6d0`, and `0x3efb88`; no other direct store to that slot was identified in this pass. The latter call sites check the manager pointer before entering nearby-related code. This narrows the likely lifecycle to construction, use, and teardown of the stub object, although indirect writes and unscanned runtime-loaded code remain possible.

The native binary also contains generic socket, TCP, proxy and HTTP/TLS-related strings and imports such as `socket` and `connect`. These can belong to embedded HTTP/networking libraries and are not evidence that the racing simulation uses those sockets for peer traffic.

## What this establishes — and what it does not

The supplied build contains a nearby-manager interface and callback registry, but the traced initialization path installs a `VuStubNearbyConnectionManager` vtable whose inspected methods are largely no-ops. This is strong evidence that the path is stubbed in this build, not a ready-made local multiplayer transport that can simply be tunneled over the internet. It does not rule out an alternate path or runtime replacement, which still needs investigation.

The current static pass has **not** identified:
- whether any non-stub Nearby provider exists or can replace the stub at runtime;
- the runtime value/source of the feature flag at config offset `0x190`;
- whether discovery/advertising uses Bluetooth, Wi-Fi, Google Play services, or a vendor API in any alternate implementation;
- the message framing/serialization format and whether nearby callbacks carry race state or only session/discovery data;
- whether a remote player can be inserted into a normal single-screen race.

No obvious Java-side Nearby Connections client was found in the DEX scan. This does not rule out a native implementation or a dynamically loaded/obfuscated bridge.

## Next reverse-engineering steps

1. Search for later writes/replacements of the global nearby-manager pointer at `0x989788`, and identify the meaning/source of the feature flag at config offset `0x190`.
2. Trace the nearby callback registry and any methods invoked on the stub/base manager interface.
3. Determine whether any non-stub provider exists in another library, DEX bridge, or dynamically loaded component.
4. Trace split-screen race setup and determine whether player/controller slots can be driven by a remote state source.
5. Only then choose a patch strategy: replace the stub manager with an internet transport adapter, or integrate a separate state bridge into the race simulation.

## Handling

The original XAPK was inspected locally and was not committed to this repository. Do not upload the game package, extracted assets or proprietary binaries here.


### Follow-up: flag provenance and split-screen RTTI

The initialization object's flag at offset `0x190` is copied from the source configuration object at offset `0x110` by the copy routine around `0x42b114`. The branch at `0x42c5ec` tests that byte for the value `1` before calling the stub constructor at `0x63eb28`. The code around `0x63eab0` also shows the constructed stub's one-byte state is derived from a global configuration pair: it checks a global integer against `3`, ANDs that comparison with a global byte, and stores the result in the object. This explains how the stub object's small state field is initialized, but the semantic name and runtime value of the configuration fields are still unknown. It would be premature to call this flag an “online multiplayer enabled” setting.

The split-screen RTTI records are also now located:
- `VuSplitScreenRaceGame`: type-info record around `0x831ab0`, type-name string at `0x143a54`.
- `VuSplitScreenGameMode`: type-info record around `0x834438`, type-name string at `0x144d20`.

These are native type-metadata references, not proof that the split-screen race implementation can accept remote players. The binary also exposes config/UI entities such as `VuSplitScreenConfigEntity`, `VuSplitScreenSelectEntity`, `VuIsSplitScreenUnlockedEntity`, and `VuEnableAiInSplitscreenEntity`, plus split-screen HUD/resource names. That establishes a distinct local split-screen mode and its UI/configuration surface. It does not yet identify the player-slot data structure, controller input path, or a supported way to inject a remote car into a standard single-screen race.

The base nearby-manager RTTI remains the abstract/interface type, and the only named derived class found by the string/RTTI scan remains `VuStubNearbyConnectionManager`. The base vtable metadata contains pure-virtual entries, while the stub vtable points its relevant slots at trivial methods. This strengthens the conclusion that the supplied native library has an interface plus a stub implementation, rather than a ready-made operational nearby provider. It still cannot rule out an unnamed implementation or a provider loaded from outside the inspected libraries.


### Follow-up: ghost-car classes as a possible rendering path

The native RTTI and vtable records identify three relevant classes:
- `VuCarEntity` (type-name string at `0x13c9c8`; RTTI record around `0x81b338`);
- `VuGhostCarEntity` (type-name string at `0x13cc6c`; RTTI record around `0x81b788`);
- `VuGhostCarPlaybackEntity` (type-name string at `0x13fa9f`; RTTI record around `0x824340`).

The vtable for `VuGhostCarEntity` includes nontrivial methods around `0x2d09d8` and `0x2d0e10`. The latter reads several named/configuration values and initializes fields in a large entity object; it is not, from this pass, a confirmed network-state setter. The playback entity has methods around `0x3212b4` and `0x3214e4`. The latter builds a string from a global configuration value and passes it, together with the entity pointer and a mode argument, to a resource/manager helper at `0x436a3c`. Nearby code manages a referenced object at offset `0xc0`. This is consistent with a resource-backed playback or ghost-data lifecycle, but the exact file format and per-frame pose update path are not yet established.

This gives us a potentially useful alternative to injecting a fully simulated second vehicle: a remote player's sampled pose stream might be rendered through an existing ghost/replay entity if its update path can be isolated and driven safely. At present that is only a hypothesis. No method has yet been confirmed to accept arbitrary position/rotation samples, and no evidence shows that the ghost entity supports live network updates or collision participation.

### Current implementation boundary

The Node.js WebSocket service remains a standalone room/state relay. Its integration test exercises two clients exchanging synthetic state and race-event messages; it does not load or control BBR1. The native investigation has not yet identified a safe injection point for a remote car. Therefore the repository is still an experimental backend plus static-analysis notes, **not an installable multiplayer APK**. A first APK should not be assembled until the native bridge or a demonstrably functional ghost/replay injection path exists.


### Follow-up: ghost playback resource and timed update path

A closer pass over the `VuGhostCarPlaybackEntity` vtable and nearby routines gives a more concrete picture of what this subsystem does:

- Its primary vtable address point is around `0x8242d8`; relevant entries include `0x32181c`, `0x321860`, `0x3218a8`, `0x3212b4`, and `0x3217a4`. The latter two are nontrivial lifecycle/resource routines, not simple drawing stubs.
- The routine at `0x3212b4` calls a configuration/resource lookup helper, allocates a `0xf00`-byte buffer, and stores a resource object at offset `0xc0` in the playback entity. Its companion routine at `0x321634` formats the resource key using the literal `GhostCar%d`. This is direct evidence that the playback entity loads a named ghost-car resource/data object.
- A related routine at `0x3216d8` checks the object at offset `0xc0`, reads state/time-like fields at offsets `0xd0c`, `0xd10`, and `0xd18`, compares the two float values, and calls methods on the resource object when the conditions pass. This is consistent with a time-bounded playback/update lifecycle. It does not yet identify the recorded sample layout or prove that arbitrary live samples can be injected.
- The `VuGhostCarEntity` configuration routine at `0x2d0e10` reads the named settings `NearFadeDist`, `FarFadeDist`, `EndFadeOutTime`, `GameType`, `Games`, `GhostCar`, `TrailPfx`, and `Name`. This is a configuration/resource setup path. It should not be mistaken for a network pose setter.

The practical implication is narrower than “we can reuse the ghost car”: the game has a real resource-backed ghost playback subsystem with a named resource convention and time-dependent update logic. This may be a route to rendering another player's sampled run, but it likely expects a game-defined ghost resource/recording format. The format, pose fields, spawn/registration route, and possibility of supplying a live stream remain unknown. We still have no verified remote-car injection point.

A separate RTTI name, `VuGhostRecorder`, is also present. Its type metadata and vtable show a concrete native class, but the inspected vtable entries include multiple interface/lifecycle methods and do not yet establish a usable recording API or sample schema. This class is now a target for the next pass: trace its constructor, data-writing methods, and relationship to the `GhostCar%d` resource consumed by playback.


### External tooling lead: extracting the game's APF assets

A public community project, BBR APF Studio, documents support for extracting/repacking BBR1 Android APF archives and editing the JSON/database and level-template content. Its README says the workflow can import `Assets.apf` and optional `Expansion.apf` / `HF.apf`, and export edited archives. It also explicitly says compiled 3D models, animations and collision meshes are not decoded by the tool. Source: https://github.com/boyoftime/bbr-apf-studio (README, checked during this investigation).

This is a useful next step because the current native pass identified ghost playback resource naming (`GhostCar%d`) and configuration keys, but did not yet identify the matching packaged ghost data/configuration. Extracting the supplied XAPK's `Assets.apf` with a compatible APF tool may reveal resource/database references, naming conventions, and whether ghost/replay assets are packaged or generated. It will not, by itself, reveal the native binary sample layout or create a live network injection path.

Important limitations:
- The community tool is a third-party Windows application, not part of this project and not yet tested against the exact supplied XAPK build.
- Its README describes APF/database/texture/level editing, not native `libmain.so` patching or online multiplayer.
- No game files or proprietary assets are copied into this repository.
- This is a research lead only; it is not evidence that the ghost recording format has been decoded.

Next validation sequence when local binary/data analysis is available again:
1. Extract `Assets.apf` from the exact supplied XAPK using a compatible APF extractor.
2. Search extracted databases and resource references for `GhostCar`, `VuGhostRecorder`, `GhostCarPlayback`, and related config keys.
3. Identify the recorder's allocation, write/append, finalization and resource-registration methods in `libmain.so`; map those calls against the extracted resource definitions.
4. Only after the sample schema and playback update entry point are known, prototype an offline local test that replays a captured ghost from controlled data. Do not connect the WebSocket relay to the game until this works reliably.
