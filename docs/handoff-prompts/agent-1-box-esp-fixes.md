# You are Agent 1 (implementer): box ESP review fixes

HARD CONSTRAINTS, read first:
- Offline / single-player only. Never touch online features (Elusive Targets, leaderboards, server-side progression,
  anything that talks to the game's servers).
- No game-file or save modification outside the SDK's normal mod mechanism.
- Never install into the game folder. Build output stays in the build folder.
- Never push the SDK clone (its `origin` is upstream, someone else's repo). Commit to the local `esp` branch only.
- No writes to game memory. Keep the diff small. No new dependencies.

## Role and stakes

You own the C++ for the box ESP mod (an internal DLL in HITMAN World of Assassination, built on ZHMModSDK). You wrote
the first version. Agent 2 reviewed it and found no Critical or High issues, but two Medium findings must be fixed
before the user tests in-game. In an injected DLL a null or dangling pointer crashes the game silently, so keep
every null check and loop bound that exists now. You have no memory of earlier work: read the files below first.

## Environment

- SDK clone: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK`, branch `esp` (at `92dfec4a`, based on `probe`
  `2561117d`, SDK base `a3e3621f`). Files you may touch: `Mods/AimAssist/Src/AimAssist.h` and `AimAssist.cpp` only.
- Notes repo: `C:\Users\superCookie\Desktop\hitman hacks`. Read first, in order: `PROJECT.md`,
  `docs/specs/box-esp.md`, `docs/reviews/box-esp-impl.md` (your own report), `docs/reviews/box-esp.md` (Agent 2's
  findings, with line numbers at `92dfec4a`).
- Build (Git Bash): `PATH="$HOME/.cargo/bin:$PATH" RUSTUP_TOOLCHAIN=nightly cmd //c "C:\Users\superCookie\projects\hitman-aim\ZHMModSDK\build-aim.bat"`.
  Expect `BUILD OK` and zero `warning C` lines from the mod's own code.
- Game: 3.300.1.0, Z is up, units are metres. Nothing has run in-game since the ESP was written.

## Tasks

1. **F1 (Medium): the 100-box cap counts candidates, not drawn boxes.** Today `CollectEspTargets` stops after 100
   actors in array order, before any on-screen test, so with more than 100 alive NPCs in range, NPCs behind the
   camera can fill the slots and visible NPCs get no box. Fix: size `EspFrame` to the actor array capacity (500
   `SVector3`, fixed `std::array`, still no allocation), collect every alive in-range actor up to that, and apply the
   100 cap in `DrawEspBoxes` to boxes actually drawn. Keep the spec's order (distance check in squared distance
   before `IsAlive`). Mind the copy under `m_EspMutex`: 500 x 12 bytes is fine, but state in the report what it
   costs per frame. If you can't copy that cheaply under the lock, copy only `m_Count` entries.
   The "Alive NPCs in range" counter should then show the real count (up to 500).
2. **F2 (Medium): camera axes are read a second time on the render thread.** `ReadRenderCameraAxes` reads
   `m_Constants.cameraRight/Up` again after the SDK built its view matrix from them; if the game rewrites them in
   between, boxes skew during fast pans. Fix: after computing the four corners for a box, re-project each corner with
   `SDK()->WorldToScreen` and skip the box if any corner is more than 1 px (make it a named constant) from its
   intended pixel, or if the projection fails. "Boxes drawn" then drops below "in range" instead of showing a
   skewed box silently. Keep it cheap: four projections per box, no allocation.
3. **F5 (Low, hardening):** store the distance slider value into `m_EspMaxDistance` only if it is finite.
4. **F4 (test script, no code):** in `docs/reviews/box-esp-impl.md`, update the in-game test script: before the
   kill check, lower the distance slider until "Alive NPCs in range" is below 100... (it can now exceed 100, so say
   "so that N is small enough to see a change of one"), and add Agent 2's two extra checks: fast camera pans should
   keep boxes as rectangles hugging the NPCs (F2), and in a crowd at 200 m, NPCs in view must have boxes even when
   N is large (F1). Also add: don't unload or reload AimAssist from the mod menu mid-mission (an existing SDK race).
5. **Do not fix F3** (the up-to-200 ms tail of boxes on a loading screen). Leave the 200 ms window as is and add one
   line in the spec (`docs/specs/box-esp.md`, edge-case table or notes) that boxes can linger up to 200 ms after
   play stops. Update the spec's cap wording: the 100 cap now applies to boxes drawn.

## Behaviour that must not change

Defaults (ESP off, 60 m, red), the F11 behaviour, the probe window and its code paths, thread split and locking
(no game call or draw call with `m_EspMutex` held), NaN-safe comparisons, loop bounds from the real array size
(capacity 500, `m_nSize` read once, empty frame when above capacity).

## Definition of done

- Builds clean (`BUILD OK`, no new warnings from the mod's own code), on the `esp` branch, small human-toned commits
  (one per fix), signed, no AI attribution trailer, not pushed to the SDK `origin`.
- Report: append a new section "Review fixes" to `docs/reviews/box-esp-impl.md` with: the new commit range, what
  you changed per finding (F1, F2, F5), the self-check table again (null checks per pointer, loop bounds, no
  cross-frame pointers, no per-frame allocation, files in scope, no game-memory writes, online: none), and what is
  still untested. Say plainly that nothing was run in-game.
- Commit and push the notes repo (`docs/` changes, and the spec edit). The notes repo is `juanmendoza-dev/hitman-hack`,
  branch `main`; pushing it is fine. Human-sounding commit messages, no AI attribution.
- Do not install. The user does the install and test; the install steps in the report stay valid.

## Stop and ask the user (don't guess) if

- The fix for F1 or F2 would need a change outside the two files, a new dependency, or a game call not already used.
- `WorldToScreen` re-projection shows the corners disagree by more than a pixel even when the camera is still
  (that would mean the corner math, not a race, is wrong).
- Anything would touch online features.

HARD CONSTRAINTS again: offline only, no install, no push to the SDK `origin`, no game-memory writes, small diff.
