@echo off
REM Draws what the mod puts on the screen and compares it with the saved pictures. See pictures.py for the arguments.
python -I "%~dp0pictures.py" %*
