@echo off
setlocal
if not defined GAMS_QT_ROOT set "GAMS_QT_ROOT=%~dp0.deps"
set "PATH=%GAMS_QT_ROOT%\bin;%PATH%"
set "GAMS_APP=%~dp0build_qa\editor\Release\gams.exe"
for %%F in ("%~dp0build_qa\jack-workspace\Release\gams.exe" "%~dp0build_release\Release\gams.exe" "%~dp0build_qa\editor-mcp\Release\gams.exe" "%~dp0build_release\editor-preview\Release\gams.exe") do if exist "%%~fF" (
  set "GAMS_CANDIDATE=%%~fF"
  for /f %%I in ('powershell -NoProfile -Command "if (!(Test-Path -LiteralPath $env:GAMS_APP) -or (Get-Item -LiteralPath $env:GAMS_CANDIDATE).LastWriteTimeUtc -gt (Get-Item -LiteralPath $env:GAMS_APP).LastWriteTimeUtc) { 1 }"') do if "%%I"=="1" set "GAMS_APP=%%~fF"
)
if not exist "%GAMS_APP%" (
  echo Build the msvc2022-editor Release preset first. See README.md.
  exit /b 1
)
start "" "%GAMS_APP%" %*
