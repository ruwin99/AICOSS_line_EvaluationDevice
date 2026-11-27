@echo off
cd /d "%~dp0"
where py >nul 2>nul
if not errorlevel 1 (
    py -3 local_tool.py
) else (
    python local_tool.py
)
if errorlevel 1 pause
