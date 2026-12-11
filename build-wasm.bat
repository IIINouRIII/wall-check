@echo off
rem Build the web page core: C++ -> wasm32, no emscripten and no libc.
setlocal
set CLANG=
where clang++ >nul 2>&1 && set CLANG=clang++
if "%CLANG%"=="" (
  for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath`) do set VSPATH=%%i
  if not defined VSPATH (
    echo Cannot find clang or Visual Studio.
    exit /b 1
  )
  set CLANG=%VSPATH%\VC\Tools\Llvm\x64\bin\clang++.exe
)
if not exist docs mkdir docs
"%CLANG%" --target=wasm32 -std=c++17 -O2 -ffreestanding -fno-exceptions -fno-rtti -nostdlib ^
  -Wl,--no-entry -Wl,--export-all -Wl,--export-memory -Wl,--allow-undefined ^
  -o docs\wallcheck.wasm core\wallcheck.cpp
if errorlevel 1 exit /b 1
echo Built docs\wallcheck.wasm
