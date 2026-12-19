# Empty SDL slot and pre-update remote-input hook — 2026-12-19

## Scope

Static ARM64 analysis of the supplied BBR1 XAPK's `libmain.so`. This report combines the empty-slot behavior in `VuSdlGamePad`, the HumanDriver branch, and the `VuInputManagerImpl` update/accumulator path to identify a candidate remote-input injection point. No runtime hook has been installed or tested.

## 1. Empty SDL controller slots are initialized but not rejected by HumanDriver

The `VuSdlGamePad` constructor at `0x641C24` initializes eight inline slot records. Each slot contains an empty device-ID state (`-1`), a null handle, and an initialized subrecord. The helper used for each subrecord, `0x4FE784`, explicitly sets its state/type field at slot offset `+0x0C` to zero.

The accessor at `0x642F60` returns the slot record for the requested index. It returns a valid record address even when that slot has no opened SDL gamepad.

The Human-driver method `0x2DD894` requests that slot through service `0x87C8E0`, then inspects its type field at `slot + 0x0C`. In the normal state-gate branch (global state value zero), an empty slot has type zero; the bitmask test at `0x2DD92C–0x2DD944` takes the branch to `0x2DDAE0`, not an early-return or no-driver branch.

At `0x2DDAE0`, HumanDriver continues querying named actions from the `VuInputManagerImpl` provider at `0x87C900), including `Throttle` and `Brake`, before continuing its normal driver update. Therefore, under this observed state path, a missing physical SDL gamepad does not by itself prevent HumanDriver from consuming the indexed named-action values.

This corrects the overly broad conclusion that an unused index cannot be used for remote input. The slot is not a virtual network controller and does not have a physical device attached, but the normal HumanDriver query path remains active for the empty slot.

## 2. VuInputManagerImpl maintains action records for all eight indices

The manager update routine `0x515C40` loops over indices `0..7`. For each index it calls `VuSdlGamePad` at `0x642F60` to get that index's slot record, then evaluates the configured action mappings using that record and the corresponding per-controller data block.

The manager's setup routine allocates eight controller records. Thus, the separate `VuInputManagerImpl` data block for an unoccupied index exists even if the corresponding SDL slot has no physical device.

The named action reads in HumanDriver pass this same index to the manager. The manager's numeric writer `0x516AEC` and button latch writer `0x516A60` also accept the index and select the corresponding controller record.

Together, these paths make a dedicated unused index a plausible destination for injected actions, provided its configuration contains the relevant named-action mappings.

## 3. Best candidate hook point: immediately before VuInputManagerImpl::Update

The constructor/setup routine `0x5156D8` registers an update callback with a global service at `0x87C038`. The update body at `0x515C40` is the routine that consumes the pending action contributions.

The float write method `0x516AEC` adds a value to the per-controller transient accumulator. During the update pass at `0x515D60–0x515D84`, the manager reads that accumulator, clears it, adds it to the input-expression result, clamps the value to `[-1, 1]), and writes the frame's final action value.

The button write method `0x516A60` sets the pending button latch. The update pass consumes and clears that latch, then updates current/pressed/released button states.

A native hook placed at the entry of `0x515C40` would execute before the per-index action loop. The hook could, in the same game-thread call context:

1. read the latest remote action snapshot from a thread-safe buffer;
2. call `0x516AEC` on the same manager object for the selected remote index and each float action;
3. call `0x516A60` for each currently held remote button;
4. continue into the original `0x515C40` update, which consumes those contributions during the same processing pass.

This avoids guessing whether a separate JNI/network callback runs before or after the game's scheduler callback. It also avoids writing SDL slot structures that are rewritten by SDL polling.

This hook strategy is a static-analysis design, not an installed patch. The internal call ABI, hook/trampoline safety, exact callback execution thread, and lifetime of the manager object must be validated in a controlled runtime test.

## 4. Suggested two-device role/index arrangement

The candidate arrangement is symmetrical on both phones:

- local player's own `HumanDriver`: the normal local input index;
- remote player's `HumanDriver`: a second, currently unoccupied index;
- local device: continue using the stock SDL/touch input path;
- remote device: send the validated `input_state` action snapshot over the existing WebSocket room;
- native bridge: on the remote phone, apply the last received snapshot to the remote driver's index immediately before the input manager's update.

The remote index should be selected/verified at runtime rather than assumed. It must not be occupied by a physical gamepad, and the per-index action mappings must exist for all required names. If index 1 is empty it is a plausible first test candidate; no fixed index is guaranteed on every device.

The relay currently broadcasts each player's input snapshot to the other client. It does not authenticate game builds, spawn the second car, or write native input values yet.

## 5. Safety and failure handling required for a real bridge

- Store the latest network snapshot in a bounded lock-free or mutex-protected structure. Do not call native game methods from the WebSocket networking thread.
- At the `0x515C40` hook, apply a snapshot only if its monotonic receive age is below a short timeout (initial candidate 150–250 ms).
- On timeout or disconnect, inject neutral float values and no button latches; this releases sustained actions on the next manager pass.
- Re-latch `PowerSlide` and `UseAbility` every update while the remote snapshot says they are held. One call to `0x516A60` is a one-update contribution, not a persistent held state.
- Clamp/validate values again in native code even though the relay validates them.
- Use only a distinct, empty action index for the remote player, so local touch/SDL actions are not added into the same values.
- Preserve the original manager update and game-owned object lifetime. Avoid directly modifying SDL-owned handles or controller slot memory.

## 6. Remaining blockers

1. Confirm the full normal state-gate values on actual Android gameplay and verify the empty slot takes the expected branch.
2. Confirm that the action mapping tables contain all seven named actions for the chosen empty index.
3. Build a native bridge and a safe AArch64 hook/trampoline for `0x515C40`, including relocation/ASLR handling using the module's actual load base.
4. Spawn a second fully initialized `VuCarEntity` with `Human` role and the selected index, and place it in the race's car list/start grid.
5. Verify the input manager update is on the expected game thread and measure input latency.
6. Only after a local two-car test works, connect it to the remote peer stream and package a test APK.

## Limitations

This report is based on static ARM64 disassembly. It does not prove that the branch has the same state on every Android device or game mode. The hook is not implemented, no remote input has been applied in a running game, no second car has been spawned, and no modified APK or playable online race exists.
