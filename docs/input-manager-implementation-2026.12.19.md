# VuInputManagerImpl indexed action interface — 2026-12-19

## Scope and evidence

Static ARM64 analysis of the supplied BBR1 XAPK's `libmain.so`. This note ties the Human-driver action-query calls to the concrete native `VuInputManagerImpl` class and records its indexed read/write methods. No game binary or proprietary asset is included in this repository.

## 1. Concrete service identity

The GOT/global service slot `0x87C900` resolves to pointer storage at `0x8C88D8`. The Human-driver update reads this slot and calls methods on the returned object.

The RTTI string table contains `18VuInputManagerImpl` at `0x1577E3` and its base-class name `14VuInputManager` at `0x1577F8`. The RTTI record for `VuInputManagerImpl` begins at `0x843718`; the vtable address point is `0x843698`. The vtable contains the query and update methods described below.

The destructor-side method `0x518168` clears the global pointer storage at `0x8C88D8), independently tying this object lifecycle to the service slot `0x87C900`. The method at `0x517FC0` installs the same vtable address point `0x843698` on the object while releasing its owned map/vector storage.

This resolves the concrete class behind the named-action provider used by `VuHumanDriver`: it is `VuInputManagerImpl`, not the separate controller-slot lookup service at `0x87C8E0`.

## 2. Relevant vtable entries

The primary vtable address point is `0x843698`. Its relevant entries include:

| Vtable offset | Native target | Observed operation |
|---|---:|---|
| `+0x38` | `0x515F70` | Read a float-like value by controller index and action name |
| `+0x40` | `0x51607C` | Read a float-like value from a second keyed field |
| `+0x48` | `0x516104` | Resolve a keyed per-controller record/pointer |
| `+0x50` | `0x51621C` | Read a boolean-like action state |
| `+0x58` | `0x5162AC` | Read another boolean-like action state |
| `+0x60` | `0x51633C` | Resolve/configure a controller action mapping |
| `+0x68` | `0x516A60` | Set a keyed per-controller byte flag |
| `+0x70` | `0x516AEC` | Add a float value to a keyed per-controller field |
| `+0x78` | `0x516B78` | Evaluate a configured input-expression record to a float |
| `+0x80` | `0x5173DC` | Evaluate a configured input-expression record to a boolean-like result |

The exact source-level method names are unavailable; the operation descriptions above are based on data flow and the observed call sites.

## 3. HumanDriver calls this implementation

The Human update routine `0x2DD5D0` calls `0x2DD894` at `0x2DD690`. Within `0x2DD894), the action provider object is loaded through global slot `0x87C900`.

The call sites pass the per-driver value at `driver + 0x438` as the controller index and pass action-key strings. The confirmed strings are:

- `Brake` at `0x1355B2`;
- `Steering` at `0x12DB96`;
- `DirectSteering` at `0x113F77`;
- `PowerUp` at `0x10A4A0`;
- `Throttle` at `0x0FE9B5);
- `PowerSlide` at `0x12F7F9`;
- `UseAbility` at `0x113F86`.

The Human update invokes the provider's float-read method and applies those values in its normal control pipeline. It combines/clamps steering-related values and separately checks boolean-like action states. The manager's query functions use FNV-1a string hashing to locate the configured action record.

## 4. Per-controller storage shape

The read/write functions expose a consistent indexed storage design:

- Keyed mapping records are stored in manager-owned arrays whose begin/end pointers are held at `this + 0x10` and `this + 0x28). Records are 0x20 bytes apart; the inspected functions compare a 32-bit hash stored at a fixed field inside each record.
- Per-controller data pointers are selected from the array at `this + 0x40`, using a 0x30-byte stride per controller index.
- Different key maps refer to different offsets within the selected controller record. The float getter and writer paths use offsets derived from bases such as `0x100`, `0x104`, and `0x10C), with a 0x110-byte stride per mapped action. Button/state paths use byte offsets derived from `0x81), `0x82), and `0x83), with a 0x84-byte stride per mapped action.

These are observed native offsets, not a fully recovered C++ structure definition. Bounds, allocation policy, and reset cadence for every field have not been established.

## 5. Confirmed write-side operations

Two methods are especially relevant to a potential remote-input bridge:

### Set a named button/state flag — 0x516A60 (vtable +0x68)

Arguments observed in the method body are consistent with:

- `x0`: `VuInputManagerImpl`;
- `w1`: controller index;
- `x2`: null-terminated action name.

The routine hashes the name, searches the manager's byte-action map at `this + 0x28`, selects the controller record using `this + 0x40 + index * 0x30`, then writes byte value `1` at the mapped action offset. This confirms a write-side operation for a named per-controller flag. The matching clear/release operation and its exact edge semantics remain to be located.

### Accumulate a named float value — 0x516AEC (vtable +0x70)

Arguments observed in the method body are consistent with:

- `x0`: `VuInputManagerImpl`;
- `w1`: controller index;
- `x2`: null-terminated action name;
- `s0`: float value to add.

The routine hashes the action name, searches the float-action map at `this + 0x10`, selects the controller record using `this + 0x40 + index * 0x30`, reads the mapped float, adds the incoming `s0), and writes the sum back. This is a real write path for named, per-controller numeric state, although it is additive rather than a simple overwrite.

The expression evaluators at `0x516B78` and `0x5173DC` consume structured mapping data and input-device state to calculate float or boolean-like results. They appear to be part of input-binding evaluation; they are not documented here as network setters.

## 6. Multiplayer implication

This is now the strongest engine-level integration lead for the remote player's controls.

Rather than drive an AI car and fight its own update loop, a second `Human`-role car could potentially consume values from a separate controller index. A native bridge could either:

1. populate the `VuInputManagerImpl` per-controller action state using its write-side API, if the remote slot can be provisioned and the state-reset semantics are handled; or
2. intercept the manager's named-action read methods and return network-buffer values only for the remote driver's index, while preserving all normal reads for the local player.

The second approach may be safer because it can leave the game's normal input pipeline for the local player untouched and only override queries for a dedicated remote slot. Neither option has been implemented or runtime-tested.

## 7. Remaining work

1. Trace how `VuInputManagerImpl` allocates and initializes per-controller data records at `this + 0x40`.
2. Find the matching release/clear path for the button flag written by `0x516A60`.
3. Determine whether the additive float state is cleared each frame, accumulated from multiple sources, or otherwise normalized before HumanDriver reads it.
4. Trace the separate controller-slot lookup service at `0x87C8E0` and how a second valid Human controller index is registered.
5. Establish the game-thread phase for feeding remote inputs, then prototype a no-network local test that overrides one action for a non-primary controller slot.
6. Only after a second car can be created with a valid Human controller and slot, connect the existing WebSocket relay and package a test APK.

## Limitations

Static analysis only. The write-side methods have not been called at runtime, the per-controller record allocation path is not yet fully recovered, and no input has been injected into the game. A second Human car, remote slot, native bridge, and modified APK do not yet exist.


The updater `0x515C40` processes controllers 0–7 and consumes transient input contributions. For float actions it reads `actionRecord + 0x10C`, clears that accumulator, adds the value to the expression result, clamps to `[-1, 1]), and writes the new action value at `+0x100`. The button writer `0x516A60` sets a pending latch at `+0x83); the update pass clears that latch and derives current/pressed/released states. See [input-manager-frame-queue-and-sdl-slots-2026.12.19.md](input-manager-frame-queue-and-sdl-slots-2026.12.19.md) for the full disassembly path and the SDL confirmation that the eight indices are physical gamepad slots, not free network slots.
