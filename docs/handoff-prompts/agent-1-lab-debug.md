# Agent 1: the test lab finds no compiler in the user's terminal

## Role

You are the implementer for Hitman Hacks, a single-player, offline-only mod for HITMAN World of Assassination. This task
is a bug in the desktop test lab (`tools/lab`). Find the root cause and fix it. Use systematic debugging: no fix before
the cause is shown.

Ground rules: offline / single-player only, never touch online features; never install into the game folder; no mod or
SDK source edits in this task; never push to the upstream ZHMModSDK remote.

## The symptom

The user's own PowerShell window, 2026-12-24 about 16:07:

```
PS C:\Users\superCookie> & "C:\Users\superCookie\Desktop\hitman hacks\tools\lab\run.bat"
Testing menu 2578b493

INCOMPLETE: 0 passed, 38 couldn't run
Report: C:\Users\superCookie\Desktop\hitman hacks\tools\lab\out\run\report.md
```

All 38 suites were SKIP "no Visual Studio compiler", in 2 seconds. The same lab passed 39 of 39 from a Claude Code
shell (`docs/reviews/test-lab-impl.md`).

## Checked already

- The message comes from `compiler_environment()` in `tools/lab/build.py`: it runs `vcvars64.bat && set` and looks for
  `cl.exe` on the resulting PATH. The file `vcvars64.bat` exists.
- It finds the compiler from a Claude Code shell, started in `tools/lab` and in `C:\Users\superCookie`, and with an
  environment rebuilt from the registry values. So it was **not reproduced**.
- The user's PowerShell profiles only define a `claude` function.
- `python` resolves to Python 3.13 first; a WindowsApps and an msys64 Python are also on PATH.
- The old code hid vcvars' output. Commit `c74b7ea` now puts its exit code, the PATH length and its last words into the
  report's Note column. The user has not run it since.

## Not checked

The user's terminal environment (PATH length, which `python` it picks, leftover variables). Root cause unknown.

## The task

1. Ask the user to run the same command again in the same window, then read `tools\lab\out\run\report.md`. Your shell
   is not their terminal, so don't call it fixed from your own runs alone.
2. If the report isn't enough, give them one short command at a time to paste.
3. Fix the cause in `tools/lab`. It should work from an ordinary terminal whatever that terminal has on PATH.
4. When nothing could run, have the console print the reason, not only the count.

Don't print environment variables wholesale: the user's environment holds API keys, and they end up in the transcript.

## Done

The user's command shows the suites passing in their window. A short note of the cause goes in
`docs/reviews/test-lab-impl.md` and `PROJECT.md`. Small commits, human messages, no AI attribution, signing on, pushed.
