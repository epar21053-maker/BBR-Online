# Driver/controller runtime paths — 2026-12-19

## Scope

Static ARM64 disassembly of the supplied BBR1 XAPK's `libmain.so`. This report compares the role-specific AI and Human controller paths after `VuCarEntity::OnCreate`, and records the input-query interfaces observed in the Human update path. No proprietary binaries or assets are included in this repository.

## 1. Role selection in VuCarEntity::OnCreate

At `0x2C885C`, the car reads its configured role from the tagged field at `car + 0xD0 / 0xD8`.

- Role value `2`, string `AI`: allocates `0x538` bytes and initializes a `VuAiDriver` through `0x2D7878`.
- Role value `5`, string `Human`: allocates `0x488` bytes and initializes a `VuHumanDriver` through `0x2DCCE8`.

For the Human branch, the value at `car + 0xE8` is passed as the third constructor argument when nonnegative; when its sign bit is set, zero is passed instead and the fourth argument is set to one. The Human constructor stores those two values at `driver + 0x438` and `driver + 0x43C`. The first value is subsequently passed to controller/input services, so it is a strong candidate for a player/controller slot or input-source identifier. Its precise source-level meaning is not named in the binary.

The resulting controller pointer is stored at `car + 0x2D8`. The car then calls the controller's virtual method at `+0x18`, continues with `0x2C89B0` component/runtime registration, and completes transform/physics-state setup through `0x2C79D4`.

## 2. AI controller has an active car-update path

The `VuAiDriver` RTTI name is `10VuAiDriver` (string at `0x13CDC1`). Its virtual table contains the method at `0x2DB4F0`.

That method:

1. Receives the driver object and a floating-point time-step-like argument in `s0`.
2. Gets the associated car through `driver + 0x1F8`.
3. Calls `0x2C9390` to produce a 0x40-byte transform-like result.
4. Applies that result to the car transform component at `car + 0x90` using `0x46CD34`.
5. Continues into additional vehicle/physics subsystem routines.

This is an active vehicle-control/update method, not just an inert AI marker. Its vtable placement and the time-step argument are consistent with an update callback, although this static inspection alone does not establish exact invocation cadence.

**Consequence:** a second car configured as AI may continue to generate and apply its own vehicle state. Injecting network transforms independently could cause two writers to compete. A network implementation would need to disable or replace the AI update path, or use a different controller strategy.

## 3. Human update and the two input-related global services

The `VuHumanDriver` RTTI name is `13VuHumanDriver` (string at `0x13CF14`). Its constructor is `0x2DCCE8`; it calls the shared base initialization path at `0x2D9608`, stores the two input-related constructor parameters at `+0x438` and `+0x43C`, initializes driver state, and registers callback/binding objects against global input/configuration services.

The primary Human update candidate is `0x2DD5D0`. It calls `0x2DD894` from its update path at `0x2DD690`, then continues with car/physics state processing. The method `0x2DD894` is therefore part of the active Human-driver update flow, not an isolated configuration utility.

Static analysis identifies several distinct service interactions. Their exact source-level class identities are not all established, and they should not be conflated:

### Controller-slot lookup — global slot 0x87C8E0

At `0x2DD900–0x2DD920`, `0x2DD894` loads the object through global slot `0x87C8E0`, then calls its virtual method at offset `+0x40`, passing the integer stored at `driver + 0x438`.

The returned pointer is inspected at offset `+0x0C` as a state/type value. The caller branches on that value before selecting the following input path. This establishes that the Human driver first resolves or checks a controller-slot object using its configured index. It does not by itself prove what the returned object represents or how a second slot is provisioned.

### Named action queries — global slot 0x87C900

The same Human update method loads a separate object through global slot `0x87C900`. It calls virtual methods on this object with:

- `x1 = [driver + 0x438]` — the same controller/input index;
- `x2 = pointer to a null-terminated action name` for the named-query calls.

The string keys confirmed from the exact addresses embedded in the code include:

- `Brake` — `0x1355B2`;
- `Steering` — `0x12DB96`;
- `DirectSteering` — `0x113F77`;
- `PowerUp` — `0x10A4A0`;
- `Throttle` — `0x0FE9B5`;
- `PowerSlide` — `0x12F7F9`;
- `UseAbility` — `0x113F86`.

The call sites use different virtual offsets depending on the action and branch. The code treats several results as floating-point values, clamps or combines them, and checks other results as boolean-like state. For example, the `Steering` and `DirectSteering` values are combined and clamped before being used later in the Human update. `PowerSlide` and `UseAbility` are queried through separate action/state call paths.

The concrete class behind global slot `0x87C900` has now been identified as `VuInputManagerImpl` from RTTI, vtable, and destructor/global-pointer evidence. Its named-action read/write methods are documented in [input-manager-implementation-2026.12.19.md](input-manager-implementation-2026.12.19.md). The controller-slot service at `0x87C8E0` is separate and remains unidentified.

### Additional Human-driver state gate — global slot 0x87C108

The update path also reads the service at `0x87C108` and checks state fields around offsets `+0x38) and `+0x40`. This affects which input-processing branch is taken. In the inspected calls, it is not the object receiving the explicit action-name queries described above. This corrects the earlier preliminary report, which conflated this state-gate service with the indexed controller lookup.

## 4. Corroborating VuInputManager RTTI

The native RTTI/string table contains:

- `14VuInputManager`;
- `18VuInputManagerImpl`;
- `17VuScriptInputPlug`;
- `25VuInputButtonEnumProperty`;
- `23VuInputAxisEnumProperty`.

The class metadata confirms that a native input-manager implementation exists in this build. A vtable-associated method at `0x51607C` hashes a string key, searches an internal table, indexes a per-controller record using `x1`, and returns a float from that record. Its calling convention is consistent with a named, per-controller analog-value accessor.

However, this report does not yet prove that `0x51607C` is the implementation of the `0x87C900) action-query calls: the latter call sites use virtual offsets `+0x38` and `+0x50`, and the global object's concrete vtable has not been tied to the RTTI record. The RTTI and accessor are strong corroborating evidence for an indexed input API, but not proof that every observed service pointer resolves to that exact class.

## 5. What this means for an online second player

The Human path is currently the most promising control-integration direction:

- The car configuration carries an input-like index at `car + 0xE8`.
- The Human driver retains that index at `driver + 0x438`.
- The Human update resolves controller state using that index.
- It requests named actions such as steering, throttle, brake, boost/power-up, power slide, and ability through a separate provider.

This gives a concrete seam for a network adapter: make the remote player's named action values available to the same controller/action queries, or add a network-backed implementation behind the provider. That is a design direction, not an implemented patch. We have not found a write-side API that accepts externally supplied values, and we have not proven that a second Human index can be registered independently of the local device.

Creating a second Human driver also risks assigning a second local-device slot rather than a remote player. A custom network driver or adapter at the named-action provider boundary may be viable, but the service objects, registration rules, and safe thread/update phase must be understood first.

## 6. Remote-controller symbol check

The inspected RTTI/string table contains `VuAiDriver`, `VuHumanDriver`, `VuCarRemoteControlEffect`, and mobile/gamepad-related input types. No concrete native class clearly identified as a remote-network player driver was found in the inspected type-name set. This is not proof that no such path exists anywhere in the runtime; the relevant symbols may be absent, indirect, or implemented outside this module.

The `VuCarRemoteControlEffect` name alone is not evidence of a network-player controller. It is an effect class and has not been connected to the race car's driver/controller slot.

## 7. Next targets

1. Recover the concrete classes and vtables behind global service slots `0x87C8E0` and `0x87C900`.
2. Trace the write-side path that populates named controller/action values, including keyboard, touchscreen, and gamepad sources.
3. Determine how the index at `car + 0xE8` is allocated in normal race configuration and whether a second Human slot can be registered independently.
4. Map all HumanDriver named actions and their expected value ranges.
5. Establish the exact call cadence for AI and Human update callbacks and the safe point for network-fed input.
6. Only after an in-game two-car spawn proof, choose either a network-backed input-provider adapter or a dedicated remote controller and connect it to the WebSocket relay.

## Limitations

Static disassembly only. No driver object has been created or modified at runtime. No input has been injected into the game, no second car has been spawned, and no modified APK or playable online race exists yet. The driver-index semantic, the concrete classes behind the service globals, and the write-side input API remain unconfirmed.


The concrete action provider identity and its indexed read/write interface are documented in [input-manager-implementation-2026.12.19.md](input-manager-implementation-2026.12.19.md). This adds confirmed write-side methods, but neither a remote slot nor a live injection path has been tested.
