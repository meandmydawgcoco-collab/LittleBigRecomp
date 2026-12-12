@echo off
rem win-env.bat <command...>: runs a command with everything the Windows build needs on PATH:
rem Visual Studio's headers and libraries, LLVM's clang-cl, CMake and Ninja.
setlocal
if defined VSCMD_VER goto tools
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" echo Visual Studio 2022 or its Build Tools ^(C++ workload^) is missing: https://visualstudio.microsoft.com/downloads/ & exit /b 1
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR echo Visual Studio's C++ tools are missing. & exit /b 1
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul
:tools
if exist "%ProgramFiles%\LLVM\bin\clang-cl.exe" set "PATH=%ProgramFiles%\LLVM\bin;%PATH%"
where clang-cl >nul 2>nul || (echo clang-cl is missing: install LLVM, https://releases.llvm.org & exit /b 1)
rem after everything else, so MSYS2's gcc is never picked over clang-cl
where cmake >nul 2>nul || set "PATH=%PATH%;C:\msys64\ucrt64\bin"
where ninja >nul 2>nul || set "PATH=%PATH%;C:\msys64\ucrt64\bin"
%*
exit /b %ERRORLEVEL%
