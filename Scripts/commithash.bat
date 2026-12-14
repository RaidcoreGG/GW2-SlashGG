@echo off

IF "%~1"=="" (
    ECHO Error: Output directory was not specified.
    ECHO Usage: commit_hash.bat ^<output-directory^>
    EXIT /B 1
)

SET "OUT_DIR=%~1"
if not exist "%OUT_DIR%" mkdir "%OUT_DIR%"

FOR /F "delims=" %%H IN ('git rev-parse HEAD') DO SET "COMMIT_HASH=%%H"
FOR /F "delims=" %%H IN ('git rev-parse --short HEAD') DO SET "COMMIT_HASH_SHORT=%%H"

(
    ECHO #pragma once
    ECHO #define COMMIT_HASH "%COMMIT_HASH%"
    ECHO #define COMMIT_HASH_SHORT "%COMMIT_HASH_SHORT%"
) > "%OUT_DIR%\CommitHash.h"
