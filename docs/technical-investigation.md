# BBR1 compatibility investigation

## Target details reported in this conversation

- Android package: `com.vectorunit.purple.googleplay`
- Version label: `2026.11.02`
- Version code: `220`
- ABI: `arm64-v8a`
- Supplied filename: `com.vectorunit.purple.googleplay-220_arm64-v8a.xapk`

These details still need confirmation from the actual package metadata. The XAPK is intentionally not stored in this repository.

## Investigation checklist

1. Enumerate APK/split contents and verify package, version, signatures and ABI.
2. Identify engine/runtime and native libraries.
3. Verify whether the nearby-connection and split-screen symbols mentioned in preliminary discussion exist in this exact build.
4. Locate race lifecycle and vehicle-state representation.
5. Determine whether existing nearby transport can be bridged to an internet relay.
6. Establish reversible testing that leaves the original installation intact.

## Guardrails

- Never commit proprietary APK/XAPK files, extracted assets, signing keys or credentials.
- Do not infer online multiplayer support merely from nearby-connection or split-screen symbols.
- Start with static inspection; do not execute untrusted APKs on a development machine.
- Do not redistribute modified game packages or assets without permission.
