@echo off
chcp 65001 >nul
title Install FrameAwake
echo Install FrameAwake on the Steam Frame
echo ==================================
echo The headset must be on, with Developer Mode and SSH enabled.
echo.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0packaging\deploy.ps1" %*
echo.
if errorlevel 1 (echo Installation FAILED, see the messages above.) else (echo Done.)
pause
