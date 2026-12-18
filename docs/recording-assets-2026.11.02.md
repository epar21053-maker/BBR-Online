# Recording assets investigation — Android build 2026.11.02

## Input and handling

- Input: user-supplied XAPK `com.vectorunit.purple.googleplay-220_arm64-v8a.xapk`.
- Package: `com.vectorunit.purple.googleplay`, version label `2026.11.02`, version code `220`, ABI `arm64-v8a`.
- The archive was inspected statically. No APK or game asset was executed.
- The XAPK and extracted proprietary assets are not committed to this repository.

## Assets.apf parsing result

The `base.apk` contains `assets/Assets.apf` (75,452,392 bytes). Its header begins with `FPUV` and reports APF version 5.

Header fields observed in this build:
- directory offset: `0x047c2f4c` (75,247,436)
- directory entry count: 3,378
- directory length: 204,956 bytes
- platform marker: `GooglePlay`

The directory is parseable as NUL-terminated asset name followed by four little-endian 32-bit values (data offset, decoded size, stored size, decoded-data FNV-1a-32), then two 16-bit values (asset version and compression identifier). This layout consumed the directory exactly: 3,378 entries ended at `directory_offset + directory_length`.

Compression identifiers present:
- `0`: stored bytes
- `1`: zlib
- `2`: raw LZMA1 stream; the first five bytes contain LZMA properties and dictionary size, and the known decoded size is required because the stream has no end marker.

All 3,378 entries were decoded successfully. Every decoded size and FNV-1a-32 checksum matched the directory metadata. No entries were skipped or failed validation.

## Recording assets found

The archive contains 14 assets under `VuGenericAsset/Recordings/`:

- `Background_DrivebyA`
- `Background_DrivebyB`
- `Background_DrivebyBackA`
- `Background_DrivebyBackB`
- `Background_DrivebyBackC`
- `Background_DrivebyC`
- `Background_DrivebySillyA`
- `SeriesB_Event06`
- `SeriesC_Event12`
- `SeriesE_Event03`
- `SeriesF_Event06`
- `SeriesG_Event09`
- `SeriesH_Event12`
- `Test`

There are seven Background_Driveby entries, six Series entries, and one Test entry.

These are binary assets, not merely strings in the executable. Their initial bytes contain a length field, vehicle identifier, a small integer and customization strings, followed by opaque binary payload. The payload has not yet been decoded into a verified sequence of vehicle transforms or timestamps. In several assets, the first aligned six 32-bit values after the metadata are numerically plausible as a position plus orientation-like tuple. Examples include `Background_DrivebyA` (-16.147, -191.634, 4.314, -0.066, 0.044, -0.140) and `SeriesB_Event06` (-387.060, -73.477, -49.123, -0.003, -0.010, -0.016). Similarity to transform data is a hypothesis only: the sample stride, field meaning, and subsequent encoding have not been established, and other recordings do not begin with a clean aligned float tuple.

## Native-code connection

In `libmain.so`, a native routine around address `0x3b2334` builds a resource path by appending the literal `Recordings/` to a name supplied by its object, then passes that path into the game's resource lookup path. It allocates a `0xF00`-byte object after loading the resource.

The same code path references configuration/UI strings including:
- `Intro`, `PreGame`, `Game`, `PostGame`
- `HUDs/FollowLeaderPreGameHUD`
- `HUDs/FollowLeaderGameHUD`
- `HUDs/FollowLeaderChallengePostGameHUD`
- `HUDs/FollowLeaderPostGameHUD`

This links the recording resource loader to a FollowLeader challenge/game flow. It makes the recordings a promising lead for understanding prerecorded leader-car behavior, but it does **not** prove that the binary payload is a general-purpose ghost replay, nor that it can accept live network samples.

The separate `VuGhostCarPlaybackEntity` path that constructs `GhostCar%d` remains distinct. No verified bridge between that path and `VuGenericAsset/Recordings` has been established.

## Current conclusion and next checks

1. The build definitely contains recording resources loaded by native game code.
2. The resource loader is associated with a FollowLeader challenge flow.
3. The opaque recording payload's sample layout, timing representation, and coordinate transforms remain unknown.
4. No live remote-car injection point has been verified.
5. The next reverse-engineering step is to trace the native recording parser/update loop and map its payload fields to vehicle transforms. Only after that can we assess whether a live relay can feed it or whether a separate remote entity is required.

A multiplayer APK is not yet available. The current server relay is not integrated into the game.
