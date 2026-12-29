@echo off
rem Build GTA6AutoZh.asi and run the ViceHook plugin simulator (no game needed).
setlocal
cd /d "%~dp0"
set "CMAKE=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
if not exist "%CMAKE%" set "CMAKE=cmake"
"%CMAKE%" -S . -B build -G "Visual Studio 17 2022" -A x64 || exit /b 1
"%CMAKE%" --build build --config Release || exit /b 1
if not exist "build\Release\GTA6AutoZh.asi" (
  echo Missing build\Release\GTA6AutoZh.asi
  exit /b 1
)
echo.
echo === Simulator smoke test ===
if exist "build\vhsim\vhsim.exe" (
  build\vhsim\vhsim.exe build\Release\GTA6AutoZh.asi --expect "log: [AutoZh] ViceHook plugin loaded" --expect "menu: page 1" || exit /b 1
) else (
  echo vhsim was not built; skipping simulator test.
)
echo.
echo Done: build\Release\GTA6AutoZh.asi
