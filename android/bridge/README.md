# Native remote-input bridge core

This directory contains a host-testable C++ core for feeding validated remote control snapshots into the exact BBR1 ARM64 build inspected by this project.

## Implemented here

- A thread-safe snapshot publisher with a lock-free reader for the game thread.
- Validation of all five normalized float actions.
- A 200 ms stale-input timeout which returns neutral input and releases held buttons on the next update.
- Resolution of the two candidate internal input methods only when the supplied ELF build ID matches the inspected build.
- Application of the five float actions and two one-update button latches through the existing `VuInputManagerImpl` methods.
- A generic pre-update detour wrapper that preserves the original manager-update call and its `deltaTime`.
- An optional Dobby backend adapter, fetched from a fixed upstream commit (0932d69) when `BBR_WITH_DOBBY=ON`.
- An Android `arm64-v8a` CI build that uploads `libfmob.so` as a workflow artifact.
- An Android-only `JNI_OnLoad` bootstrap that forwards FMOD's JNI initializer and attempts hook installation when the bridge is loaded.
- A layout-preserving DEX patcher at `tools/patch_bbr1_dex_load.py`. The XAPK packager applies it to `classes2.dex`, changing the four-byte library name from `fmod` to `fmob`.
- The bridge library is named `libfmob.so` so the existing DEX string can be changed without changing DEX string lengths or offsets.

These items compile and pass automated tests. They have **not** been validated inside a running copy of BBR1.

## Target build and offsets

- Game ELF Build ID: `227943f23e818c588b4f626bc2eeb84e`
- Add named float action candidate: `libmain.so + 0x516AEC`
- Latch named button action candidate: `libmain.so + 0x516A60`
- Intended pre-update hook candidate: `libmain.so + 0x515C40`
- Default remote controller index for the first local experiment: `1`
- Bridge ELF Build ID from the last recorded build: `19339384c04834b35f2f6df3132fa6dd0d884922`
- Bridge SHA-256 from the last recorded build: `efefb889271bcbc307b49e29185bcf85a2e6d3de5f59c08412c2a42d07961bb3`

The runtime module base must be obtained after the shared library is loaded. A file offset alone is not a callable address. Re-check the bridge hash after any source change; the recorded hash above is historical, not a promise about the current artifact.

## Build and test on a host

```sh
cmake -S android/bridge -B build/bbr-bridge -DBBR_BUILD_TESTS=ON -DBBR_WITH_DOBBY=ON
cmake --build build/bbr-bridge --parallel
ctest --test-dir build/bbr-bridge --output-on-failure
```

## Hook status and remaining integration

With `BBR_WITH_DOBBY=ON`, `bbr_install_dobby_input_hook` uses the pinned Dobby backend to install a detour at the candidate update address. `bbr_install_loaded_dobby_input_hook` locates a loaded `libmain.so`, extracts its GNU Build ID, and refuses the hook unless it matches the inspected target.

The bridge currently exports JNI entry points named `nativePublishRemoteInput` and `nativeIsInputHookInstalled`. **The corresponding Java native declarations and the Android WebSocket client are not yet integrated.** Consequently, no network data currently reaches `bbr_publish_remote_input`. The JNI symbols alone do not create a callable Java API.

The hook has not been observed in a running game. The input-manager pointer and function ABI have not been runtime-validated. The bridge's load-time hook attempt has no proven retry path if `libmain.so` is not ready at that exact moment. The second `VuCarEntity` has not been spawned, and no remote-car pose path has been proven.

## Required next integration steps

1. Add Java native declarations matching the exported JNI signatures, or use explicit `RegisterNatives` with verified class/method descriptors.
2. Add an Android WebSocket client that joins a room, validates and merges partial action updates into a complete snapshot, and calls the native publisher at a bounded rate.
3. Add a safe hook-install retry/handshake and expose the actual install result to the Android layer. Do not report the bridge as active merely because `JNI_OnLoad` succeeded.
4. Test on the exact version 2026.11.02 / version code 220 build. Capture logcat evidence for FMOD forwarding, Build ID match, hook installation, and remote input receipt.
5. Separately implement and validate a remote visual entity or ghost playback path. Input relay alone does not create a second car or synchronize a race.

The network thread must only publish complete snapshots. The game update hook must be the only place that invokes the game's input manager methods.

## Android build artifact

The GitHub Actions artifact named `bbr-remote-input-arm64` contains only `libfmob.so`. It is not an APK and cannot be installed by tapping it. A passing CI build proves compilation and host tests, not that the hook installs or that multiplayer gameplay works.


### Startup retry

The Android JNI bootstrap now starts one detached, bounded retry worker after FMOD JNI initialization. It checks for the exact inspected `libmain.so` Build ID and retries hook installation at 50 ms intervals for up to five seconds. This closes the previous one-shot timing gap where a transient module-visibility delay could leave the bridge permanently inactive. It logs the retry count and final outcome.

This is still only a startup robustness change. It does not add the Java declarations, WebSocket client, runtime proof of the hook ABI, or a second car. Device logcat validation remains mandatory before relying on the hook.


The retry worker now also emits a short Android Toast when the hook succeeds or when the five-second retry window expires. This is diagnostic feedback only; a success toast means the detour backend reported success, not that remote controls or a second car are functional. Physical-device launch testing is still required.