# Chams: can it be done?

Work in progress. Exe 3.300.1.0, SHA-256 `2856380E...F24F8F`. Addresses are RVAs in that file.

**SEEN** = read in the code of the exe or the SDK. **GUESS** = likely, not proven. Nothing here has been run in the game.

## Notes so far: the game's own glow

- Every drawn object has a glow type, one byte at `+0x61` of its render node. SEEN `0x13403E4`
- `DrawInstinct` (`0x133FF40`) draws the glowing objects into an ID image, then draws outlines from it. SEEN
- The ID pass has the depth test off and only marks the stencil. SEEN, state `0x370` built at `0x1290189`
- Some types also get a second mark with the depth test on, for the visible part only. SEEN, state `0x380` built at `0x12902B5`
- Each type has its own fill colour, outline colour, width and fade distance. SEEN, property table `0x1F6D1A0`
- With Instinct off only types 19 to 24 and 28 to 30 are drawn. SEEN, table `0x1342588`
- At most 63 marks per frame. SEEN `0x1340B40`
- The SDK documents an input pin `SetGlowType` for NPCs. SEEN `Pins.h:1515`
- The glow list (`+0x41F0` of the render graph manager) is walked every frame, whatever the walls hide. Only hidden flags, view and distance are checked. SEEN `0x12AE520`
- Types 22, 23 and 24 take their colours from `ZRenderGlobalEntity` (vtable `0x1F869D0`), fields `0x768`, `0x7A0`, `0x7D8`. SEEN `0x13A3060`
- The game sets an NPC's type in `0x15B0B0`, from the choice made in `0x15AEA0`. SEEN
- The engine has an override that makes those updates wait: slots 75 (set) and 76 (clear) of `ZLinkedEntity`. SEEN `0x11C7A60`, `0x11C7AA0`, `0x11C7B30`
