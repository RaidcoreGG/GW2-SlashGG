@echo off

IF "%~1"=="" (
    ECHO Error: Output directory was not specified.
    ECHO Usage: branch.bat ^<output-directory^>
    EXIT /B 1
)

SET "OUT_DIR=%~1"
if not exist "%OUT_DIR%" mkdir "%OUT_DIR%"

FOR /F "delims=" %%B IN ('git branch --show-current') DO SET "BRANCH_NAME=%%B"

(
    ECHO #pragma once
    ECHO #define BRANCH_NAME "%BRANCH_NAME%"
) > "%OUT_DIR%\Branch.h"
