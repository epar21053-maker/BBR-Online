# Native entity factory registration — 2026-12-19

## Scope and input

Static ARM64 disassembly of the supplied BBR1 `libmain.so`, cross-checked against the parsed `VuDBAsset__EntityFactoryDB` resource. No game binaries or proprietary assets are included in this repository.

## Findings

### 1. The factory singleton and native constructor registry

The global slot at `0x87B3C8` relocates to pointer storage at `0x8C82D0`. The singleton is allocated by `0x4818A8`, which installs vtable address point `0x838E28`. The RTTI record associated with that vtable contains the class name `15VuEntityFactory` (name string at `0x153C2A`). The factory's vtable slot `+0x30` resolves to `0x481900`, which loads and processes `EntityFactoryDB`.

The native initialization routine `0x2A6060` registers entity constructors into this same singleton. It calls `0x48219C` with:

- the `VuEntityFactory` object as `x0`;
- an entity class-name string as `x1`;
- a constructor/allocator callback address as `x2`.

The registration function hashes the class name and stores the callback pointer at the selected 0x50-byte record's offset `+0x48`.

For `VuCarEntity`, the registration sequence at `0x2A9A38–0x2A9A70` stores callback `0x2C67A8`. The callback allocates `0xC68` bytes and invokes the `VuCarEntity` constructor at `0x2C67E8`.

### 2. Lookup and invocation

The helper `0x3AA1B8` obtains the `VuCarEntity` class-name key and calls `0x4823EC` on the `VuEntityFactory` object. `0x4823EC` computes the FNV-1a hash, finds the corresponding table record, loads its callback pointer from offset `+0x48`, and tail-calls it. The returned pointer is a newly allocated `VuCarEntity` when the registered callback is the car allocator.

This is the factory path used from the normal race setup routine `0x3B2D18`. That routine creates fresh car entities, assigns names `AiCarXX` and `SpawnedCarXX`, applies per-car configuration, and runs the normal car initialization path. See [racegame-car-creation-registration-2026.12.19.md](racegame-car-creation-registration-2026.12.19.md).

### 3. Separate data-driven aliases

The parsed APF resource `VuDBAsset__EntityFactoryDB` contains records pairing fully qualified entity class names with short aliases. Examples include:

- `VuCarEntity` → `Car`;
- `VuShowroomCarEntity` → `ShowroomCar`;
- `VuGarageCarEntity` → `GarageCar`.

The native routine `0x481900` references the literal `EntityFactoryDB`, loads the corresponding resource through the asset/resource manager, iterates its records, and builds runtime alias/type records. These aliases are distinct from the native class-name-to-allocator callback registrations described above.

## Practical implication

The native factory is present and the normal race setup uses it to create cars. The important path is not a direct allocation followed by manual insertion: a valid car must receive the race's property/configuration data, complete its role-specific `OnCreate` path, initialize its components, register with runtime managers, and only then enter the `VuRaceGame` car array.

The exact world/render/physics semantics of each manager call remain under investigation. The currently documented call sites prove that runtime manager interfaces and manager-owned car lists are updated, but do not yet identify all render-side consequences.

## Next targets

1. Identify the exact manager classes and semantics behind `0x87C040` and `0x87C0C8`.
2. Trace the starting-grid transform assignment and choose an appropriate role/controller for a remote player.
3. Determine the safe game-thread phase for network-driven transforms and the correct teardown path.
4. Prototype runtime creation of a second car using the engine-owned path before connecting network input.

## Limitations

Static analysis only. No constructor callback has been called through a runtime hook. No second car has been spawned in a running game, no live hook has been tested, and no modified APK has been produced.
