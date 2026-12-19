# VuCarEntity factory record and driver initialization — 2026-12-19

## Scope

Static analysis of the supplied BBR1 ARM64 `libmain.so` and extracted `VuDBAsset__EntityFactoryDB`. No game binaries or proprietary assets are included in this repository.

## EntityFactoryDB record

The extracted `EntityFactoryDB` contains the adjacent class/type strings:

- `VuCarEntity`
- `Car`

The binary record is encoded as length-prefixed strings and typed fields. This establishes that the engine's entity-factory database recognizes the native class `VuCarEntity` under the short type name `Car`.

The native image also contains a static relative relocation at `0x87B9B8` to `0x2C67A8`. The target routine allocates `0xC68` bytes and invokes the `VuCarEntity` constructor at `0x2C67E8`. This is consistent with a factory/allocation callback for the car class. The exact data structure containing this callback and its runtime lookup path have not yet been fully established, so this report does not claim that the relocation alone proves the complete factory dispatch path.

## Car creation and OnCreate behavior

### Allocation and constructor

- `0x2C67A8`: allocates `0xC68` bytes, calls `0x2C67E8`, and returns the constructed object.
- `0x2C67E8`: initializes the car object, including its vtable, transform-related members, and controller pointer field at `this + 0x2D8`.

### Driver/controller selection

The car's create handler at `0x2C885C` receives the car object in `x0` and a create/configuration object in `x1`.

It decodes the role from the tagged field at `car + 0xD0` / `car + 0xD8`, then inspects the role string:

- For `Human`, it allocates a `0x488`-byte controller/driver object and initializes it through `0x2DCCE8`.
- For `AI`, it allocates a `0x538`-byte controller/driver object and initializes it through `0x2D7878`.

The resulting pointer is stored at `car + 0x2D8`. The handler then calls a virtual method at offset `+0x18` on that controller object and continues with car setup.

This confirms that a valid car entity is not just the `0xC68` allocation: it also needs a correctly initialized Human or AI controller and further setup performed by the create path.

## What this establishes

1. The entity database includes a `VuCarEntity` / `Car` type mapping.
2. A native allocator/constructor wrapper exists for a full `VuCarEntity`.
3. The create path constructs different controller types for `Human` and `AI` roles and attaches the controller at `+0x2D8`.
4. The race-game car array discussed in [racegame-car-lifecycle-2026.12.19.md](racegame-car-lifecycle-2026.12.19.md) stores live car entities and later uses their controller and transform members.

## What remains unproven

The complete live-scene creation chain is still missing. In particular, we have not yet identified:

- the normal race loader call site that requests a `Car` from the entity factory;
- the configuration fields needed to initialize model, driver, physics, and starting transform;
- the world/scene insertion calls that register rendering, update, and physics;
- a safe way to create a second car after race startup and add it to the race-game car array.

Do not call `0x2C67A8` directly from a patch and assume the result is drivable or visible. The object requires the create path, dependencies, world registration, and engine-owned lifetime management.

## Next targets

1. Trace the loader's factory lookup from the `Car` type string through the factory callback table.
2. Trace the ordinary race asset/configuration path that instantiates each AI car.
3. Identify the world/scene registration point and the exact ordering of car create, transform assignment, physics setup, and race-array population.
4. Only then prototype an additional AI-like car entity before attempting network-controlled updates.

## Limitations

This is static disassembly and asset-format inspection. No runtime hook, native patch, Android bridge, or playable multiplayer APK has been produced.
