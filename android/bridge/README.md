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
- An Android-only `JNI_OnLoad` bootstrap that forwards FMOD's JNI initializer and starts a bounded background hook bootstrap.
- The hook bootstrap waits up to five seconds for `libmain.so`, logs its runtime Build ID and load bias, refuses a mismatched build, and retries Dobby installation up to eight times without blocking the game startup thread.
- Stable Logcat markers: `FMOD_FORWARD_OK/FAILED`, `HOOK_BOOTSTRAP_STARTED/SCHEDULED`, `GAME_MODULE_WAIT/FOUND/TIMEOUT`, `GAME_BUILD_MISMATCH`, `INPUT_HOOK_RETRY/INSTALLED/FAILED`.
- A layout-preserving DEX patcher at `tools/patch_bbr1_dex_load.py`. The XAPK packager applies it to `classes2.dex`, changing the four-byte library name from `fmod` to `fmob`.
- The bridge library is named `libfmob.so` so the existing DEX string can be changed without changing DEX string lengths or offsets.

These items compile and pass automated tests. They have **not** been validated inside a running copy of BBR1.

## Target build and offsets

- Game ELF Build ID: `227943f23e818c588b4f626bc2eeb84e`
- Add named float action candidate: `libmain.so + 0x516AEC`
- Latch named button action candidate: `libmain.so + 0x516A60`
- Intended pre-update hook candidate: `libmain.so + 0x515C40`
- Default remote controller index for the first local experiment: `1`

The runtime module base must be obtained after the shared library is loaded. A file offset alone is not a callable address.

## Build and test on a host

```sh
cmake -S android/bridge -B build/bbr-bridge -DBBR_BUILD_TESTS=ON -DBBR_WITH_DOBBY=ON
cmake --build build/bbr-bridge --parallel
ctest --test-dir build/bbr-bridge --output-on-failure
```

## Hook status and remaining integration

With `BBR_WITH_DOBBY=ON`, `bbr_install_dobby_input_hook` uses the pinned Dobby backend to install a detour at the candidate update address. `bbr_install_loaded_dobby_input_hook` locates a loaded `libmain.so`, extracts its GNU Build ID, and refuses the hook unless it matches the inspected target.

The bridge currently exports JNI entry points named `nativePublishRemoteInput` and `nativeIsInputHookInstalled`. **The corresponding Java native declarations and the Android WebSocket client are not yet integrated.** Consequently, no network data currently reaches `bbr_publish_remote_input`. The JNI symbols alone do not create a callable Java API.

The new retry/diagnostic bootstrap is a source-level improvement, not proof of a successful runtime hook. The input-manager pointer and function ABI have not been runtime-validated. The second `VuCarEntity` has not been spawned, and no remote-car pose path has been proven.

## Required next integration steps

1. Build a new test XAPK containing this updated bridge and install it over the existing test build only if Android accepts the same signing identity.
2. Capture Logcat and verify `FMOD_FORWARD_OK`, `GAME_MODULE_FOUND` with the expected Build ID, and `INPUT_HOOK_INSTALLED`. If these are absent, inspect the exact failure marker before proceeding.
3. Runtime-validate that the hooked update function is called and that the manager pointer/ABI are correct before sending any input into it.
4. Add Java native declarations matching the exported JNI signatures, or use explicit `RegisterNatives` with verified class/method descriptors.
5. Add an Android WebSocket client that joins a room, validates and merges partial action updates into a complete snapshot, and calls the native publisher at a bounded rate.
6. Separately implement and validate a remote visual entity or ghost playback path. Input relay alone does not create a second car or synchronize a race.

The network thread must only publish complete snapshots. The game update hook must be the only place that invokes the game's input manager methods.

## Android build artifact

The GitHub Actions artifact named `bbr-remote-input-arm64` contains only `libfmob.so`. It is not an APK and cannot be installed by tapping it. A passing CI build proves compilation and host tests, not that the hook installs or that multiplayer gameplay works.
