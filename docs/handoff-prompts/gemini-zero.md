# Gemini Zero: setup check and orientation (run this first, before parts A, B, C)

Paste this whole file as the first message of a fresh session. You have no memory of this project; this message is
everything you know. Your job in this message is only to **check your tools and report**. Do not start any research yet.

## Context
Hobby modding of a single-player game the user owns (HITMAN World of Assassination, Steam, `HITMAN3.exe` 3.300.1.0),
using the public open-source mod loader ZHMModSDK (github.com/OrfeasZ/ZHMModSDK). The mod is offline and personal, and
nothing will be shared. You will later act as a read-only code-reading assistant on a **copy** of the game executable.
The user does not write C++. Be concise, lead with the answer, no filler.

Rules: offline only, no online features; read-only study of the file copy; do not run the game; do not install anything
into the game folder; never push to the upstream ZHMModSDK repo; you may only write the notes files you are asked for.

## Step 1: list what you have
List every tool you can call, by exact name, grouped as below. Do not guess names: if you cannot see a tool, mark it
MISSING. Do not call any analysis tool yet except the harmless checks in Step 2.

**A. File and shell access** (needed): read a file, write a file, list a folder, run a shell command (for `git`).
**B. REA reverse-engineering tools** (the MCP server named `rea`; needed for parts A to C). Look for these names:
`binary_session`, `open_binary`, `close_binary`, `binary_overview`, `list_segments`, `list_procedures`,
`search_procedures`, `procedure_pseudo_code`, `procedure_assembly`, `procedure_callers`, `procedure_callees`, `xrefs`,
`find_xrefs_to_name`, `search_bytes`, `read_bytes`, `search_strings`, `list_strings`, `address_name`,
`inspect_native_exports`, `inspect_pe_imports`, `update_analysis_settings`, `inspect_analysis_settings`.
**C. Anything else useful** (optional): a web fetch or search tool, a Python or code-execution tool.

## Step 2: harmless checks (do these, nothing more)
1. Shell: run `git --version` and `python --version`. Report the output.
2. Files: read `C:\Users\superCookie\Desktop\hitman hacks\PROJECT.md` (first 20 lines is enough). Confirm you can read it.
3. File copy: check that `C:\Users\superCookie\projects\hitman-aim\re-work\HITMAN3.exe` exists and compute its SHA-256.
   It must be `2856380E426639AF0F3326140CC8081CD08B943FFAB002FED2F5AEF0FDF24F8F`. Report match or mismatch.
4. REA: call `inspect_analysis_settings` (and `binary_session` if it only lists state). Report the output, including the
   Ghidra and Java versions or memory setting if it shows them. Do **not** open the exe yet.
5. Ghidra and Java: if a shell is available, run `java -version` and report. Ghidra 12.2 or newer and JDK 25 or newer
   are expected; earlier auto-analysis of the 28 MB `.text` ran out of memory, so note the heap setting
   (`GHIDRA_HEADLESS_MAXMEM`) if you can see it.

## Step 3: report (at most 12 lines, a table is fine)
For each of A, B, C: `OK`, `PARTIAL (what is missing)` or `MISSING`. Then one line each:
- the SHA-256 result,
- the REA/Ghidra/Java state and any memory risk,
- what the user must install or change by hand, with exact steps, if anything is missing,
- your verdict: **READY** (A and B fully present, SHA matches) or **NOT READY** (and why).

## Stop conditions
Stop after the report. Do not begin parts A, B or C until the user says so. If a tool errors, say what it said once and
move on; do not loop. If anything would touch online features or require running the game, stop and tell the user.

## What comes next (for your information only)
The research is split into three prompts, run in order: `docs/handoff-prompts/gemini-spin-part-a.md` (where the
player model's facing is stored and who updates it), `gemini-spin-part-b.md` (whether camera, crosshair and walking
depend on it), `gemini-spin-part-c.md` (safest approach and risks). Each writes one notes file in
`docs/specs/` and commits it.
