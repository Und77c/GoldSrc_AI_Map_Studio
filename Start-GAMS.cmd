@echo off
setlocal EnableExtensions DisableDelayedExpansion
set "GAMS_QA=%~dp0build_qa"
set "GAMS_APP=%GAMS_QA%\editor\Release\gams.exe"
rem A verified local QA build may override the standard editor preset.
rem Accept one simple directory name, never a command or an absolute path.
if not exist "%GAMS_QA%\active-editor.txt" goto selected
set "GAMS_APP="
"%SystemRoot%\System32\findstr.exe" /r "[^A-Za-z0-9_-]" "%GAMS_QA%\active-editor.txt" >nul
if errorlevel 2 goto invalid
if not errorlevel 1 goto invalid
for /f "usebackq delims=" %%D in ("%GAMS_QA%\active-editor.txt") do (
    if defined GAMS_APP goto invalid
    set "GAMS_APP=%GAMS_QA%\%%D\gams.exe"
)
if not defined GAMS_APP goto invalid
:selected
if not exist "%GAMS_APP%" goto missing
if exist "%GAMS_APP%\" goto missing
if /i "%~1"=="--print-path" (
    echo "%GAMS_APP%"
    exit /b 0
)
if not defined GAMS_QT_ROOT set "GAMS_QT_ROOT=%~dp0.deps"
set "PATH=%GAMS_QT_ROOT%\bin;%PATH%"
if /i "%~1"=="--smoke-test" goto smoke
start "" "%GAMS_APP%" %*
exit /b %errorlevel%
:smoke
"%GAMS_APP%" %*
exit /b %errorlevel%
:missing
echo Editor missing: "%GAMS_APP%" 1>&2
echo Build the msvc2022-editor Release preset or check build_qa\active-editor.txt. 1>&2
exit /b 1
:invalid
echo Invalid build_qa\active-editor.txt. Expected one QA directory name. 1>&2
exit /b 2
