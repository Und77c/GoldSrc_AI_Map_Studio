@echo off
cd /d "%~dp0"
if exist "viewport-demo\project.gams" (
    start "" "%~dp0gams-viewport-test.exe" --lab-demo
) else (
    start "" "%~dp0gams-viewport-test.exe"
)
