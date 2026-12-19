# VuCarEntity transform-method candidates — build 2026.11.02

## Scope and evidence

Static ARM64 analysis of the user-supplied native library. No binary or proprietary game asset is included here.

The RTTI record at 0x81b338 resolves to the class-name string `11VuCarEntity` at 0x13c9c8. The associated vtable group has its typeinfo pointer at 0x81b188 and its address point at 0x81b190. Two adjacent virtual slots are especially relevant:

| Vtable slot | Function | Observed behavior |
|---|---:|---|
| 0x81b1f8 (address point +0x68) | 0x2ca6bc | Reads transform-like data from the car object and writes a 0x40-byte result to the output pointer passed in x1. |
| 0x81b200 (address point +0x70) | 0x2ca8dc | Accepts a 0x40-byte transform-like structure through x1, converts it, compares it with current car state, and updates internal/physics-related state when a threshold condition is met. |

## Getter candidate: 0x2ca6bc

The function receives the car object in x0 and output storage in x1. It reads a transform component pointer from [this + 0x90], loads vector data at component offsets +0x60 and +0x80, and reads additional orientation/position-like values from [this + 0x8d0] and [this + 0x8d8]. It passes a temporary structure through helper 0x2cbb84, then copies the resulting 0x40 bytes to the caller's output structure.

This is strong evidence for a transform/state getter. Exact field meanings and coordinate space are not yet decoded.

## Setter candidate: 0x2ca8dc

The adjacent virtual method receives the same 0x40-byte structure through x1. It reads its vector/scalar fields, combines them with the car's current values at offsets +0x8d0/+0x8d8 and its transform component at +0x90, and calls the same conversion helper 0x2cbb84.

It then consults the car's physics-related object at [this + 0x2d8] through virtual methods at offsets +0x68 and +0x78. If its computed difference exceeds a threshold, it updates state associated with [this + 0x2d0] (including fields around +0x150/+0x158), rebuilds a transform-like structure, and calls helper 0x5e0858. Finally, it passes a transform-like structure to a method on the component at [this + 0x90].

The behavior is consistent with a world-transform setter or teleport/reposition operation with physics synchronization. The exact public semantic name is unknown; do not assume it is safe to call every frame or from an arbitrary thread.

## Why this is the strongest lead so far

Unlike the GhostCar timer routine, these two adjacent VuCarEntity virtual methods visibly transfer a 0x40-byte transform-like structure in both directions. If the second method can be safely invoked on a second car entity during a race, it may provide the core operation needed to render a remote player's position.

This is not yet a working multiplayer hook. Remaining unknowns:

1. Exact layout of the 0x40-byte structure (matrix, position/quaternion, or engine-specific transform).
2. Whether the setter is intended for teleport/restore operations or continuous movement.
3. Required thread and physics update phase.
4. How to create/register a second visible car entity in a normal single-screen race.
5. How to keep its wheels, animation, effects, and collision behavior coherent without taking control away from the local player.
6. Whether a `VuGhostCarEntity` subclass can use the same inherited transform interface safely.

## Next steps

- Decode helper 0x2cbb84 and identify the 0x40-byte structure.
- Trace callers of vtable offsets +0x68/+0x70 and see which engine subsystems use them.
- Inspect the `VuGhostCarEntity` inheritance/vtable path and its creation route.
- Build a minimal native test harness only after the object lifetime and thread requirements are understood.

The relay server is not connected to this code yet, and no multiplayer APK has been produced.


## Matrix-layout confirmation through helper 0x2cbb84

The shared helper at 0x2cbb84 loads sixteen single-precision values from each of two 0x40-byte inputs, performs SIMD multiply/add operations in four groups, and writes four 16-byte vectors (0x40 bytes total) to its output. This is a 4x4 float-matrix multiplication routine, not an arbitrary 16-float packet. Both 0x2ca6bc and 0x2ca8dc call it while moving data to/from the car object's transform component. That makes the 0x40-byte argument a matrix-like transform with high confidence. Matrix storage order, handedness, units, and world-vs-local convention still need verification.
