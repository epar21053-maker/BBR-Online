# Native remote-input bridge core

This directory contains a host-testable C++ core for feeding validated remote control snapshots into the exact BBR1 ARM64 build inspected by this project.

## Implemented here

- A thread-safe snapshot publisher with a lock-free reader for the game thread.
- Validation of all five normalized float actions.
- A 200 ms stale-input timeout which returns neutral input and releases held buttons on the next update.
- Resolution of the two verified internal input methods only when the supplied ELF build ID matches the inspected build.
- Application of the five float actions and two one-update button latches through the existing `VuInputManagerImpl` methods.
- A generic pre-update detour wrapper that preserves the original manager-update call and its `deltaTime`.
- An optional Dobby backend adapter, fetched from a fixed upstream commit (0932d69) when `BBR_WITH_DOBBY=ON`.
- An Android `arm64-v8a` CI build that uploads `libfmob.so` as a workflow artifact.
- An Android-only `JNI_OnLoad` bootstrap that attempts automatic hook installation on bridge load and logs the result to logcat.
- The Android library output is named `libfmob.so` so the target DEX's existing four-byte `fmod` string can be changed in-place to `fmob`, without changing string-table offsets or method code size. The bridge forwards to the already-loaded `libfmod.so` JNI initializer.
- A compatibility forwarder that calls the exported `JNI_OnLoad` of the already-loaded `libfmod.so`, because the minimal DEX patch reuses the game's original first `System.loadLibrary("fmod")` call to load the bridge. This has compiled in CI but has not been runtime-tested in BBR1.

## Target build and offsets

- ELF build ID: `227943f23e818c588b4f626bc2eeb84e`
- Add named float action: `libmain.so + 0x516AEC`
- Latch named button action: `libmain.so + 0x516A60`
- Intended pre-update hook point: `libmain.so + 0x515C40`
- Default remote controller index for the first local experiment: `1`
- Latest bridge ELF Build ID: `19339384c04834b35f2f6df3132fa6dd0d884922`
- Latest bridge SHA-256: `efefb889271bcbc307b49e29185bcf85a2e6d3de5f59c08412c2a42d07961bb3`

The runtime module base must be obtained after the shared library is loaded. The file offset alone is not a callable address.

## Build and test on a host

```sh
cmake -S android/bridge -B build/bbr-bridge -DBBR_BUILD_TESTS=ON -DBBR_WITH_DOBBY=ON
cmake --build build/bbr-bridge --parallel
ctest --test-dir build/bbr-bridge --output-on-failure
```

## Hook status and remaining integration

With `BBR_WITH_DOBBY=ON`, `bbr_install_dobby_input_hook` uses the pinned Dobby backend to install a detour at the target update address. `bbr_install_loaded_dobby_input_hook` first finds a loaded `libmain.so`, extracts its GNU Build ID, and refuses the hook unless it matches the inspected target. The Android arm64 CI job produces `libfmob.so` as an artifact. The hook has **not** been installed in a running BBR1 process.

The bridge now locates and verifies a live `libmain.so` mapping by ELF Build ID, forwards FMOD's JNI startup, and attempts to install the Dobby hook for remote controller index 1. The proposed minimal DEX edit reuses the existing first `System.loadLibrary("fmod")` call and changes only its string operand. The DEX edit itself has not yet been added to the repository or rebuilt into an APK. The hook has not been observed in a running game, the manager pointer/ABI has not been runtime-validated, the second `VuCarEntity` has not been spawned, and no modified APK has been packaged/signed. Call the installer during early game startup before the input manager update can run; this avoids the small installation window before the original trampoline is published.

The bridge function must be called on the game's update thread. The WebSocket/network thread should only publish complete snapshots through `bbr_publish_remote_input`. A partial WebSocket action map must be merged by the Android client into a complete snapshot before publishing.


## Android build artifact

The GitHub Actions workflow has a separate `android-arm64` job. On success, download the artifact named `bbr-remote-input-arm64` from the workflow run. It contains only `libfmob.so`; it is **not** an APK and cannot be installed by tapping it. The bridge's JNI bootstrap only runs after Android loads the library, so a separate startup integration step is still required.
