# Input-manager frame queue and SDL gamepad slots — 2026-12-19

## Scope

Static ARM64 disassembly of the supplied BBR1 XAPK's `libmain.so`. This report narrows the indexed-input question: it distinguishes the eight SDL gamepad slots from virtual remote players and records the one-frame input queues inside `VuInputManagerImpl`. No proprietary binary or extracted assets are stored in the repository.

## 1. The eight indexed records are physical SDL gamepad slots

The global service slot `0x87C8E0` used by `VuHumanDriver` and `VuInputManagerImpl` resolves to the `VuSdlGamePad` object (RTTI name `12VuSdlGamePad`, string at `0x15C566`). Its pointer storage is at `0x9897A8`; the service's virtual method at offset `+0x40` resolves to `0x642F60`.

The constructor at `0x641C24` initializes eight inline slot records at offsets `0x28`, `0x78`, `0xC8`, `0x118`, `0x168`, `0x1B8`, `0x208`, and `0x258). Each has a device-ID sentinel initialized to `-1` and a null handle before enumeration. The accessor `0x642F60` returns the slot record for index `i` at a fixed 0x50-byte stride.

Device enumeration in `0x642B24` calls `SDL_GetJoysticks` and iterates the returned device IDs. The per-device path `0x642BAC` checks the name with `SDL_GetJoystickNameForID`, rejects devices for which `SDL_IsGamepad` is false, checks for duplicate IDs across the eight slots, opens accepted devices with `SDL_OpenGamepad`, obtains axis/hat information, and stores the opened handle in the manager's device list.

The polling routine `0x6422CC` calls `SDL_GamepadConnected` and reads SDL button states (indices 0 through 25), axes, and related joystick data from each opened handle. It updates the per-slot state and handles disconnected devices.

**Conclusion:** the eight `VuSdlGamePad` slots are physical SDL gamepad positions, not ready-made virtual/network controllers. An unused slot remains initialized with type 0 and no handle; however, the HumanDriver's inspected normal branch does not reject that empty slot and continues to query its indexed `VuInputManagerImpl` actions. See [empty SDL slot and remote-input hook](empty-sdl-slot-remote-input-hook-2026.12.19.md) for the combined code path.

## 2. VuInputManagerImpl also allocates eight controller records

The `VuInputManagerImpl` setup routine `0x5156D8` creates the indexed action-data storage. Its initializer allocates an eight-entry array of per-controller records. The update routine `0x515C40` loops `i = 0..7`, calls `VuSdlGamePad` through global slot `0x87C8E0` / vtable offset `+0x40` for the same index, then evaluates the configured action mappings for that controller.

This is why the input manager has eight indexed records: the records mirror the eight physical SDL gamepad positions that the native controller manager exposes. This does not constitute a native network-device provider.

## 3. Numeric action injection is a one-update accumulator

The native write method `0x516AEC` hashes a named float action, finds its mapping record, selects the indexed per-controller record, and adds the supplied float to the transient accumulator at the mapped action's offset `+0x10C).

During the controller/action update in `0x515C40), the manager:

1. evaluates the configured input expression for the current controller/action;
2. reads the transient addition from `actionRecord + 0x10C` at `0x515D60`;
3. immediately clears that accumulator at `0x515D64`;
4. adds the saved value to the computed result;
5. clamps the combined value to `[-1, 1]`;
6. stores the current action value at `actionRecord + 0x100`.

This confirms that `0x516AEC` is not a persistent setter. It queues an additive contribution for the next processing pass. A bridge would need to submit the contribution before `VuInputManagerImpl` processes the relevant action for the frame. The order of its scheduled update callback relative to the game's native frame and network callback still needs runtime verification.

Because it is additive, a remote-control implementation must also account for the configured physical input expression. A dedicated index with a zero-valued physical source is preferable; simply adding remote steering to a live local gamepad value could combine the two players' inputs.

## 4. Button injection is also a one-update latch

The native write method `0x516A60` finds the named button mapping and sets the pending byte at `buttonRecord + 0x83` to `1`. It does not write a persistent held state directly.

In `0x515C40`, the button-expression evaluation path reads this pending byte, then clears it at `0x515E4C`. The update combines the newly evaluated/pending state with the prior state at `+0x80), derives pressed/released transitions at `+0x81` and `+0x82`, and stores the current state at `+0x80).

This means a bridge must re-latch a button on every relevant update while it remains held. A single call to `0x516A60` is a one-frame press contribution, not a held button for the duration of a network interval. The exact action configuration/edge behavior should be confirmed in a running game before using it for gameplay.

## 5. Practical network-integration direction

The current evidence suggests the following candidate path:

- Keep the local player's SDL source and input slot unchanged.
- Create the second car through the native `VuEntityFactory`/race lifecycle already documented.
- Give its Human driver a distinct controller index only after understanding the slot gate at `0x87C8E0`.
- Feed network action values into a separate action-provider layer or a dedicated remote input provider. The transient float accumulator and button latch are potential write seams, but the stock index remains tied to SDL controller lookup.
- Schedule writes immediately before the action-update pass and keep them on the correct game thread.
- Clear/release remote button state on packet timeout, player disconnect, or race teardown.

A custom remote provider or a read-method hook filtered by the remote driver's index may be safer than mutating the SDL slot structs. No such adapter has been implemented.

## 6. Remaining targets

1. Recover the exact class and slot-state semantics returned by `VuSdlGamePad::GetController(i)`.
2. Determine how `VuHumanDriver` behaves when a configured index has no physical SDL device and whether an alternate provider can satisfy the slot check.
3. Identify the event scheduler registered by `0x5156D8` and the callback order relative to SDL polling and HumanDriver updates.
4. Verify whether the float accumulator and button-latch writes can be invoked safely from a game-thread callback.
5. Prototype one remote-only action in a local test build, then create the second car and only then connect the network relay.

## Limitations

Static disassembly only. No SDL slot was modified, no native input write method was invoked at runtime, no remote controller has been created, and no second car has been spawned. The exact frame callback ordering and the safe remote-input hook remain unknown.


## Empty slot is still usable by the named-action query path

The `VuHumanDriver` method `0x2DD894` reads the empty SDL slot's type value (zero). Under its normal state-gate branch, this value takes the path at `0x2DDAE0), which still queries `Throttle`, `Brake`, and the other named actions from `VuInputManagerImpl`. Thus an unused index is not a real SDL/network device, but it can plausibly host a HumanDriver whose action values are injected through the manager's transient accumulators. Full call-path evidence and caveats are in [empty-sdl-slot-remote-input-hook-2026.12.19.md](empty-sdl-slot-remote-input-hook-2026.12.19.md).
