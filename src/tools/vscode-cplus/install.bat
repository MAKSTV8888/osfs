@echo off
cd /d "%~dp0"

echo [1/5] Copying server binaries...
if not exist server mkdir server
:: Используем %~dp0, чтобы брать файлы из текущей папки компиляции
copy /Y "%~dp0oslsp.exe" server\ >nul
copy /Y "%~dp0oscc.exe" server\ >nul

echo [2/5] Compiling TypeScript...
call npx tsc

echo [3/5] Packaging extension...
call npx @vscode/vsce package --allow-missing-repository --skip-license 2>nul

echo [4/5] Installing extension...
call "%LOCALAPPDATA%\Programs\Microsoft VS Code\bin\code.cmd" --install-extension cplus-lang-0.0.1.vsix --force

echo [5/5] Done. Restart VS Code to apply changes.
cmd /k
