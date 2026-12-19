# Native entity factory registration — 2026-12-19

## Scope and input

Static ARM64 disassembly of the supplied BBR1 `libmain.so`, cross-checked against the parsed `VuDBAsset__EntityFactoryDB` resource. No game binaries or proprietary assets are included in this repository.

## Findings

### 1. Native constructors are registered by exact class name

The native initialization routine beginning at `0x2A6060` repeatedly calls `0x48219C` with:

- the global native entity-factory map as `x0`;
- an entity class name as `x1`;
- a constructor/allocator callback address as `x2`.

The registration function hashes the class-name string using FNV-1a, finds or creates a map entry, then stores the callback pointer at entry offset `+0x48`.

For `VuCarEntity`, the relevant registration sequence is at `0x2A9A38–0x2A9A70`:

- loads the literal `VuCarEntity`;
- loads a function pointer whose relocation resolves to `0x2C67A8`;
- passes both to `0x48219C`.

The callback at `0x2C67A8` allocates `0xC68` bytes and calls the `VuCarEntity` constructor. Thus, the native factory has an explicit, registered constructor path for a car entity.

### 2. A separate data asset provides aliases

The parsed APF resource `VuDBAsset__EntityFactoryDB` contains records pairing fully qualified entity class names with short aliases. Examples include:

- `VuCarEntity` → `Car`;
- `VuShowroomCarEntity` → `ShowroomCar`;
- `VuGarageCarEntity` → `GarageCar`.

The native routine at `0x481900` references the literal `EntityFactoryDB`, loads the corresponding resource through the asset/resource manager, iterates its records, and builds runtime lookup records. This is the data-driven alias/type layer, distinct from the native callback registry populated by `0x2A6060`.

### 3. Creation and scene insertion are not yet proven

These findings establish the availability of a native constructor callback and a database that maps short names to fully qualified entity types. They do **not** yet identify the complete caller that:

1. resolves a serialized entity description to a class name;
2. looks up and invokes the constructor callback;
3. supplies the entity's properties and calls its creation/initialization hook;
4. registers the resulting entity with the active scene, renderer, and physics world;
5. exposes the entity under a key such as `AiCar01` or `SpawnedCar01`.

The previously documented `VuRaceGame` array lookup happens after car entities already exist. The transform setter candidate at `0x2CA8DC` is useful only after a fully initialized second car is available.

## Practical implication

The game does not lack a constructor for `VuCarEntity`; that path is present and registered. The unresolved problem is the engine-owned object creation/loading pipeline and its scene/physics lifecycle. Calling the constructor callback alone would create an incomplete object and is not a safe spawning method.

## Next targets

1. Trace the generic serialized-entity loader from entity type/property records to the registered callback lookup.
2. Follow its post-construction path through the entity creation hook and world/scene registration.
3. Reconstruct how a normal race creates and registers the pre-existing AI cars before `VuRaceGame` resolves `AiCarXX`.
4. Only then prototype a second car using the same lifecycle, before attempting network-driven movement.

## Limitations

Static analysis only. No constructor callback has been called in a running game. No second car has been spawned, no live hook has been tested, and no modified APK has been produced.
