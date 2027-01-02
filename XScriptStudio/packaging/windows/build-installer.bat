@echo off
rem Builds XScriptStudio-<version>-setup.exe with NSIS (makensis must be on the PATH, or set NSIS_DIR).
rem   build-installer.bat [folder with the Release build]
rem The version is read from src\Version.h.
setlocal
set "HERE=%~dp0"
set "SRC=%~1"
if "%SRC%"=="" set "SRC=%HERE%..\..\..\x64\Release"
if not exist "%SRC%\XScriptStudio.exe" (
  echo XScriptStudio.exe was not found in "%SRC%". Build the Release x64 configuration first, or pass the folder as the first argument.
  exit /b 1
)
set "VER="
for /f "tokens=3" %%v in ('findstr /c:"XSTUDIO_VERSION" "%HERE%..\..\src\Version.h"') do set "VER=%%~v"
if "%VER%"=="" set "VER=1.0"
set "MAKENSIS=makensis"
if defined NSIS_DIR set "MAKENSIS=%NSIS_DIR%\makensis.exe"
pushd "%HERE%"
"%MAKENSIS%" /DVERSION=%VER% /DSRCDIR="%SRC%" XScriptStudio.nsi
set "RC=%ERRORLEVEL%"
popd
exit /b %RC%
