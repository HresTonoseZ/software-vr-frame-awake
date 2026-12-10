@echo off
chcp 65001 >nul
title Uninstall FrameAwake
echo Remove FrameAwake from the Steam Frame
echo ===================================
echo Puts SteamVR back as it was and removes every file FrameAwake created.
echo.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0packaging\deploy.ps1" -Uninstall %*
echo.
if errorlevel 1 (echo Uninstall FAILED, see the messages above.) else (echo Done.)
pause
