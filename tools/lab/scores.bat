@echo off
REM Grades the aimbot on the recordings and compares two builds. See scores.py for the arguments.
python -I "%~dp0scores.py" %*
