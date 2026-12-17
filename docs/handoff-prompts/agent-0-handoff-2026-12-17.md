# Agent 0 session handoff (written 2026-12-17, afternoon)

Paste `docs/handoff-prompts/agent-0.md` first (your role and rules), then this file. This file is the state of play
at the end of the previous Agent 0 session. Where it disagrees with `agent-0.md`, this file is newer; where it
disagrees with `PROJECT.md`, read both and tell the user. Do the "Session start" steps in `agent-0.md` as usual.

## 1. Stale items in agent-0.md

- The installed game is now **3.300.1.0** (SHA-256 `2856380E426639AF0F3326140CC8081CD08B943FFAB002FED2F5AEF0FDF24F8F`),
  not 3.300.0.0. Checked this session: file version and hash match `PROJECT.md`.
- "Not built yet / nothing has run in-game" is wrong. Probe, box ESP and aimbot all run in-game and passed tests.
- Agent 1's per-feature prompts are full prompts, not pointers; there is no `agent-1-master.md`.

## 2. Where the project stands

Built and tested in-game by the user (offline), SDK clone `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK`:

- Actor and camera probe (branch `probe`), box ESP (branch `esp`), nudge test (`aimtest`), aimbot v1 and hard lock
  (branch `aimbot`, latest commit `4827dc27`, local only, never pushed anywhere).
- **Hard lock build is installed.** `Retail\mods\AimAssist.dll` (HITMAN 3 folder) is the build from `4827dc27`,
  built 2026-12-17 01:13. Backup of the previous aimbot DLL: `Retail\AimAssist.dll.bak-prehardlock`. Older backups:
  `AimAssist.dll.bak-aimtest`, `AimAssist.dll.bak-probe` (same `Retail` folder). Only `AimAssist.dll` was copied; the
  SDK DLLs were not touched.
- **User tested the hard lock and said it was "pretty good" and "kind of enjoyable".** They did not report a crash,
  shake, or the old mouse-pulls-off problem. I did not ask them for the 13.10 test-script results in detail.
- **Agent 2 has NOT reviewed the hard lock diff** (`d94a2038..4827dc27`). I told the user the test could go first and
  Agent 2 should follow. That review is still owed. Per `agent-0.md`, hard lock writes input values through a hook, so
  Agent 2 is warranted, scoped to that diff range and the input paths. The user has not said yes or no to it yet.
- ESP and aimbot "still unconfirmed" items from `PROJECT.md` are still unconfirmed (F2 guard, 200 m crowd).

## 3. The user's three requests (in their words, ranked by what they said)

1. **Aimbot smoothing**: first said "fix the smoothing a little bit". **Then corrected themselves: smoothing is
   fine.** The real problem is sitting NPCs, see section 4. Do not spend effort on smoothing unless they raise it.
2. **Own UI**: "right now I press Insert and it's this guy's mod and I don't want that. I want my own UI. Press
   Insert and see only my UI, none of the options up top." Not started. Not researched. Details in section 6.
3. **Bone ESP**: "boxes now, but I want bone / skeleton detection." Blocked on the same missing data as the head
   fix. Details in section 5.

## 4. The sitting-NPC miss (the user's bug report)

- Symptom: on sitting NPCs the aimbot aims a bit above the head. Standing NPCs are fine. The user mentioned a small
  circle above suspicious NPCs' heads (the game's suspicion marker) and said the aimbot aims at that.
- Cause (from the code and `docs/specs/head-position-research.md`): head = foot (`m_mTransform.Trans`, 0x20) +
  1.65 m, a fixed constant. Seated is about 0.4 to 0.5 m too high, crouched 0.5 to 0.7 m, lying 1.2 to 1.5 m.
- The user was told this. The user then said "skip this, it's not that serious, I want to focus on the bone ESP".
  **They skipped the cheap `CalculateBounds` probe test** (research doc section 4, markers "h" and "b"). It is still
  the cheapest possible check and can be revived any time. Real bone data would fix both the head and the ESP.

## 5. Bone data research (the main thread right now)

What was established:

- SDK has no bone lookup (`head-position-research.md`). `BoneId_Enum::HEAD = 7` is never used. `ZAnimationBoneData`,
  `ZAnimatedActor` etc. are forward declarations only. Header offsets (0x10B8 `m_pAnimatedActor`, 0x88
  `m_pMorphemeEntity`, 0xE0 `m_pBoneData`) are **unverified** on 3.300.1.0.
- **Dumpspace** (`dumpspace.spuckwaffel.com`, the site the user had): checked. Its data comes from the GitHub repo
  `Spuckwaffel/dumpspace`; `Games/GameList.json` lists Unreal 3/4/5, Unity and Source games only. **No HITMAN, no
  IO Interactive, no Glacier.** Don't send the user back to it.
- **Nexus Dual Wield write-up** (the user pasted it; Nexus returns 403 to bots): build 3.280.0.0 only, no bone
  offsets, address table deliberately omitted. Useful leads only: pose-space bone transforms, pose is one frame
  ahead of entity matrices, SDK hook `ZHitmanMorphemePostProcessor_UpdateWeaponRecoil` (47's rig, not NPCs),
  runtime `ZHeroBoneAttachEntity` on a named bone (`l_hand_attacher`), exact bone names matter. The other Nexus page
  (HITMAN Enhanced First Person, `nexusmods.com/hitman3/mods/1476`) was **not read** (blocked); the user was offered
  to paste it or find a GitHub link, and has not.
- Idea parked: asking in the ZHMModSDK Discord for the NPC bone path. The user has not said whether they will.

The plan the user agreed to: **Agent 1 does static reverse-engineering research with REA**, then a read-only probe,
then the real read with Agent 2 review. The research prompt is written:

- `docs/handoff-prompts/agent-1-bone-research.md` (committed and pushed, commit `7087c93`).
  Static analysis of a **copy** of `HITMAN3.exe` in `C:\Users\superCookie\projects\hitman-aim\re-work\` (not yet
  created), six questions Q1 to Q6, about 120 tool calls budget, checkpoint commits, deliverable
  `docs/specs/bone-data-research.md`. No game run, no debugger, no feature code.
- Agent 2 is **skipped for the research** (read-only). It is **needed** for whatever reads bone memory afterwards.

Tooling state:

- **REA** (`github.com/morluto/rea`, MIT, 500k+ stars at time of check; I did not audit its code) was installed for
  Claude Code this session with `npx rea-agents@latest setup --yes --client claude-code` from `/tmp/reawork`.
  It added an MCP server entry to `C:\Users\superCookie\.claude.json` (backup
  `C:\Users\superCookie\.claude.json.rea.backup`) and a skill at `~\.claude\skills\reverse-engineer-anything`.
  An older global install and a stale antigravity registration also exist (`AppData\Roaming\npm\node_modules\rea-agents`);
  I did not touch them.
- **Java:** user installed Temurin JDK **25.0.5.1** (confirmed from their PowerShell output).
- **Ghidra 12.2:** I unzipped `ghidra_12.2_PUBLIC_20261016.zip` (from the user's Downloads, 569 MB, not deleted) to
  `C:\Tools\ghidra_12.2_PUBLIC` (`ghidraRun.bat` present) and set the user-level env var `GHIDRA_INSTALL_DIR` to that
  path. Not yet verified by REA's doctor because Claude Code had not restarted.
- The user is **restarting Claude Code now.** Next: they open a fresh session in the `hitman hacks` folder and (I
  suggested) ask "run the REA doctor and check Ghidra is available", then paste the bone research prompt into a
  separate fresh Opus session. If the doctor still says Ghidra is not configured, ask for its output.
- Open point: the user asked about cost. I said I don't know token counts, guessed hundreds of thousands to a couple
  of million, and recommended Opus medium to start, extra-high if it wanders. That is a guess; say so if asked.

## 6. The UI request: what I know and don't

- Claim given to the user (unverified, I have not read the SDK UI code): the SDK's menu bar, panels and branding are
  drawn by its ImGui code, our clone is a private fork, so we can hide the SDK menu bar and make Insert open only
  our window. Our `dinput8.dll` loader is the SDK's mechanism; no separate injection is needed.
- What to do first: a short **read-only research task** on the SDK's UI code (where the Insert toggle, the top menu
  bar and the mod list are drawn; how a mod registers its window; whether our `AimAssist` window can be shown while
  the rest of the SDK UI is hidden; what F11 does today). Then a spec, then Agent 1. **Agent 2 needed** (changes the
  SDK's input and UI hooks). Current keys: Insert opens the SDK panel (`console_key = 0x52` in `Retail\mods.ini`),
  F11 hides or shows the SDK UI, our ESP also hides with F11 (user decision).
- Ground rules still apply: nothing online, nothing installed into the game folder without the user saying so.
  Rebranding the user's own build is fine; do not impersonate anyone else's project in a shipped artifact.

## 7. Decisions and facts recorded this session

- `PROJECT.md` item 10 records: hard lock installed and tested, sitting-NPC miss, Dumpspace and Nexus findings, REA
  installed, research prompt path. Pushed.
- Head fix and bone ESP are one research track. Smoothing is closed. UI is open, unstarted.
- The user chose to try REA with a free disassembler (Ghidra) and run it themselves, offline, on a copy.

## 8. How the user wants answers

They said it plainly: **very short, bullet points, ordered by importance, most important first.** They are a
non-programmer, eat/step away mid-task, and approve things by saying "yes", "okay", "do it". They accept installs
when asked explicitly ("install REA for me then write a detailed prompt"). They interrupt to correct plans
("smoothing is fine"). Don't re-ask answered questions. Give one recommendation, not a survey. No emojis.

## 9. Things I got slightly wrong or should double-check

- I briefly put a backup DLL in the notes repo folder by mistake, then moved it to `Retail\AimAssist.dll.bak-prehardlock`.
  The repo tree was clean afterwards (checked).
- I said "the other Nexus page probably reads the head bone". Unverified. Don't repeat as fact.
- I said Hopper likely doesn't run on Windows. Unverified, irrelevant now (Ghidra chosen).
- Token cost numbers are guesses (section 5).
- The CRLF warning on commit is normal on this machine.

## 10. Next actions, in order

1. Ask the user how the REA doctor check went and whether Ghidra shows as available. If not, debug (env var, JDK on
   PATH, Claude Code restart).
2. Ask whether to run Agent 2 on the hard lock diff (`d94a2038..4827dc27`). My recommendation: yes, scoped, now that
   the user's test went well. One line, then write `docs/handoff-prompts/agent-2-aimbot-hardlock.md` if they agree.
   Also ask for the hard lock test results (shake? mouse pull? press-to-lock time?) only if they volunteer, don't
   interrogate.
3. When the bone research report arrives (`docs/specs/bone-data-research.md`), read it critically: check that every
   offset has instruction-level evidence and a confidence label. Then decide: in-game bone probe (Agent 1, then user
   test), then Agent 2 review, then use it in the aimbot head and the bone ESP.
4. Start the UI research task (section 6) once the user wants it. Write its prompt to `docs/handoff-prompts/`.
5. Still open from before: whether to move the SDK base from `a3e3621f` to `d5aa0173`; Steam "only update when I
   launch" setting for HITMAN 3 (matters now: a game update invalidates any offsets the research finds).
6. Keep `PROJECT.md` current, small commits, push each, no AI attribution, never force-push.

## 11. Ground rules (verbatim, put in every prompt you write)

1. **Offline / single-player only.** Never touch online features: Elusive Targets, leaderboards, server-side
   progression, anything that talks to the game's servers. Don't help build, ship or share anything that works online.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. **Never install into the game folder** unless the user says so. Build output stays in the build folder until the
   user asks for an install.
4. Never push to the upstream ZHMModSDK remote. It is someone else's repo.
5. If a request would cross rule 1, say so plainly and propose an offline alternative.
