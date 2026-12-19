# VuRaceGame car-list lifecycle — 2026-12-19

## Scope

Static analysis of the supplied ARM64 `libmain.so` from the BBR1 XAPK. This note records the relationship between the race-game object and the car entities referenced by it. No proprietary game assets or binaries are included.

## Confirmed structures and functions

### Race-game car array

The race-game object maintains a pointer array at:

- `this + 0xA0`: pointer to the array of car-object pointers;
- `this + 0xA8`: number of populated entries;
- `this + 0xAC`: allocated capacity.

The array is grown dynamically in `0x3B2D18`. That routine appends object pointers and updates the count/capacity fields.

### Populating the array

`0x3B2D18` receives the race-game object in `x0` and a config-like object in `x1`. It performs two passes:

1. Formats keys `AiCar%02d`;
2. Formats keys `SpawnedCar%02d`.

For each key, it queries a global string/object map at the global slot based around `0x8C8000 + 0x2D0`, then stores the resulting object pointer in the race-game array. The retrieved object is retained through the engine's reference-counted ownership path before it is appended.

The function has at least two observed call sites:

- `0x3E724C`, following construction of a race-mode object in a mode/configuration setup path;
- `0x3F3C4C`, following construction of a `0x1A0`-byte object in another setup path.

These call sites establish that the array is populated during race-mode setup, after the relevant mode object is constructed. They do not show the car entities being created at those call sites.

### Evidence that entries are live car objects

Several independent routines use the same array and offsets:

- `0x3B3374` loops over entries, accesses each entry's driver/control object at `car + 0x2D8`, and reads transform-component state through `car + 0x90`.
- `0x3B3A70` iterates the array and reads the car transform component at `car + 0x90`; other instructions in the same routine access car-specific state such as `+0x890`, `+0x8A0`, and `+0xBA8`.
- `0x3B2A94` is a teardown path that walks the array, decrements each entry's reference count at `car + 0x8`, and releases entries whose count reaches zero.

Together, these accesses strongly support that the array contains retained live vehicle entities, not just string keys or JSON/configuration records.

### Car entity creation remains a separate step

The class-specific `VuCarEntity` allocation/constructor wrapper previously identified at `0x2C67A8` allocates and constructs an object of size `0xC68`. Its `OnCreate` path at `0x2C885C` creates an AI driver/control object for the `AI` role or a human driver/control object for the `Human` role, storing the result at `car + 0x2D8`.

The factory registration maps the `VuCarEntity` type to this allocator. The current evidence still does not identify the complete caller chain that creates a car entity, assigns its scene transform/vehicle assets, registers it with the world renderer/physics, and makes it discoverable under an `AiCarXX` or `SpawnedCarXX` key.

## Implication for multiplayer work

The native race-game class already supports iterating over multiple car entities. A remote-player vehicle would need to become a fully initialized scene/world entity and then be included in this race-game car array (or be inserted through the equivalent engine-owned setup path). Appending an arbitrary pointer to `this + 0xA0` is not safe: the game relies on driver/controller, transform, physics, refcount, and other per-car state.

The previously identified `VuCarEntity` transform setter candidate at `0x2CA8DC` remains relevant only after a valid second car object exists. This note does not prove that the setter is appropriate for per-frame network updates.

## Next reverse-engineering targets

1. Trace the object-map population path that creates and registers the objects later found as `AiCarXX` and `SpawnedCarXX`.
2. Find the scene/world insertion path used by the normal car-entity loader, including render and physics registration.
3. Identify how race setup chooses AI versus human role and assigns a starting-grid transform to each entity.
4. Only after the above, design a minimal second-car experiment and determine the correct game-thread/update phase for network-driven transform updates.

## Limitations

This is static disassembly analysis only. No runtime hook, dynamic instrumentation, patched native library, Android bridge, or playable APK has been produced from these findings. The function names above are address labels, not recovered source-level symbols; semantic descriptions are based on observed data flow and cross-references.
