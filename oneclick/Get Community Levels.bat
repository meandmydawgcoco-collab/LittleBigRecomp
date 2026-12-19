@echo off
rem One click: gets the list of community levels for the menu's Levels page. Nothing from the game is downloaded.
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0get-levels.ps1" %*
