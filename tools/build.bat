@echo off
rem Builds the game on Windows into build\LittleBigRecomp.exe. Run "python tools\relift.py" first (see README).
setlocal
cd /d "%~dp0.."
call tools\win-env.bat cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl %* || exit /b 1
call tools\win-env.bat cmake --build build
exit /b %ERRORLEVEL%
