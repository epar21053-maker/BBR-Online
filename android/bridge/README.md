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
- An Android `arm64-v8a` CI build that uploads `libbbr_remote_input.so` as a workflow artifact.

## Target build and offsets

- ELF build ID: `227943f23e818c588b4f626bc2eeb84e`
- Add named float action: `libmain.so + 0x516AEC`
- Latch named button action: `libmain.so + 0x516A60`
- Intended pre-update hook point: `libmain.so + 0x515C40`
- Default remote controller index for the first local experiment: `1`

The runtime module base must be obtained after the shared library is loaded. The file offset alone is not a callable address.

## Build and test on a host

```sh
cmake -S android/bridge -B build/bbr-bridge -DBBR_BUILD_TESTS=ON -DBBR_WITH_DOBBY=ON
cmake --build build/bbr-bridge --parallel
ctest --test-dir build/bbr-bridge --output-on-failure
```

## Hook status and remaining integration

With `BBR_WITH_DOBBY=ON`, `bbr_install_dobby_input_hook` uses the pinned Dobby backend to install a detour at the target update address. `bbr_install_loaded_dobby_input_hook` first finds a loaded `libmain.so`, extracts its GNU Build ID, and refuses the hook unless it matches the inspected target. The Android arm64 CI job produces `libbbr_remote_input.so` as an artifact. The hook has **not** been installed in a running BBR1 process.

The current repository still does **not** locate and verify the live `libmain.so` mapping on Android, load this library into the game process, prove that the manager pointer/ABI match at runtime, spawn the second `VuCarEntity`, or package/sign a modified APK. Call the installer during early game startup before the input manager update can run; this avoids the small installation window before the original trampoline is published.

The bridge function must be called on the game's update thread. The WebSocket/network thread should only publish complete snapshots through `bbr_publish_remote_input`. A partial WebSocket action map must be merged by the Android client into a complete snapshot before publishing.


## Android build artifact

The GitHub Actions workflow has a separate `android-arm64` job. On success, download the artifact named `bbr-remote-input-arm64` from that workflow run. It contains only the native bridge shared library; it is **not** an APK and cannot be installed by tapping it. It still needs a supported way to be loaded into the BBR1 process.
