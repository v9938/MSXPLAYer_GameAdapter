@echo off
setlocal EnableExtensions EnableDelayedExpansion
set "PORT=%~1"
set "ENDING=%~2"
if "%ENDING%"=="" set "ENDING=lf"

if not "%PORT%"=="" goto port_selected

set "PORT_COUNT=0"
for /f "usebackq delims=" %%P in (`powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0find_msxplayer_ports.ps1"`) do (
    set /a PORT_COUNT+=1
    set "PORT_!PORT_COUNT!=%%P"
)

if "!PORT_COUNT!"=="0" (
    echo MSXPLAYer serial port was not found.
    exit /b 2
)

if "!PORT_COUNT!"=="1" (
    set "PORT=!PORT_1!"
    echo Using detected port: !PORT!
    goto port_selected
)

echo Multiple MSXPLAYer serial ports were found:
for /l %%I in (1,1,!PORT_COUNT!) do echo   %%I: !PORT_%%I!
:select_port
set /p "PORT_SELECTION=Select port number: "
if not defined PORT_SELECTION goto select_port
for /f "delims=0123456789" %%A in ("!PORT_SELECTION!") do goto select_port
if !PORT_SELECTION! LSS 1 goto select_port
if !PORT_SELECTION! GTR !PORT_COUNT! goto select_port
for %%I in (!PORT_SELECTION!) do set "PORT=!PORT_%%I!"

:port_selected
echo Target port: !PORT!

set "ENDING_ARG="
if /I "%ENDING%"=="cr" set "ENDING_ARG=--cr"
if /I "%ENDING%"=="crlf" set "ENDING_ARG=--crlf"
if /I "%ENDING%"=="lfcr" set "ENDING_ARG=--lfcr"

set "EXE=%~dp0ascii8_stress_test.exe"
if not exist "%EXE%" set "EXE=%~dp0x64\Release\ascii8_stress_test.exe"
if not exist "%EXE%" (
    echo Stress test executable was not found.
    exit /b 2
)
set "REPORT=ascii8_stress_%PORT%_%ENDING%.md"
set "LOG=ascii8_stress_%PORT%_%ENDING%.log"

"%EXE%" %ENDING_ARG% --stress-seconds=3600 --report=%REPORT% %PORT% > "%LOG%" 2>&1
set RESULT=%ERRORLEVEL%
echo Result: %RESULT%
echo Report: %REPORT%
echo Log: %LOG%
exit /b %RESULT%
