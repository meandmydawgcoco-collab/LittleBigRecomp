@echo off
rem Makes the download, build\LittleBigPlanet-OneClick-Windows.zip: the two one-click programs and the scripts they run.
cd /d "%~dp0.."
set "OUT=build\oneclick"
if exist "%OUT%" rmdir /s /q "%OUT%"
mkdir "%OUT%\zip" || exit /b 1
call tools\win-env.bat llvm-rc /fo "%OUT%\icon.res" src\launcher\launcher.rc || exit /b 1
call tools\win-env.bat clang-cl /nologo /O1 /MT /W3 /Brepro src\launcher\oneclick.c /Fo"%OUT%\oneclick.obj" /Fe"%OUT%\zip\Build LittleBigPlanet.exe" /link /Brepro "%OUT%\icon.res" || exit /b 1
copy /y "%OUT%\zip\Build LittleBigPlanet.exe" "%OUT%\zip\Get Community Levels.exe" >nul
copy /y oneclick\build-lbp.ps1 "%OUT%\zip" >nul
copy /y oneclick\get-levels.ps1 "%OUT%\zip" >nul
powershell -NoProfile -Command "Compress-Archive -Path '%OUT%\zip\*' -DestinationPath 'build\LittleBigPlanet-OneClick-Windows.zip' -Force"
dir /b "%OUT%\zip"
