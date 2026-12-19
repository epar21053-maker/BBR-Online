# VuCarEntity race creation and runtime registration — 2026-12-19

## Scope

Static ARM64 analysis of the newly supplied BBR1 XAPK's `libmain.so`. The report traces the normal race setup path from native class registration through car construction, property application, `OnCreate`, runtime-manager registration, and insertion into the `VuRaceGame` car array. No proprietary binaries or extracted game assets are stored in this repository.

## 1. The global factory is VuEntityFactory

The global slot at `0x87B3C8` relocates to the singleton pointer storage at `0x8C82D0`. The singleton is allocated by `0x4818A8`, which installs the vtable address point `0x838E28` and stores the object in that pointer slot.

The RTTI record associated with this vtable contains the class name `15VuEntityFactory` (string at `0x153C2A`). Its vtable contains `0x481900` at slot `+0x30`; that method loads `EntityFactoryDB` and builds the data-driven alias records.

This identifies the object used by the race setup as the engine's `VuEntityFactory`, not a generic map of already-created `AiCarXX` objects.

## 2. VuCarEntity's native constructor callback is invoked by class name

The native registration initializer at `0x2A6060` calls `0x48219C` with the factory singleton, a class-name string, and a constructor callback. `0x48219C` hashes the name and stores the callback in the corresponding 0x50-byte table record at offset `+0x48`.

For `VuCarEntity`, the registration at `0x2A9A38–0x2A9A70` stores callback `0x2C67A8`. That callback allocates `0xC68` bytes and invokes the car constructor at `0x2C67E8`.

The helper `0x3AA1B8` copies the registered class-name key `VuCarEntity` and calls `0x4823EC`. The lookup hashes that key, finds the callback at record offset `+0x48`, and tail-calls it. Therefore, the race setup can request a newly constructed `VuCarEntity` from the singleton factory by class name.

The APF `EntityFactoryDB` alias records (for example `VuCarEntity` → `Car`) are a separate data-driven type/alias layer. They should not be confused with the native constructor callback registration.

## 3. The normal race setup creates and names each car

`0x3B2D18` is called during race-mode setup from `0x3E724C` and `0x3F3C4C`. It performs two passes over the race configuration:

1. Generate names `AiCar%02d`;
2. Generate names `SpawnedCar%02d`.

For every entry, it calls `0x3AA1B8` on the `VuEntityFactory` singleton to create a fresh car object. It then assigns the generated name to the entity's string member at `car + 0x38`, sets the per-entry byte at `car + 0xB60`, and obtains the associated per-car property/configuration data.

The function invokes the new object's virtual slot `+0x58`. The `VuCarEntity` vtable resolves that slot to `0x47EBEC`, the car property/configuration attachment path. For a newly configured object, this path attaches the descriptor and calls the car's virtual `OnCreate` slot `+0x18`, which resolves to `0x2C885C`.

This corrects the earlier interpretation: the `AiCarXX` and `SpawnedCarXX` names are assigned to objects just created by the factory; this function is not simply looking up pre-existing objects by those names.

## 4. OnCreate selects a driver/controller and initializes the car

At `0x2C885C`, the car's configured role string is inspected:

- `AI` selects the AI controller allocator `0x2D7878` (allocation size `0x538`);
- `Human` selects the human controller allocator `0x2DCCE8` (allocation size `0x488`).

The resulting controller pointer is stored at `car + 0x2D8`. The method then initializes the controller and calls `0x2C89B0`, followed by the transform/physics-state setup routine `0x2C79D4`.

This is a critical dependency for a remote-player car: allocating only the `VuCarEntity` object is not enough. It must receive the correct role/configuration data and complete the same `OnCreate` path.

## 5. OnCreate registers the car with runtime managers

The initialization routine `0x2C89B0` sets up the car's component/subsystem objects. Its one-time registration branch is guarded by the byte at `car + 0x8F0`.

When that flag is clear, the routine obtains the manager instance through the global service slot at `0x87C040` and makes two virtual calls:

- manager vtable slot `+0x80`, passing the object pointer stored at `car + 0x2D0`;
- manager vtable slot `+0x60`, passing the address `car + 0xA0`.

It then marks `car + 0x8F0` as registered. The manager's exact source-level class and the precise semantic names of those two methods have not yet been recovered, so this report does not label them as renderer or physics calls with certainty.

The same initializer calls `0x3CEB34` with the global runtime service stored through `0x87C0C8` and the car pointer. That routine adds the car to internal manager arrays and evaluates the attached controller's virtual predicates at offsets `+0x68`, `+0x78`, and `+0x80` to decide which lists receive the car. This is direct evidence of runtime registration beyond the race game's own array.

After these initialization and registration operations, `0x3B2D18` computes the entity-name hash via `0x47F080` and appends the car pointer to the `VuRaceGame` array at `this + 0xA0`, updating its count/capacity fields at `+0xA8` and `+0xAC`.

## 6. What this establishes — and what remains open

The normal race path is now supported end-to-end through these static call sites:

`VuEntityFactory` → native `VuCarEntity` allocator → name and config assignment → property attachment → `OnCreate` → controller creation → component/runtime-manager registration → `VuRaceGame` car-array insertion.

This is the strongest current route for creating a second car using the game's own lifecycle. It is not yet a playable spawn implementation. Remaining questions include:

1. Which exact manager methods at the `0x87C040` service are responsible for registering the car's `+0x2D0` component and `+0xA0` transform member.
2. How the starting-grid transform is assigned, and whether it is part of the config descriptor or a later race-start stage.
3. Which role/configuration allows a second locally controlled or network-controlled car without stealing the current player's input.
4. The correct game-thread phase for applying remote transforms and keeping the controller, physics, effects, and visuals coherent.
5. The safest point to attach network state and remove/disconnect a remote car.

## Limitations

This is static disassembly analysis only. The factory callback and lifecycle have not been invoked through a runtime hook. No extra car has been spawned in a running game, no network state has been wired into the engine, and no modified APK has been produced.
