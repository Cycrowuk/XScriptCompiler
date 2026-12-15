@Echo off
REM Usage: BuildData.bat [gamedir] [gamemod]
REM   gamedir - game installation folder (optional). Game text and ware files are read
REM             from its cat/dat archives. Quote it if the path has spaces.
REM             X3FL builds use <gamedir>\addon2, X3AP uses <gamedir>\addon, X3TC uses <gamedir>.
REM   gamemod - name of a mod cat/dat (no extension) to layer on top (optional, needs gamedir).
REM             Only applied to the X3FL builds.
REM Example: BuildData.bat "C:\Games\X3 Farnham's Legacy" MyMod

set FLARGS=
set APARGS=
set TCARGS=
set MODARGS=
if not "%~1"=="" (
    set FLARGS=--gamedir "%~1\addon2"
    set APARGS=--gamedir "%~1\addon"
    set TCARGS=--gamedir "%~1"
)
if not "%~2"=="" set MODARGS=--gamemod "%~2"

REM X3FL (Unofficial Patch) - also the default data file
XScriptCompiler.exe --builddata XML/x3fl_up.xml --out default_data.dat %FLARGS% %MODARGS%
XScriptCompiler.exe --builddata XML/x3fl_up.xml --out Data/XScript_X3FL_UP.dat %FLARGS% %MODARGS%
REM X3FL base
XScriptCompiler.exe --builddata XML/x3fl_base.xml --out Data/XScript_X3FL.dat %FLARGS% %MODARGS%
REM X3 Albion Prelude
XScriptCompiler.exe --builddata XML/x3ap.xml --out Data/XScript_X3AP.dat %APARGS%
REM X3 Terran Conflict
XScriptCompiler.exe --builddata XML/x3tc.xml --out Data/XScript_X3TC.dat %TCARGS%

XScriptCompiler.exe --load_data default_data.dat --exportudl
mkdir notepad++
mkdir notepad++\X3FL
move xscript.xml notepad++\X3FL\xscript.xml
move XScript_UDL.xml notepad++\X3FL\XScript_UDL.xml
del XScript_Compiler.zip
del ..\XScript_Compiler.zip
CScript zip.vbs . ..\XScript_Compiler.zip
move ..\XScript_Compiler.zip .
