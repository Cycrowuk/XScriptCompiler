@Echo off
REM Usage: BuildData.bat [fl_gamedir] [other_gamedir] [gamemod]
REM   fl_gamedir    - X3 Farnham's Legacy folder (optional). Used for the X3FL Unofficial Patch
REM                   build, which reads from <fl_gamedir>\addon2.
REM   other_gamedir - game folder used for all the other builds (optional). If it is not given,
REM                   ONLY the X3FL Unofficial Patch is built.
REM                   X3FL base uses <other_gamedir>\addon2, X3AP uses <other_gamedir>\addon,
REM                   X3TC uses <other_gamedir>.
REM   gamemod       - name of a mod cat/dat (no extension) to layer on top of the X3FL Unofficial
REM                   Patch build (optional, needs fl_gamedir).
REM Quote paths that contain spaces.
REM Example: BuildData.bat "C:\Games\X3FL" "C:\Games\X3TC"

set FLUPARGS=
set FLARGS=
set APARGS=
set TCARGS=
set MODARGS=
if not "%~1"=="" set FLUPARGS=--gamedir "%~1\addon2"
if not "%~2"=="" (
    set FLARGS=--gamedir "%~2\addon2"
    set APARGS=--gamedir "%~2\addon"
    set TCARGS=--gamedir "%~2"
)
if not "%~3"=="" set MODARGS=--gamemod "%~3"

REM X3FL (Unofficial Patch) - also the default data file
XScriptCompiler.exe --builddata XML/x3fl_up.xml --out default_data.dat --scan_scripts %FLUPARGS% %MODARGS%
XScriptCompiler.exe --builddata XML/x3fl_up.xml --out Data/XScript_X3FL_UP.dat --scan_scripts %FLUPARGS% %MODARGS%

REM The other games are only built when the second game folder is given
if not "%~2"=="" (
    XScriptCompiler.exe --builddata XML/x3fl_base.xml --out Data/XScript_X3FL.dat --scan_scripts %FLARGS%
    XScriptCompiler.exe --builddata XML/x3ap.xml --out Data/XScript_X3AP.dat --scan_scripts %APARGS%
    XScriptCompiler.exe --builddata XML/x3tc.xml --out Data/XScript_X3TC.dat --scan_scripts %TCARGS%
)

XScriptCompiler.exe --load_data default_data.dat --exportudl
mkdir notepad++
mkdir notepad++\X3FL
move xscript.xml notepad++\X3FL\xscript.xml
move XScript_UDL.xml notepad++\X3FL\XScript_UDL.xml
del XScript_Compiler.zip
del ..\XScript_Compiler.zip
CScript zip.vbs . ..\XScript_Compiler.zip
move ..\XScript_Compiler.zip .
