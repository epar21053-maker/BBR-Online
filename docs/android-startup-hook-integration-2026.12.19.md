# Android startup loading path for the native BBR bridge — 2026-12-19

## Exact target application class

The supplied base APK contains `classes2.dex` with:

- Class: `com.vectorunit.purple.googleplay.MainActivity`
- Superclass: `org.libsdl.app.SDLActivity`
- Method: `onCreate(Landroid/os/Bundle;)V`

Static DEX inspection confirms that `MainActivity.onCreate` invokes the superclass implementation at the beginning of the method. The method then loads `fmod` and `fmodstudio` and initializes the game's Java-side helpers.

The SDL superclass owns the native-library loading path. Its `onCreate`/library initialization loads SDL and the main native game library before returning to the subclass. The bridge should therefore be loaded by the subclass immediately after the `invoke-super` returns.

## Smallest DEX hook point

The existing `MainActivity.onCreate` already contains this pair:

```java
System.loadLibrary("fmod");
System.loadLibrary("fmodstudio");
```

It executes after the superclass `SDLActivity.onCreate`, which loads SDL and `libmain.so`. The least invasive DEX change is to change only the string loaded by the first call from `fmod` to `bbr_remote_input`. The invoke instruction itself can remain unchanged; this avoids growing the method body or moving its exception/debug ranges.

Because `libmain.so` already has `DT_NEEDED: libfmod.so`, FMOD is mapped before this Java call. Its `libfmod.so` exports `JNI_OnLoad`. The bridge now obtains the already-loaded FMOD handle using `dlopen("libfmod.so", RTLD_NOW | RTLD_NOLOAD)`, resolves its `JNI_OnLoad`, and forwards the same `JavaVM*` before attempting the BBR input hook. The later `fmodstudio` load call remains unchanged.

This is a carefully bounded compatibility strategy, not yet device-validated. The FMOD forwarder compiles and passes CI, but calling a vendor library's `JNI_OnLoad` manually must still be tested in the actual game process before relying on it.

The intended runtime order is:

1. `SDLActivity.onCreate` loads SDL and `libmain.so` (which also loads `libfmod.so` as a dependency).
2. The original first `System.loadLibrary` call loads `libbbr_remote_input.so`.
3. Bridge `JNI_OnLoad` forwards to FMOD's exported `JNI_OnLoad`.
4. The bridge verifies the loaded game's GNU Build ID and attempts the Dobby detour at `libmain.so + 0x515C40`.
5. The original `System.loadLibrary("fmodstudio")` call executes as before.

The exact DEX edit has been validated structurally with a local parser, but no rebuilt APK has been installed or launched on a device.

## Native method declarations required on MainActivity

The current bridge exports JNI symbols matching these static native methods:

```java
private static native boolean nativePublishRemoteInput(
    float steering,
    float directSteering,
    float throttle,
    float brake,
    float powerUp,
    boolean powerSlide,
    boolean useAbility
);

private static native boolean nativeIsInputHookInstalled();
```

The first method publishes one complete seven-action snapshot into the native thread-safe buffer. The second reports whether the input-manager hook was successfully installed. Java declarations and the WebSocket client are not yet added to the APK.

## APK/split packaging requirements

The supplied XAPK is a split application, not one standalone APK. The bridge must be placed at:

```
lib/arm64-v8a/libbbr_remote_input.so
```

inside the arm64 configuration split (or an equivalent valid native-code split). The modified base and every retained split must be signed with the same signing certificate.

The original signing key is not available. Re-signing with a new key while keeping the original package name would prevent an in-place update over the Play-installed copy. To preserve the original installation, the test build should be a separate package variant, with its manifest application ID changed consistently and all splits signed with the same new test key. The Java class name can remain `com.vectorunit.purple.googleplay.MainActivity`; the exported JNI symbols are based on that class name, not the APK manifest application ID.

The manifest/resource/application-ID changes, DEX patch, split rebuild, signing and install test remain to be implemented.

## Artifact that has passed CI

The native shared library was built with Android NDK r27d for `arm64-v8a` / Android API 24. It was checked with `readelf` and its exported JNI symbols were verified.

- CI run: [50466429055](https://github.com/epar21053-maker/BBR-Online/actions/runs/50466429055)
- Artifact: `bbr-remote-input-arm64`
- ELF Build ID: `19339384c04834b35f2f6df3132fa6dd0d884922`
- SHA-256: `efefb889271bcbc307b49e29185bcf85a2e6d3de5f59c08412c2a42d07961bb3`
- Includes JNI forwarding to FMOD's exported `JNI_OnLoad`, plus Java-native exports for publishing an input snapshot and checking hook status.
- Target BBR1 `libmain.so` Build ID: `227943f23e818c588b4f626bc2eeb84e`

The bridge's required shared libraries are Android system libraries (`libdl`, `liblog`, `libm`, `libc`); the artifact does not require bundling `libc++_shared.so`.

## Remaining steps before a playable test

1. Patch the base APK's `classes2.dex` to load the bridge after `SDLActivity.onCreate` and add the two static native declarations.
2. Add the bridge to the arm64 split and change the test package application ID so the original Play installation remains untouched.
3. Rebuild and re-sign all retained splits with one test signing key.
4. Install the split set on an Android 14 device and inspect logcat for the Build ID check and hook-installation result.
5. Only after the hook installs, add the Java/WebSocket input sender and test the input values in a local two-car race.
6. Implement and verify the second `VuCarEntity` lifecycle and its `HumanDriver` configuration before claiming two-player gameplay.

## Current limitation

The `.so` is a validated native component, not an APK and not installable by itself. No modified base APK, rebuilt split set, signed test package, in-game hook observation, second car, or playable multiplayer race has been produced yet.
