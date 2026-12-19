# Ghost playback update-path inspection — build 2026.11.02

## Scope

Static inspection of the user-supplied ARM64 native library. No game code was executed. No proprietary assets or binary files are included here.

## Resource setup path

The function at 0x3212b4 operates on an object that stores a resource pointer at offset +0xc0. It obtains a resource through helper 0x3214e4 using a key/string associated with the object at +0xa0, allocates a 0xf00-byte buffer, and passes the resource data beginning at +0x38 to a parser/helper at 0x2ce804. It then stores the allocated object at +0xc0 and performs additional setup through virtual dispatch.

This is consistent with a resource-backed playback/configuration object. The resource-key formatter at 0x321634 uses the literal `GhostCar%d`, matching the previously observed GhostCar resource naming convention.

## Update/timer path

The candidate update routine at 0x3216d8 does the following:

1. Reads the resource/object pointer from [this + 0xc0].
2. Checks a state byte at resource offset +0xd0c.
3. Reads float values at offsets +0xd10 and +0xd18 and compares them.
4. When the state and time condition pass, invokes a cleanup/state transition helper.
5. Looks up a callback-like object at [this + 0x98] and invokes its virtual method at vtable offset +0x18, passing a small stack value.
6. Optionally performs another cleanup path depending on flags at [this + 0xb8] and [this + 0xb9].

The companion release routine at 0x3217a4 decrements a reference count on the +0xc0 resource, clears the pointer, and dispatches a cleanup method through a global manager.

The inspected update routine contains no visible writes to a vehicle transform, position, orientation, velocity, or physics body. Its observable work is timer/state gating and callback dispatch. Therefore this routine is not a verified live pose-update or remote-car injection point.

## Interpretation

- The GhostCar resource path is real and resource-backed.
- The +0xd10/+0xd18 values are time-like float fields, but their exact semantics are not decoded.
- The callback at [this + 0x98] may signal a timeline event or completion; its meaning is not established.
- The 0x3216d8 routine alone does not demonstrate that a ghost car can be driven by externally supplied position samples.
- This negative result does not rule out transform application in another helper, in the parser, or in a separate ghost entity update path.

## Next targets

1. Trace the parser/helper at 0x2ce804 and determine the structure of the GhostCar resource.
2. Trace the callback stored at [this + 0x98] and identify what event it signals.
3. Locate the actual `VuGhostCarEntity` or `VuCarEntity` transform update methods and their call sites.
4. Search for a controlled route to create a second renderable car entity in an ordinary single-screen race.

No online multiplayer APK exists yet. The relay server remains separate from the native game.
