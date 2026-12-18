@echo off
rem Builds the game on Windows into build\LittleBigRecomp.exe. Run "python tools\relift.py" first (see README).
setlocal
cd /d "%~dp0.."
rem A build folder set up with another compiler (a plain "cmake" finds clang.exe) keeps it: start that one over.
if not exist build\CMakeCache.txt goto configure
findstr /i /r /c:"^CMAKE_C_COMPILER:.*clang-cl" build\CMakeCache.txt >nul || goto reset
rem the icon is compiled with LLVM's llvm-rc: Windows' rc.exe fails on some PCs with "RC1107: invalid usage" (#8)
findstr /i /r /c:"^CMAKE_RC_COMPILER:.*llvm-rc" build\CMakeCache.txt >nul && goto configure
:reset
echo The build folder was set up with another compiler: starting it over.
del /q build\CMakeCache.txt
if exist build\CMakeFiles rmdir /s /q build\CMakeFiles
:configure
call tools\win-env.bat cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl -DCMAKE_RC_COMPILER=llvm-rc %* || exit /b 1
call tools\win-env.bat cmake --build build
exit /b %ERRORLEVEL%
