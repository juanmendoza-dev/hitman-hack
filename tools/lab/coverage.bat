@echo off
REM Shows which lines of the mod no test runs. See coverage.py for the arguments.
python -I "%~dp0coverage.py" %*
