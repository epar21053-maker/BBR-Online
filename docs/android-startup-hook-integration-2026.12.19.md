# Android startup loading path for the native BBR bridge — 2026-12-19

## Exact target application class

The supplied base APK contains `classes2.dex` with:

- Class: `com.vectorunit.purple.googleplay.MainActivity`
- Superclass: `org.libsdl.app.SDLActivity`
- Method: `onCreate(Landroid/os/Bundle;)V`

Static DEX inspection confirms that `MainActivity.onCreate` invokes the superclass implementation at the beginning of the method. The method then loads `fmod` and `fmodstudio` and initializes the game's Java-side helpers.

The SDL superclass owns the native-library loading path. Its `onCreate`/library initialization loads SDL and the main native game library before returning to the subclass. The bridge should therefore be loaded by the subclass immediately after the `invoke-super` returns.

## Proposed insertion point

Insert this call into the `MainActivity.onCreate` DEX code immediately after the superclass `onCreate` call:

```java
System.loadLibrary("bbr_remote_input");
```

This order is intentional:

1. `SDLActivity.onCreate` loads SDL and `libmain.so`.
2. Control returns to `MainActivity.onCreate`.
3. `System.loadLibrary("bbr_remote_input")` loads the bridge.
4. Android calls the bridge's `JNI_OnLoad`.
5. `JNI_OnLoad` discovers the already-loaded `libmain.so`, parses its GNU Build ID, and installs the Dobby detour only if the Build ID equals `227943f23e818c588b4f626bc2eeb84e`.

This is a static startup-order analysis. It has not yet been verified by launching a patched application on a device.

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

- CI run: [50465793629](https://github.com/epar21053-maker/BBR-Online/actions/runs/50465793629)
- Artifact: `bbr-remote-input-arm64`
- ELF Build ID: `fb62cc67b269ec36050e04d095b54ded6adcc209`
- SHA-256: `3b480c9402869eadfa041d2ee3866ac998c3b128ac440b4d6c8d37f4b120f856`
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
