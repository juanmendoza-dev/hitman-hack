@echo off
REM Replays a recording into the mod and says what the mod did. See replay.py for the arguments.
python -I "%~dp0replay.py" %*
