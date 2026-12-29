@echo off
rem Build GTA6AutoZhTool.exe (needs .NET Framework 4.x csc, present on all Windows 10/11)
setlocal
cd /d "%~dp0"
if not exist pack\manifest.json if exist ..\pack\manifest.json (
  xcopy /E /I /Y ..\pack pack >nul
)
set "CSC=C:\Windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
if not exist "%CSC%" set "CSC=C:\Windows\Microsoft.NET\Framework\v4.0.30319\csc.exe"
"%CSC%" -nologo -codepage:65001 -optimize+ -target:winexe -out:GTA6AutoZhTool.exe ^
  -r:System.dll -r:System.Core.dll -r:System.Drawing.dll -r:System.Windows.Forms.dll -r:System.Web.Extensions.dll ^
  GTA6AutoZhTool.cs || exit /b 1
if not exist pack\manifest.json (
  echo [ERROR] pack\manifest.json missing. Copy pack from gta6-auto-zh repo first.
  exit /b 1
)
echo Built: %CD%\GTA6AutoZhTool.exe
