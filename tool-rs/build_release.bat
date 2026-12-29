@echo off
rem 构建 GTA6 Auto-ZH 启动前汉化工具（Rust 版，需要 Rust 工具链与 MSVC 链接器）
setlocal
cd /d "%~dp0"
if not exist pack\manifest.json if exist ..\pack\manifest.json (
  xcopy /E /I /Y ..\pack pack >nul
)
cargo build --release || exit /b 1
if not exist target\release\gta6-auto-zh-tool.exe (
  echo [ERROR] target\release\gta6-auto-zh-tool.exe missing
  exit /b 1
)
echo Built: %CD%\target\release\gta6-auto-zh-tool.exe
