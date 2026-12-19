# Ghost-recorder callback and recording-file investigation — build 2026.11.02

## Scope

Static analysis of the user-supplied Android ARM64 build. No game code was executed and no proprietary binary or extracted asset is included in this repository.

## Callback-wrapper RTTI (not a concrete recorder class)

The RTTI record around 0x835060 points to the mangled string at 0x1453c4:

`9VuMethod1I15VuGhostRecordervfE`

This is a `VuMethod1` callback/method-wrapper specialization whose target method belongs to a type named `VuGhostRecorder`. It is **not** the RTTI name of a concrete `VuGhostRecorder` instance class. The vtable address point around 0x835088 therefore belongs to the callback wrapper, not to the recorder itself.

The wrapper vtable includes methods at 0x3cb098, 0x416c84, 0x3caafc, 0x3cb178, 0x3ca688, 0x416d58 and JNI bridge helpers. The method at 0x3ca688 builds internal arrays from two configuration collections, using records of size 0x38 bytes. A nearby routine at 0x3ca9ac iterates similarly sized records and compares time-like values against a global clock before dispatching a stored callback. These are consistent with a callback/timeline subsystem, but they do not decode a ghost recording stream.

A native allocation path around 0x415b40 creates an 0x58-byte object, installs the vtable address point 0x835088, and stores the object in a global slot at 0x8c66d8. This confirms that the callback wrapper is instantiated. It still does not establish that a concrete recorder object is instantiated in the active race path.

## Evidence for a persisted recording file

A separate native routine at 0x3b2114 constructs a path ending in the literal `recording.bin`. It reads an object pointer from [this + 0x168], obtains a string-like value from it, forms the filename, then passes a data pointer and byte count from offsets +0x8 and +0x10 to helper 0x552bac.

The helper uses a global storage abstraction to open/create a file-like handle, write the supplied bytes, then close/release the handle. After the write attempt, the caller frees the owned data buffer and holder object and clears [this + 0x168]. This is consistent with a one-shot flush/save-and-release operation, not a per-frame live update method.

The relocation for 0x3b2114 is at 0x87fda0. Adjacent relocations resolve to executable functions rather than the expected Itanium ABI vtable header/typeinfo pair. Nearby metadata includes a `VuEliminationGame` typeinfo record, but there is no direct relocation tying the writer slot to that class. Its containing data structure and owning class are **not established**. Do not attribute this writer to `VuEliminationGame` or `VuGhostRecorder` without additional evidence.

## What is and is not established

- A callback-wrapper type refers to a method on a type named `VuGhostRecorder`.
- The callback wrapper is instantiated and has a populated vtable.
- The build has a binary file-write path for a file named `recording.bin`.
- No direct connection has been proven between the callback wrapper and the recording-file writer.
- A concrete `VuGhostRecorder` class constructor, vtable, active instance, and recording API remain unlocated.
- The on-disk `recording.bin` layout has not been decoded into timestamps or vehicle transforms.

## Next reverse-engineering targets

1. Trace the target method pointer stored in the `VuMethod1<VuGhostRecorder, void>` wrapper and locate the concrete recorder method implementation.
2. Trace callers of the `recording.bin` writer and identify the producer of its byte buffer.
3. Determine whether the writer buffer and FollowLeader APF recording resources share a format.
4. Only then assess whether the recording system can accept live network samples.

No multiplayer APK has been produced. The Node.js room relay remains a separate prototype and is not integrated into the game.
