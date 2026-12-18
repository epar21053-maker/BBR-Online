# APF extraction research — BBR1 Android build

## Why this step matters

The native investigation found a resource-backed ghost playback path (GhostCar%d) but did not identify the ghost sample schema. The next useful input is the resource/database index inside the exact build's Assets.apf.

The previously inspected XAPK contains base.apk, and the earlier package inspection found assets/Assets.apf inside that base APK. The XAPK and extracted proprietary assets must remain local and must not be committed here.

## Independently inspected community tooling

Two public community projects document BBR1 APF extraction:

- [BBR APF Studio](https://github.com/boyoftime/bbr-apf-studio) advertises BBR1 Android APF import/extraction. Its README says it is a Windows 10/11 x64 desktop installer and supports databases, textures and audio. It does not decode 3D models, animations or collision meshes. The repository's license page states personal/non-commercial use and restrictions on redistribution/modification/reverse-engineering of the tool. Treat it as an optional end-user tool, not a dependency or code source for this project.
- [Beach Buggy Racing Hell Version toolkit](https://github.com/boyoftime/beach-buggy-racing-hell-version) publishes a Python extraction workflow in Master bbr afp cracker/1_extract.py and tools/apf_extract.py. The inspected extractor reads the FPUV APF header/directory, extracts each entry, and handles compression flags for uncompressed, zlib, LZMA and Snappy payloads. It writes raw .bin entries, attempts to decode VUJB / BBR2JB structures to JSON, and attempts PNG output for VuTextureAsset/ entries.

The second repository is useful as a format-research reference. No code has been copied into this repository, and no license grant for reusing those scripts has been established.

## Extraction workflow for the supplied XAPK

On a Windows PC:

1. Make a working copy of the supplied com.vectorunit.purple.googleplay-220_arm64-v8a.xapk.
2. Open the XAPK as a ZIP archive and extract base.apk.
3. Open base.apk as a ZIP archive and extract assets/Assets.apf.
4. Keep the original file unchanged. Use a compatible BBR1 Android APF extractor (for example, BBR APF Studio's Import tab) to extract the archive to a separate folder.
5. Search the extracted filenames and decoded JSON for GhostCar, VuGhostRecorder, GhostCarPlayback, Ghost, and the native configuration keys NearFadeDist, FarFadeDist, EndFadeOutTime, GameType, Games, TrailPfx, and Name.

Do not repack or install modified files as part of this investigation. This is a read-only extraction step.

## What to return to the investigation

The most useful output is a text listing of paths containing the search terms above, plus the surrounding JSON entries for any matches. If there are no matches, report that too. Do not upload the full extracted asset tree or proprietary assets to GitHub.

## Current status and limitations

- The exact XAPK metadata and native library findings are recorded in build-2026.11.02-inspection.md.
- The existence of assets/Assets.apf was established during the earlier local XAPK inspection; the archive has not yet been extracted and searched for ghost resources in this pass.
- Neither public tool has been tested against this exact version 2026.11.02 / version code 220 artifact in the current pass.
- APF extraction alone will not reveal the native ghost sample layout or prove that playback can accept live network data.
- The online WebSocket relay remains separate from the game. There is still no verified in-game remote-car injection point and no installable multiplayer APK.
