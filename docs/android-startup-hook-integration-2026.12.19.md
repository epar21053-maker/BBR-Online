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

It executes after the superclass `SDLActivity.onCreate`, which loads SDL and `libmain.so`. The least invasive DEX change is to change only the string loaded by the first call from `fmod` to `fmob`. Both strings are four ASCII bytes. A checked-in patcher updates the existing string-data bytes in place, verifies the DEX UTF-16 string ordering, and recalculates the SHA-1 signature and Adler-32 checksum. The invoke instruction and every DEX offset remain unchanged. The native library is correspondingly named `libfmob.so`.

Because `libmain.so` already has `DT_NEEDED: libfmod.so`, FMOD is mapped before this Java call. Its `libfmod.so` exports `JNI_OnLoad`. The bridge now obtains the already-loaded FMOD handle using `dlopen("libfmod.so", RTLD_NOW | RTLD_NOLOAD)`, resolves its `JNI_OnLoad`, and forwards the same `JavaVM*` before attempting the BBR input hook. The later `fmodstudio` load call remains unchanged.

This is a carefully bounded compatibility strategy, not yet device-validated. The FMOD forwarder compiles and passes CI, but calling a vendor library's `JNI_OnLoad` manually must still be tested in the actual game process before relying on it.

The intended runtime order is:

1. `SDLActivity.onCreate` loads SDL and `libmain.so` (which also loads `libfmod.so` as a dependency).
2. The original first `System.loadLibrary` call loads `libbbr_remote_input.so`.
3. Bridge `JNI_OnLoad` forwards to FMOD's exported `JNI_OnLoad`.
4. The bridge verifies the loaded game's GNU Build ID and attempts the Dobby detour at `libmain.so + 0x515C40`.
5. The original `System.loadLibrary("fmodstudio")` call executes as before.

The exact DEX string edit has been tested against the supplied `classes2.dex` locally: `fmod` becomes `fmob`, the DEX size and all offsets remain unchanged, and both DEX integrity fields are recalculated. Automated unit tests for the patcher are being added to CI. No rebuilt APK has been installed or launched on a device.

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
- Library: `libfmob.so`
- ELF Build ID: `3dc27daecbab0a7e6de688a7221aa52cfefffe94`
- SHA-256: `910d80c3fdad311104d57edf6f82def23e112df4dd1c5a8aeed816d52a47ebaf`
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


## Separate-package smoke-test builder

A local packager is now checked in at `tools/build_test_xapk.py`. It creates a separate application ID, `com.vectorunit.purple.bbronline1`, while keeping the Java class name `com.vectorunit.purple.googleplay.MainActivity` intact for the native JNI exports. The new ID is the same byte length as the original, so the binary XML string pool can be patched without moving its offsets. Provider authorities and the app's custom dynamic-receiver permission are changed with the package ID.

The packager:
- patches the base APK's `classes2.dex` string from `fmod` to `fmob`;
- inserts `libfmob.so` into the arm64 configuration split;
- rewrites all split manifests to the test package ID;
- removes stale Play signing stamps and old signature files;
- signs every split with one supplied test keystore;
- stores and 4 KiB-aligns native libraries in the arm64 split;
- updates XAPK metadata and emits a new XAPK.

The DEX patcher was run against the supplied real `classes2.dex`: it changed exactly one string ID, referenced once by `MainActivity.onCreate`; `fmodstudio` remains intact. DEX size and offsets are unchanged, and the SHA-1/Adler-32 fields validate. Unit tests for the DEX patcher and binary-manifest package rewrite pass in CI run [50470970565](https://github.com/epar21053-maker/BBR-Online/actions/runs/50470970565).

The packager itself has not yet been run end-to-end on the supplied XAPK, and the resulting split set has not been installed on a device. It produces a **hook smoke-test package only**, not a multiplayer game. It requires Python 3, `keytool`, `jarsigner`, a test keystore and its password in `BBR_KEYSTORE_PASSWORD`.


## Produced local smoke-test XAPK

A local test package was assembled from the user's supplied XAPK and the CI-built `libfmob.so`:

- Output: `BBR-Online-hook-smoke-test.xapk`
- Package ID: `com.vectorunit.purple.bbronline1` (can coexist with the Play package)
- Six APK splits retained and re-signed with one generated test certificate.
- All six split APK v1 signatures pass `jarsigner -verify`.
- DEX patch: exactly one `fmod` string becomes `fmob`; `fmodstudio` remains.
- Native library: stored uncompressed and 4 KiB aligned in the arm64 split.
- XAPK metadata and all split package IDs were checked.

This artifact is a **startup/hook smoke test only**. It has not been installed or launched on a physical Android device, so FMOD JNI forwarding and actual Dobby hook installation remain unverified. It does not contain a WebSocket client or second car and cannot yet be used for an online race. The local test keystore must be preserved if a later build should update this test package; otherwise Android will require uninstalling the old test package before installing a build signed with a different key.


## Bounded startup retry update — 2026-12-20

The JNI bootstrap no longer makes a single load-time hook attempt. After forwarding FMOD's JNI initializer, it starts one detached worker that retries discovery/installation of the inspected `libmain.so` hook every 50 ms, for at most 100 attempts (five seconds). The worker exits immediately after a successful install and emits periodic progress plus a final failure message to logcat.

This addresses only the startup-order race identified above. It does not establish that Dobby's trampoline or the candidate function ABI is correct on-device. The Java native declarations, WebSocket input client, runtime validation of the remote controller index, and second-car lifecycle remain unimplemented. The next acceptance test is still a physical-device launch with logcat evidence showing the target Build ID and successful hook installation.


### Visible diagnostic result — 2026-12-20

The retry worker now attempts to show a short Android Toast after the bounded retry: either `BBR Online: native input hook active` or `BBR Online: input hook failed (diagnostic build)`. This gives a smoke-test user visible feedback without requiring logcat. The success message reflects the hook backend return value only; it is not proof that the hook ABI is safe, that remote packets reach the bridge, or that a second car is present. The Toast path itself also needs on-device verification.