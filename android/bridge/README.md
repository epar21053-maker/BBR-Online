# Native remote-input bridge core

This directory contains a host-testable C++ core for feeding validated remote control snapshots into the exact BBR1 ARM64 build inspected by this project.

## Implemented here

- A thread-safe snapshot publisher with a lock-free reader for the game thread.
- Validation of all five normalized float actions.
- A 200 ms stale-input timeout which returns neutral input and releases held buttons on the next update.
- Resolution of the two verified internal input methods only when the supplied ELF build ID matches the inspected build.
- Application of the five float actions and two one-update button latches through the existing `VuInputManagerImpl` methods.

## Target build and offsets

- ELF build ID: `227943f23e818c588b4f626bc2eeb84e`
- Add named float action: `libmain.so + 0x516AEC`
- Latch named button action: `libmain.so + 0x516A60`
- Intended pre-update hook point: `libmain.so + 0x515C40`
- Default remote controller index for the first local experiment: `1`

The runtime module base must be obtained after the shared library is loaded. The file offset alone is not a callable address.

## Build and test on a host

```sh
cmake -S android/bridge -B build/bbr-bridge -DBBR_BUILD_TESTS=ON
cmake --build build/bbr-bridge --parallel
ctest --test-dir build/bbr-bridge --output-on-failure
```

## Important: not a game hook or APK yet

The function `bbr_before_input_manager_update` is the pre-update adapter that an AArch64 hook must call before forwarding to the original `0x515C40` function. This repository does **not** yet install that hook, locate/verify the live `libmain.so` mapping, load the bridge into the game process, spawn the second `VuCarEntity`, or package/sign a modified APK.

The bridge function must be called on the game's update thread. The WebSocket/network thread should only publish complete snapshots through `bbr_publish_remote_input`. A partial WebSocket action map must be merged by the Android client into a complete snapshot before publishing.
