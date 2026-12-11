@echo off
rem Build the native command line tool with the MSVC toolchain that ships with
rem Visual Studio, using the Clang compiler in the same install.
setlocal
where clang++ >nul 2>&1 && (set CLANG=clang++) || goto :vs

:vs
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath`) do set VSPATH=%%i
if not defined VSPATH (
  echo Cannot find Visual Studio. Install the C++ workload or use build.sh.
  exit /b 1
)
if "%CLANG%"=="" set CLANG=%VSPATH%\VC\Tools\Llvm\x64\bin\clang++.exe

if not exist "%VSPATH%\VC\Auxiliary\Build\vcvars64.bat" (
  echo vcvars64.bat not found in %VSPATH%.
  exit /b 1
)
call "%VSPATH%\VC\Auxiliary\Build\vcvars64.bat" >nul

if not exist build mkdir build
"%CLANG%" -std=c++17 -O2 -o build\wallcheck.exe cli\main.cpp core\wallcheck.cpp
if errorlevel 1 exit /b 1
"%CLANG%" -std=c++17 -O2 -o build\test_core.exe tests\test_core.cpp core\wallcheck.cpp
if errorlevel 1 exit /b 1
echo Built build\wallcheck.exe and build\test_core.exe
