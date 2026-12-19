# Ghost recorder and recording-file investigation — build 2026.11.02

## Scope

Static analysis of the user-supplied Android ARM64 build. No game code was executed and no proprietary binary or extracted asset is included in this repository.

## VuGhostRecorder type metadata

The native image contains RTTI for VuGhostRecorder (type-name string at virtual address 0x1453c4). Its RTTI record is around 0x835060; the vtable address point is 0x835088. The relocation table resolves the vtable slots as follows:

| Slot address | Resolved method | Observation |
|---|---:|---|
| 0x835088 | 0x3cb098 | Destructor-like routine; unlinks the object and releases its owned storage. |
| 0x835090 | 0x416c84 | Second destructor/deleting-destructor entry. |
| 0x835098 | 0x2b4b4c | Immediate return. |
| 0x8350a0 | 0x2b4b50 | Immediate return. |
| 0x8350a8 | 0x3caafc | Thunk dispatching through a global manager's virtual slot at offset 0x50. |
| 0x8350b0 | 0x3cb178 | Clears global pointer at 0x8c66d8. |
| 0x8350b8 | 0x3ca688 | Allocates/registers a small callback-like object and builds internal arrays from two configuration collections. |
| 0x8350c0 | 0x416d58 | Dispatches through a global object at 0x989738. |
| 0x8350c8 | 0x415f38 | JNI bridge wrapper; calls a virtual readiness/check method, then routes to Android JNI when enabled. |
| 0x8350d0 | 0x415f84 | JNI bridge wrapper. |
| 0x8350d8 | 0x415fc0 | JNI bridge wrapper returning a boolean-like result. |
| 0x8350e0 | 0x4160a8 | JNI bridge helper. |
| 0x8350e8 | 0x4160e4 | JNI bridge helper. |
| 0x8350f0 | 0x41655c | JNI bridge helper handling a string-like argument and mode value. |

This confirms a concrete native type and a populated virtual method table, rather than only an isolated RTTI string. It does not yet prove that this class is instantiated in the active race path, nor identify a method that accepts externally supplied vehicle transforms.

The method at 0x3ca688 reads two configuration collections and appends records of size 0x38 bytes to an internal array. The nearby routine at 0x3ca9ac iterates similarly sized records and compares time-like values against a global clock before dispatching a stored callback. These routines may belong to a callback/timeline subsystem; their exact semantic relationship to ghost recording is not established, so they are not treated as a decoded replay parser.

## Evidence for a persisted recording file

A separate native routine at 0x3b2114 constructs a path ending in the literal recording.bin. It obtains a data pointer and byte count from an object at offset 0x168, then calls 0x552bac.

The helper at 0x552bac uses a global storage abstraction: it opens/creates a file-like handle through a virtual method, writes the supplied buffer with the supplied byte count, then closes/releases the handle. This is strong evidence that the game has a binary recording-file write path.

The current disassembly does not yet prove that this writer is called by VuGhostRecorder, nor that the on-disk recording.bin layout is identical to the VuGenericAsset/Recordings/* resource payloads. Treat those as two related-looking but not yet connected mechanisms.

## What this changes for multiplayer feasibility

- There is a native VuGhostRecorder class with a real vtable.
- The build has a file-writing path for a file named recording.bin.
- The build also has FollowLeader resources under VuGenericAsset/Recordings/ and a native loader for that resource directory (see recording-assets-2026.11.02.md).
- These findings strengthen the case that BBR1 has a recording/playback feature family.
- They still do not identify the serialized sample schema, timebase, coordinate space, playback entity creation path, or a supported way to inject live network state.

## Next reverse-engineering targets

1. Trace callers of the recording.bin writer and identify who owns the object at offset 0x168.
2. Trace the data producer that fills the writer's buffer and determine whether it contains timestamps and car transforms.
3. Find constructor/registration call sites for VuGhostRecorder and establish whether it is active in normal races.
4. Compare the serialized file format with the FollowLeader APF resource payloads.
5. Only after these steps, assess whether a live relay can feed an existing playback object or whether a separate remote vehicle entity is needed.

No multiplayer APK has been produced. The Node.js room relay remains a separate prototype and is not integrated into the game.


## Follow-up: writer method is installed in a separate vtable

The relocation table contains a function-pointer entry for 0x3b2114 at relocation slot 0x87fda0. This is a vtable/data relocation, not a direct BL call found in the disassembly. The surrounding table contains neighboring methods from the same broad 0x3b1xxx–0x3b7xxx code family. This narrows the next step: identify the RTTI/header for the table containing 0x87fda0 and then locate the object's construction/registration path. It still does not identify that table as VuGhostRecorder.

The writer routine itself has a clear ownership sequence: it reads an object pointer from [this + 0x168], asks a helper to obtain a string-like value from that object, creates a filename string using the literal recording.bin, then passes the data pointer and byte count from offsets +0x8 and +0x10 to the storage helper. After the write attempt, it frees the owned data buffer and object and clears [this + 0x168]. This is consistent with a one-shot flush/save-and-release operation, rather than a per-frame live update method.

Important correction in interpretation: the writer's vtable relocation is separate from the VuGhostRecorder vtable at 0x835088. No direct reference currently ties the recording.bin writer to VuGhostRecorder. The two mechanisms must remain separate until a constructor, caller, or shared data object proves the connection.


## Re-check of the writer's containing table (classification remains open)

A deeper relocation-table check does not justify the earlier tentative attribution of the writer to VuEliminationGame. The relocation at 0x87fda0 resolves to 0x3b2114, but the adjacent entries at 0x87fd98 and 0x87fd90 resolve to executable functions (0x3b20ac and 0x3b2090), not to the expected Itanium ABI vtable header/typeinfo pair. The nearby typeinfo metadata includes a VuEliminationGame class-name record, but there is no direct relocation from the writer's slot to that class's typeinfo object. Therefore the function's containing data structure may be a callback/function table or a secondary structure, and its owning class is **not established**.

This supersedes any informal attribution of 0x3b2114 to VuEliminationGame. The reliable conclusions remain limited to the writer's observed behavior: it reads the object at this+0x168, obtains a byte buffer and size, forms the filename recording.bin, calls the storage helper, then frees and clears the buffer holder. The owning class and producer of the buffer remain unknown.


## Important RTTI correction: the named type is a method wrapper, not the recorder class

The RTTI record at 0x835060 points to the mangled name string at 0x1453c4. That string is `9VuMethod1I15VuGhostRecordervfE`, which demangles structurally as a `VuMethod1` callback/method-wrapper specialization whose target method belongs to `VuGhostRecorder`. It is **not** the RTTI name of a concrete `VuGhostRecorder` instance class. The vtable at address point 0x835088 therefore belongs to this callback-wrapper type. Its slot at 0x8350b8 resolves to 0x3ca688, but that function must not be described as a VuGhostRecorder member method without further proof.

This corrects the earlier wording in this report and in prior investigation notes that treated the presence of the mangled string as direct RTTI evidence for a VuGhostRecorder class. The safe conclusion is narrower: the binary contains a callback wrapper referring to a method on a type named VuGhostRecorder. A standalone recorder class constructor, vtable, active instance, and recording API are still unlocated.
