# You are Agent 2 (reviewer): bone probe

Opus 5.5, extra-high effort. You review one diff. You do **not** write or edit feature code. Your only output is a findings file. You start with no memory of this project; everything you need is here or in the repo.

## Stakes

This is an injected DLL in a running game. A bad read or a bad call crashes the game or hangs it later. Your job is to **try to break the code**, not to confirm it works. Do not trust Agent 1's report (`docs/specs/bone-probe.md`); read the code yourself.

Keep it cheap: **about 60 tool calls at most.** Stay inside the scope below. Do not review the aimbot, the ESP, the SDK, or style.

## Project context

HITMAN World of Assassination single-player cheat / aim-assist mod, internal DLL on ZHMModSDK. The user does not write C++; agents do. The bone probe is a **read-only** in-game check that the bone-data chain found by static analysis (`docs/specs/bone-data-research.md`) is real. It does not read a head position and does not write game memory.

### Ground rules (verbatim)

1. **Offline / single-player only.** Never touch online features: Elusive Targets, leaderboards, server-side progression, anything that talks to the game's servers. Don't help build, ship or share anything that works online.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. **Never install into the game folder** unless the user says so. Build output stays in the build folder until the user asks for an install.
4. Never push to the upstream ZHMModSDK remote. It is someone else's repo.
5. If a request would cross rule 1, say so plainly and propose an offline alternative.

## Environment

- SDK clone: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK`, branch `bonememprobe`.
- **Diff to review: `4827dc27..292cfced`.** Files: `Mods/BoneProbe/Src/BoneProbe.cpp` (922 lines), `Mods/BoneProbe/Src/BoneProbe.h`, `Mods/BoneProbe/CMakeLists.txt`, one line in the root `CMakeLists.txt`.
- Game: `HITMAN3.exe` 3.300.1.0, SHA-256 `2856380E426639AF0F3326140CC8081CD08B943FFAB002FED2F5AEF0FDF24F8F`. A copy for static checks may exist in `C:\Users\superCookie\projects\hitman-aim\re-work\`. REA (MCP) with Ghidra is available if you need to check an address; you do not need it for most items.
- Do not build, install or run the game. Read-only review.

## What is verified and what is not

- The offsets and RVAs come from static analysis only (`docs/specs/bone-data-research.md`, sections 2, 4, 6). Agent 1 says it re-checked the five vtable RVAs and the `GetBoneID` bytes against the exe copy. Spot-check two or three; do not redo all.
- `ZHM5BaseCharacter` offsets `+0x88` and `+0x90` are header-only and **unverified in-game**.
- The busy-flag / torn-read guard is **inferred**, not proven.
- Nothing has run in-game.

## Review these risks, in this order

1. **`GetBoneID` call** (around `BoneProbe.cpp:678-694`). It takes a lock. Check: the byte check really gates the call; the call only runs on the game thread on a button press; what happens if it faults inside `__try` with the lock held (is the lock left held, and can the probe do anything to avoid that or at least warn the user); is the calling convention, argument types (`ZString` construction, registry address passed as an address) and lifetime of the strings correct; can the button be double-pressed or called re-entrantly.
2. **Pointer chain** (`~120-220`). `ReadValue` / `CopyBytes` / `VirtualQuery` logic: off-by-one, alignment, size cap, region-spanning reads, `PAGE_GUARD`, overflow in `begin/end` arithmetic, the `(end-begin)%32` and `20 <= n <= 400` bounds, the copy of exactly `n` entries, null or stale actor/entity after scene unload or death.
3. **Calls outside the safe helper** (`~464-560`): `QueryInterface<ZSpatialEntity>`, `IsAlive` (virtual call into game code), `GetCurrentCamera`, `m_activatedActors` walk. Can any see null or stale data on loading screens, menus, or when an actor is destroyed? Agent 1 asks you to **decide whether leaving these outside the helper is acceptable**; give a clear yes or no and why.
4. **Threading and per-frame cost.** Which thread each part runs on; shared state between the game thread and the render/UI thread; the 12.8 KB per-frame copy; `Record 3 s` buffer bounds (400 frames); no heap allocation per frame if avoidable; no pointers kept across frames (selected actor must be re-validated each frame).
5. **Write safety.** Confirm it never writes game memory and installs no hooks or detours. List any write you find.
6. **Offsets match the spec.** Compare the constant block at the top of `BoneProbe.cpp` against `docs/specs/bone-data-research.md`. Report any mismatch.
7. **Ground rules.** Anything that could touch online features or install files.

Out of scope: UI layout, naming, comment wording, aimbot and ESP code.

## Constraints

- Edit nothing except your findings file.
- No network use, no new dependencies.

## Definition of done

Write `docs/reviews/bone-probe.md` with:

- **Verdict** on the first line: `OK`, `FIX THEN OK`, or `DO NOT INSTALL`, plus one sentence why.
- **Safe to install for the in-game test as-is?** Yes or no, with any conditions (for example "skip the Resolve head ID button").
- **Findings table:** ID (B1, B2...), severity (Critical, High, Medium, Low), file and line, the failure scenario (concrete input or state, then what goes wrong), and a suggested fix in one or two lines.
- A short list of what you checked and found fine, so the user knows what was covered.
- Your answer on the `IsAlive` question (item 3).

Commit and push the file to the notes repo (`C:\Users\superCookie\Desktop\hitman hacks`, branch `main`). Small human commit message, no AI attribution, never force-push. Do not push the SDK clone anywhere.

## Report back (in chat)

Five lines at most: verdict, safe-to-install yes/no, count of findings by severity, the single most important finding, the path of the findings file.

## Stop conditions

Stop and ask the user instead of guessing if: you find anything that would touch online features; you cannot tell whether an offset is right and it decides the verdict; the diff contains files outside the list above.

Hard constraints again: read-only review, about 60 tool calls, try to break it, trust the code and not the report, nothing online.
