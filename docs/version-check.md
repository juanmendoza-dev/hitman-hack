# SDK vs installed game: version check

> **Out of date since 2026-12-16 00:19:** Steam updated the game to **3.300.1.0** (size 41,930,632 bytes,
> SHA-256 `2856380E426639AF0F3326140CC8081CD08B943FFAB002FED2F5AEF0FDF24F8F`). Everything below describes
> 3.300.0.0. At runtime, the `a3e3621f` SDK build logged `ZWorldInventory_DestroyItem` as unresolved, as predicted
> below. Re-run the scan against 3.300.1.0 before relying on these results. See
> `docs/reviews/actor-camera-probe-impl.md` section 8.

Date: 2026-12-15. Method: read-only byte-pattern scan of the installed `HITMAN3.exe` using every pattern the
ZHMModSDK source defines (`tools/verify_patterns.py`). Nothing was run, injected or modified.

## Installed game

| | |
|---|---|
| Path | `C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3\Retail\HITMAN3.exe` |
| File / product version | 3.300.0.0 |
| Size | 41,929,096 bytes |
| Modified | 2026-11-26 |
| SHA-256 | `CDF33EE65C0CD511632428C768FE83916A6F943DE7A290096AE7F999AFC1D74E` |
| Steam app / build id | 1659040 / 26758069 (Steam reports it as current) |

## SDK source

ZHMModSDK is open source (Orfeas Zafeiris, `OrfeasZ/ZHMModSDK`). The clone is at
`C:\Users\superCookie\projects\hitman-aim\ZHMModSDK`. Its latest upstream commit is `d5aa0173` (2026-12-11).

## Results

Commented-out patterns in the SDK source are ignored. 267 live patterns.

| SDK source | Exactly 1 match | Ambiguous | No match |
|---|---|---|---|
| `a3e3621f` (2026-12-10) | 264 | 3 | **0** |
| `d5aa0173` (2026-12-11, latest) | 263 | 3 | **1** |

- **No-match at latest:** `ZWorldInventory_DestroyItem`. The latest commit is titled "Update
  ZWorldInventory_DestroyItem pattern for game version **3.300.1.0**". The installed game is **3.300.0.0**, and the
  pre-change pattern matches it. So this one pattern targets a newer game build than the one installed.
- **Ambiguous (2 matches each):** `ActiveGrid`, `BoolConditionListenerManager`, `AgentsStore`. All three are
  global-variable lookups. They were ambiguous in earlier SDK snapshots too, so this isn't new. The SDK uses the first
  match, and these globals are not needed for aim work.

## Conclusion

- The installed game matches the SDK source as of 2026-12-10. All 267 function and global patterns resolve (264
  uniquely, 3 ambiguously).
- Latest SDK source differs from the installed game in exactly one function (`ZWorldInventory_DestroyItem`), which
  looks like the only pattern changed for 3.300.1.0 so far. It is an item-destruction function, which a first
  aim-assist feature does not need.
- **Recommendation:** start from SDK commit `a3e3621f`, which matches the installed game. If Steam later updates
  the game to 3.300.1.0, switch to the latest SDK and re-run `tools/verify_patterns.py`.

## What this does NOT prove

- A matching pattern shows the function's starting bytes are the same. It does not prove that **struct layouts**
  (member offsets in the SDK's `Glacier/*.h` headers such as `ZActor`, `ZHitman5`) are unchanged. Past SDK commits
  show offsets changing between versions (for example `cc5760c8`, "Update pattern and offsets for game version
  3.290.1.0"). Layout correctness needs checking at runtime or with deeper reverse engineering of the specific
  fields we use.
- It does not prove the SDK runs correctly in this setup. That needs a build and an in-game launch (offline).
- Whether 3.300.1.0 is actually released could not be checked from here. Only the SDK commit message mentions it.

## Re-running

```
python -I tools\verify_patterns.py "<path>\HITMAN3.exe" "<path to SDK clone>" out.md
```

Raw outputs: `pattern-scan-a3e3621f.md` and `pattern-scan-head.md` in this folder.

## Re-scan on 3.300.1.0 (2026-12-16)

Installed `HITMAN3.exe` 3.300.1.0 (SHA-256 `2856380E...F24F8F`), same tool.

| SDK source | Exactly 1 match | Ambiguous | No match |
|---|---|---|---|
| `a3e3621f` (probe base) | 263 | 3 | 1 (`ZWorldInventory_DestroyItem`) |
| `d5aa0173` (latest upstream) | 264 | 3 | **0** |

`d5aa0173` resolves every pattern on the installed game. The same 3 ambiguous globals as before (not used for aim
work). Moving the probe base to `d5aa0173` is safe on patterns; struct offsets still need an in-game check.
