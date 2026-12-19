# Driver/controller runtime paths — 2026-12-19

## Scope

Static ARM64 disassembly of the supplied BBR1 XAPK's `libmain.so`. This report compares the role-specific AI and Human controller paths after `VuCarEntity::OnCreate`. No proprietary binaries or assets are included in this repository.

## 1. Role selection in VuCarEntity::OnCreate

At `0x2C885C`, the car reads its configured role from the tagged field at `car + 0xD0 / 0xD8`.

- Role value `2`, string `AI`: allocates `0x538` bytes and initializes a `VuAiDriver` through `0x2D7878`.
- Role value `5`, string `Human`: allocates `0x488` bytes and initializes a `VuHumanDriver` through `0x2DCCE8`.

For the Human branch, the value at `car + 0xE8` is passed as the third constructor argument when nonnegative; when its sign bit is set, zero is passed instead and the fourth argument is set to one. The Human constructor stores those two values at `driver + 0x438` and `driver + 0x43C`. The first value is subsequently passed to a shared input service, so it is a strong candidate for a player/controller slot or input-source identifier. Its precise source-level meaning is not named in the binary.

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

## 3. Human controller is wired to shared input services

The `VuHumanDriver` RTTI name is `13VuHumanDriver` (string at `0x13CF14`). Its constructor is `0x2DCCE8`; it calls the shared base initialization path at `0x2D9608), stores its two input-related constructor parameters at `+0x438` and `+0x43C), initializes driver state, and registers multiple callback/binding objects against global input/configuration services.

The primary Human update candidate at `0x2DD5D0` receives the driver object and a floating-point time-step-like argument. It calls `0x2DAEA8`, then consults the shared service referenced through global slot `0x87C108). During this path it uses the value at `driver + 0x438` as an argument to a virtual method at service vtable offset `+0x40). Additional input/configuration lookups in the same update path use this same driver index.

The method then reads the car through `driver + 0x1F8`, accesses car/physics/transform state, and updates gameplay state. This demonstrates that HumanDriver participates in the vehicle update path and obtains input through a shared engine service, rather than merely storing a raw network-ready steering/throttle packet.

Several neighbouring driver callbacks, including `0x2DC648`, `0x2DC6E0`, and `0x2DC778`, resolve configured input entries and write driver-side values at offsets `+0x3EC` and `+0x3F0). They are candidates for the event/binding-to-axis path, but the complete binding schema and the exact callback-to-action mapping have not been reconstructed.

## 4. What this means for an online second player

The Human path is currently the more promising direction for control integration:

- The car configuration can supply a per-driver input parameter.
- HumanDriver reads input through a shared service using that parameter.
- The Human update path already integrates input with the car's normal control/physics state.

However, no evidence yet shows that this service accepts externally injected values or that a second controller index can be backed by a network stream. Creating a second Human driver also risks assigning a second local-device slot rather than a remote player.

A custom network driver or an adapter at the shared input-service boundary may be viable, but these are design hypotheses, not implemented mechanisms. The safer next step is to identify the service behind `0x87C108`, trace its per-controller state storage and update API, and determine whether an additional slot can be registered without changing the existing local player's input.

## 5. Remote-controller symbol check

The inspected RTTI/string table contains `VuAiDriver`, `VuHumanDriver`, `VuCarRemoteControlEffect`, and several mobile-controller/game-mode types. No concrete native class clearly identified as a remote-network player driver was found in the inspected type-name set. This is not proof that no such path exists anywhere in the runtime; the relevant symbols may be absent, indirect, or implemented outside this module.

The `VuCarRemoteControlEffect` name alone is not evidence of a network-player controller. It is an effect class and has not been connected to the race car's driver/controller slot.

## 6. Next targets

1. Recover the class and data layout behind the input service global slot `0x87C108`.
2. Trace how the controller index at `car + 0xE8` is selected in normal race configuration, including whether index 1 is supported.
3. Identify the input service's per-controller state storage and whether the same update path can consume externally supplied input.
4. Map the HumanDriver callback/binding methods to steering, throttle, brake, boost, and item actions.
5. Establish the exact call cadence for the AI and Human update callbacks.
6. Only after an in-game two-car spawn proof, choose either a network-backed Human input adapter or a dedicated remote controller and connect it to the WebSocket relay.

## Limitations

Static disassembly only. No driver object has been created or modified at runtime. No input has been injected into the game, no second car has been spawned, and no modified APK or playable online race exists yet. The driver-index semantic and shared input-service class remain unconfirmed.
