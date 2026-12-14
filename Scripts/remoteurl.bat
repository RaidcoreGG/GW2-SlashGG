@echo off

IF "%~1"=="" (
    ECHO Error: Output directory was not specified.
    ECHO Usage: remote.bat ^<output-directory^>
    EXIT /B 1
)

SET "OUT_DIR=%~1"
if not exist "%OUT_DIR%" mkdir "%OUT_DIR%"

FOR /F "delims=" %%U IN ('git config --get remote.origin.url') DO SET "REMOTE_URL=%%U"

SETLOCAL EnableDelayedExpansion

SET "REMOTE_URL=!REMOTE_URL:.git=!"

(
    ECHO #pragma once
    ECHO #define REMOTE_URL "!REMOTE_URL!"
) > "%OUT_DIR%\Remote.h"

ENDLOCAL
