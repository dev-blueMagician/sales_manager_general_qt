@echo off
rem Starts the development build on a data folder of its own, so real data is never touched.
rem   tools\run-dev.cmd              uses %USERPROFILE%\SalesManager-dev
rem   tools\run-dev.cmd C:\try\shop  uses the folder given
setlocal
set "ROOT=%~dp0.."
set "PATH=C:\Qt\Tools\mingw730_64\bin;C:\Qt\5.12.12\mingw73_64\bin;%PATH%"
if "%~1"=="" (set "SALES_MANAGER_DATA_DIR=%USERPROFILE%\SalesManager-dev") else (set "SALES_MANAGER_DATA_DIR=%~1")
if not exist "%ROOT%\build\bin\SalesManager.exe" (
    echo Build the program first: build\bin\SalesManager.exe is missing.
    exit /b 1
)
echo Data folder: %SALES_MANAGER_DATA_DIR%
start "" "%ROOT%\build\bin\SalesManager.exe"
