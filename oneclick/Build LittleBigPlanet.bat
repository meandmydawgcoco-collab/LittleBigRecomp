@echo off
rem One click: builds LittleBigPlanet for Windows from your own game. Bring your own game.
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0build-lbp.ps1" %*
