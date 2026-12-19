# VuRaceGame car-list lifecycle — 2026-12-19

## Scope

Static analysis of the supplied ARM64 `libmain.so` from the BBR1 XAPK. This note records how normal race setup creates, initializes, registers, positions, and retains the car entities referenced by `VuRaceGame`. No proprietary game assets or binaries are included.

## Confirmed structures and functions

### Race-game car array

The race-game object maintains a pointer array at:

- `this + 0xA0`: pointer to the array of car-object pointers;
- `this + 0xA8`: number of populated entries;
- `this + 0xAC`: allocated capacity.

The array is grown dynamically in `0x3B2D18`. That routine appends object pointers and updates the count/capacity fields.

### Normal race setup creates each entry

`0x3B2D18` receives the race-game object in `x0` and a config-like object in `x1`. It performs two passes:

1. Formats keys `AiCar%02d`;
2. Formats keys `SpawnedCar%02d`.

For each entry, it calls `0x3AA1B8` on the `VuEntityFactory` singleton to construct a fresh `VuCarEntity`. It then assigns the generated name to the entity's string member at `car + 0x38`, sets the byte at `car + 0xB60`, reads the corresponding per-car property/configuration data, and invokes the car's virtual slot `+0x58` (target `0x47EBEC`).

The class-name lookup used by `0x3AA1B8` resolves the native `VuCarEntity` constructor callback `0x2C67A8`; it is not an object lookup by the generated `AiCarXX` or `SpawnedCarXX` name. See [racegame-car-creation-registration-2026.12.19.md](racegame-car-creation-registration-2026.12.19.md) for the factory identity and complete call chain.

The car configuration path invokes `OnCreate` through the car's virtual slot `+0x18` (target `0x2C885C`). `OnCreate` selects an AI controller for the `AI` role or a human controller for the `Human` role, stores it at `car + 0x2D8`, and continues through component initialization and runtime registration.

### Runtime registration before RaceGame insertion

Within `OnCreate`, `0x2C89B0` performs additional car/component setup. Its one-time registration branch (guarded by `car + 0x8F0`) calls a manager obtained through global service slot `0x87C040`, passing:

- the pointer stored at `car + 0x2D0` to manager vtable slot `+0x80`;
- the address `car + 0xA0` to manager vtable slot `+0x60`.

The exact manager class and names/semantics of these methods remain unknown.

The same initialization path calls `0x3CEB34` with the car pointer and a separate global runtime service (slot `0x87C0C8`). That routine stores the car in internal manager lists according to predicates exposed by its controller. This demonstrates that car initialization registers it with runtime systems before `VuRaceGame` retains it in its own list.

After `OnCreate` and the transform/physics-state setup routine `0x2C79D4`, `0x3B2D18` computes the entity-name hash through `0x47F080` and appends the pointer to the array at `this + 0xA0`.

### Start-grid transform assignment in Quick Race

The same gameplay manager at pointer storage `0x8C63D8) also collects `VuGridPositionEntity` instances. The registration callback at `0x321A1C` either stores an active grid entity at manager offset `+0x78) (state `1`) or appends a regular grid-position entity to the ordered vector at `+0x60/+0x68) (state `0`).

The `VuQuickRaceGame` vtable contains method `0x3B50F4`. It iterates over the car array and ordered grid-position vector using the same index, builds a transform from each grid entity, and applies it to the corresponding car's transform component through `0x46CD34). Details and decoded BeachA grid-template positions are documented in [quickrace-start-grid-transform-path-2026.12.19.md](quickrace-start-grid-transform-path-2026.12.19.md).

This establishes how normal Quick Race assigns start transforms. It does not yet prove how to add a grid entity or car after race startup, or whether the same setup method may safely be rerun at runtime.

### Evidence that entries are live car objects

Several independent routines use the same array and offsets:

- `0x3B3374` loops through entries, accesses each entry's driver/control object at `car + 0x2D8`, and reads transform-component state through `car + 0x90`.
- `0x3B3A70` iterates the array and reads the car transform component at `car + 0x90`; other instructions in the same routine access car-specific state such as `+0x890`, `+0x8A0`, and `+0xBA8`.
- `0x3B2A94` is a teardown path that walks the array, decrements each entry's reference count at `car + 0x8`, and releases entries whose count reaches zero.

Together, these accesses support that the array contains retained live vehicle entities, not just string keys or JSON/configuration records.

## Implication for multiplayer work

The normal race setup provides a concrete engine-owned path for constructing a second `VuCarEntity): use the same factory, name/configuration assignment, `OnCreate`, controller and component initialization, runtime registration, start-grid transform assignment, and race-list insertion. Appending an arbitrary pointer to `this + 0xA0` is unsafe because the game relies on driver/controller, transform, component, registration, refcount, and other per-car state.

The previously identified `VuCarEntity` transform setter candidate at `0x2CA8DC` remains relevant only after a valid second car object exists. Its per-frame suitability and the correct game-thread phase remain unverified.

## Next reverse-engineering targets

1. Recover the exact class and semantics of the manager methods at `0x87C040` and the runtime list manager at `0x87C0C8`.
2. Determine how the ordered starting-grid entity list is built and how a second valid start position can be safely registered.
3. Find how the normal race chooses AI versus human role and assigns a starting-grid transform to each entity.
4. Determine whether a second human-role car can be created without replacing or sharing the local player's input.
5. Trace safe per-frame transform updates and object teardown/disconnect.
6. Implement a minimal runtime spawn experiment before wiring the WebSocket relay to the car.

## Limitations

This is static disassembly analysis only. No runtime hook, dynamic instrumentation, patched native library, Android bridge, or playable multiplayer APK has been produced from these findings. The function names above are address labels, not recovered source-level symbols; semantic descriptions are based on observed data flow and cross-references.
