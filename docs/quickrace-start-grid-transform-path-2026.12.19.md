# QuickRaceGame starting-grid transform path — 2026-12-19

## Scope and input

Static ARM64 analysis of the newly uploaded BBR1 XAPK's `libmain.so`, the APF template `VuTemplateAsset__Gameplay__Gameplay_StartingGrid`, and the BeachA race project resource. No game binaries or extracted proprietary assets are stored in this repository.

## 1. The BeachA race project includes the StartingGrid template

The parsed project resource `VuProjectAsset__BeachA_Race` contains the reference `Gameplay/Gameplay_StartingGrid`.

The referenced template contains these child names:

- `GridPosition_BoostBlitz`
- `GridPosition_Race01`
- `GridPosition_Race02`
- `GridPosition_Race03`
- `GridPosition_Race04`
- `GridPosition_Race05`
- `GridPosition_Race06`

The first six entries in that list have `VuTransformComponent` position properties except for `GridPosition_Race06`, which is marked as a collapsed `VuGroupEntity` and has no visible transform position in this template.

The explicit position values decoded from the VUJB map are:

| Grid entity | X | Y | Z |
|---|---:|---:|---:|
| GridPosition_BoostBlitz | -3 | -8 | 0 |
| GridPosition_Race01 | 3 | -12 | 0 |
| GridPosition_Race02 | -3 | -16 | 0 |
| GridPosition_Race03 | 3 | -20 | 0 |
| GridPosition_Race04 | -3 | -24 | 0 |
| GridPosition_Race05 | 3 | -28 | 0 |

These are serialized integer vector components under `VuTransformComponent/Properties/Position`. Their physical units and coordinate-space convention have not been established; do not interpret them as meters or world-space values without further evidence.

## 2. VuGridPositionEntity registers positions with the gameplay manager

The native `VuGridPositionEntity` RTTI record is at the vtable/RTTI area around `0x8243B8`; the mangled RTTI name is `20VuGridPositionEntity` (string at `0x13FB1E`). Its constructor wrapper at `0x321ABC` allocates `0xB0` bytes and invokes constructor `0x321AFC`.

The registration callback at `0x321A1C` inspects the state value at `this + 0xA0`:

- State `1`: stores the entity pointer in the gameplay manager's active-grid field at `manager + 0x78`.
- State `0`: adds the entity pointer to the manager-owned vector whose storage/count are at `manager + 0x60` / `manager + 0x68`.
- Other states: this callback does not register it in either of those locations.

The matching removal callback at `0x321A54` clears the active-grid field for state `1`, or removes the entity from the vector for state `0`.

The manager is the same singleton at pointer storage `0x8C63D8` reached through the global service reference at `0x87C0C8`. Other inspected methods on that manager register car entities through `0x3CEB34). Its exact source-level class name is still unknown, so this report calls it the gameplay manager.

## 3. VuQuickRaceGame applies one grid transform to each car by index

The vtable group associated with RTTI name `VuQuickRaceGame` (mangled name `15VuQuickRaceGame`, string at `0x14395E)) contains the method at `0x3B50F4).

That method implements a per-index loop:

1. Reads the car count from `VuRaceGame + 0xA8` and the car-pointer array from `VuRaceGame + 0xA0`.
2. Reads the registered grid-position count and pointer array from the gameplay manager at `+0x60` and `+0x68`.
3. For index `i`, loads grid entity `gridArray[i]` and car entity `carArray[i]`.
4. Reads the grid entity's transform component through `gridEntity + 0x90`.
5. Loads the transform data from that component (matrix/basis and position-related float fields), and calls helper `0x407388` with the destination scratch/context at `car + 0x890`. The helper writes a 0x40-byte, 16-float transform structure.
6. Calls `0x46CD34` with the car's transform component pointer `[car + 0x90]`, the newly computed 0x40-byte transform, and mode flag `1`.

Thus, this is not merely a list of grid coordinates: the QuickRaceGame virtual method pairs the registered start-grid entities and the race's live car entities by index, computes a transform for each pair, and installs the result into the corresponding car transform component.

The transform-install helper `0x46CD34` copies the matrix-like data into the transform component, refreshes derived transform data through its helper calls, and invokes the component's follow-up virtual operation when the mode flag is set. This matches the role expected of the transform-update stage; the complete downstream physics/rendering effects have not been dynamically verified.

## 4. Why this matters for a second online car

This closes an important part of the ordinary Quick Race setup path:

- the level supplies ordered grid-position entities;
- the gameplay manager collects those entities;
- the QuickRaceGame method pairs them with cars by array index;
- the result is written through the engine's transform-component update path.

A second car created through the engine's normal entity factory and inserted into the race car array would need a corresponding valid grid position if it is to participate in this same start-placement loop. The ordering of the grid-position list is therefore important; inserting a second car without understanding the matching grid entity could place it incorrectly or leave it without a start transform.

This does not prove that the manager accepts an arbitrary runtime-added grid entity, nor that the QuickRaceGame method can safely be re-invoked after the race begins. It also does not establish that the transform setter at `0x2CA8DC` is suitable for network updates every frame.

## 5. Remaining targets

1. Determine the exact state/configuration values used by grid entities to distinguish active selection from the ordered grid-position list.
2. Recover the exact semantics and ownership rules of the gameplay manager's `+0x60/+0x68` list and `+0x78` active-grid field.
3. Identify the runtime creation path and lifecycle timing for each grid entity, and when `VuQuickRaceGame` invokes `0x3B50F4`.
4. Determine whether an additional grid entity can be safely introduced before the QuickRaceGame transform-placement stage.
5. Choose a remote-car controller strategy that does not take over the local player's input, then test transform updates on the game thread.
6. Only after a runtime spawn proof, connect the existing WebSocket relay and build a modified APK.

## Limitations

This is static analysis only. The game has not been run under instrumentation, the function has not been hooked or re-invoked, and no second car has been spawned. The serialized coordinates do not reveal their units. The manager's exact class name and the full renderer/physics side effects of the transform update remain unverified. No modified APK or playable online race exists yet.
