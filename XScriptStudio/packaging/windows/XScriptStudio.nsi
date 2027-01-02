; XScript Studio - Windows installer (NSIS 3.x, Unicode)
;
; 1. Build XScriptStudio in Release x64 (the post-build step runs windeployqt and copies config, xml, data, include and locale).
;    Optional extras you want shipped go in the same folder: XScriptCompiler.exe, ...
;    The contents of packaging\windows\tools (spktool) are installed into <install folder>\tools.
; 2. Run build-installer.bat (or makensis by hand):
;      makensis /DVERSION=1.0 /DSRCDIR=C:\path\to\x64\Release XScriptStudio.nsi
;    VERSION defaults to the one in src\Version.h when build-installer.bat is used.
;
; The whole SRCDIR folder is packed (debug files are left out), so what you test is what gets installed.

Unicode true
SetCompressor /SOLID lzma
ManifestDPIAware true

!ifndef VERSION
  !define VERSION "1.0"
!endif
!ifndef SRCDIR
  !define SRCDIR "..\..\..\x64\Release"
!endif
!ifndef OUTFILE
  !define OUTFILE "XScriptStudio-${VERSION}-setup.exe"
!endif

!define APPNAME   "XScript Studio"
!define APPEXE    "XScriptStudio.exe"
!define COMPANY   "Cycrow"
!define WEBSITE   "https://xscript.xpluginmanager.co.uk"
!define UNINSTKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\XScriptStudio"
!define PROGID    "XScriptStudio.Project"

Name "${APPNAME} ${VERSION}"
OutFile "${OUTFILE}"
InstallDir "$PROGRAMFILES64\${APPNAME}"
InstallDirRegKey HKLM "Software\${COMPANY}\${APPNAME}" "InstallDir"
RequestExecutionLevel admin
BrandingText "${APPNAME} ${VERSION}"

; VERSION must be major.minor (1.0) for this line; use /DVIVERSION=1.2.3.4 for anything else
!ifndef VIVERSION
  !define VIVERSION "${VERSION}.0.0"
!endif
VIProductVersion "${VIVERSION}"
VIAddVersionKey "ProductName" "${APPNAME}"
VIAddVersionKey "FileDescription" "${APPNAME} installer"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" "Copyright (c) 2027 ${COMPANY} (MIT licence)"

!include "MUI2.nsh"
!include "x64.nsh"
!include "FileFunc.nsh"
!include "LogicLib.nsh"

!define MUI_ABORTWARNING
!define MUI_ICON "..\..\resources\xscript.ico"
!define MUI_UNICON "..\..\resources\xscript.ico"
!define MUI_WELCOMEPAGE_TITLE "${APPNAME} ${VERSION}"
!define MUI_FINISHPAGE_RUN "$INSTDIR\${APPEXE}"
!define MUI_FINISHPAGE_LINK "${WEBSITE}"
!define MUI_FINISHPAGE_LINK_LOCATION "${WEBSITE}"

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "..\..\LICENSE"
!insertmacro MUI_PAGE_COMPONENTS
!define MUI_PAGE_CUSTOMFUNCTION_LEAVE DirLeave
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "English"

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "${APPNAME} needs a 64-bit version of Windows."
    Abort
  ${EndIf}
  SetRegView 64
  ; an older version is upgraded in place: the same folder is offered again (InstallDirRegKey)
FunctionEnd

; the uninstaller removes the whole install folder, so never install straight into a shared folder
Function DirLeave
  StrLen $0 "${APPNAME}"
  StrCpy $1 $INSTDIR "" -$0
  ${If} $1 != "${APPNAME}"
    StrCpy $INSTDIR "$INSTDIR\${APPNAME}"
  ${EndIf}
FunctionEnd

Section "${APPNAME} (required)" SecMain
  SectionIn RO
  SetRegView 64
  SetOutPath "$INSTDIR"

  ; close a running copy first: files in use cannot be replaced
  nsExec::Exec 'taskkill /F /IM "${APPEXE}"'
  Pop $0

  File /r /x "*.pdb" /x "*.ilk" /x "*.exp" /x "*.lib" /x "*.obj" /x "*.iobj" /x "*.ipdb" /x "*.log" /x "*.tlog" "${SRCDIR}\*.*"

  ; the data folders are always taken from the source tree (not only from the build folder), so files added to them
  ; after the last build - such as the data files in data\ - are in the installer too
  !macro SrcFolder name
    SetOutPath "$INSTDIR\${name}"
    File /nonfatal /r /x "extract_strings.py" "..\..\${name}\*.*"
  !macroend
  !insertmacro SrcFolder "config"
  !insertmacro SrcFolder "xml"
  !insertmacro SrcFolder "data"
  !insertmacro SrcFolder "include"
  !insertmacro SrcFolder "locale"
  SetOutPath "$INSTDIR"

  ; spktool and anything else in packaging\windows\tools goes to <install folder>\tools (where Studio looks for spktool)
  !if /FileExists "tools\*.*"
    SetOutPath "$INSTDIR\tools"
    File /r /x ".gitkeep" "tools\*.*"
    SetOutPath "$INSTDIR"
  !else
    !warning "packaging\windows\tools is empty: spktool will not be part of the installer"
  !endif

  ; the VS Code extension (packaging\*.vsix) goes to <install folder>\vscode
  !if /FileExists "..\*.vsix"
    SetOutPath "$INSTDIR\vscode"
    File "..\*.vsix"
    SetOutPath "$INSTDIR"
  !else
    !warning "No .vsix found in packaging: the VS Code extension will not be part of the installer"
  !endif

  ; the Visual C++ runtime that windeployqt leaves next to the program (if it did)
  ${If} ${FileExists} "$INSTDIR\vc_redist.x64.exe"
    DetailPrint "Installing the Visual C++ runtime..."
    ExecWait '"$INSTDIR\vc_redist.x64.exe" /install /quiet /norestart' $0
    Delete "$INSTDIR\vc_redist.x64.exe"
  ${EndIf}

  WriteRegStr HKLM "Software\${COMPANY}\${APPNAME}" "InstallDir" "$INSTDIR"
  WriteRegStr HKLM "Software\${COMPANY}\${APPNAME}" "Version" "${VERSION}"

  WriteUninstaller "$INSTDIR\uninstall.exe"
  WriteRegStr   HKLM "${UNINSTKEY}" "DisplayName" "${APPNAME}"
  WriteRegStr   HKLM "${UNINSTKEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr   HKLM "${UNINSTKEY}" "Publisher" "${COMPANY}"
  WriteRegStr   HKLM "${UNINSTKEY}" "URLInfoAbout" "${WEBSITE}"
  WriteRegStr   HKLM "${UNINSTKEY}" "HelpLink" "${WEBSITE}"
  WriteRegStr   HKLM "${UNINSTKEY}" "DisplayIcon" "$INSTDIR\${APPEXE}"
  WriteRegStr   HKLM "${UNINSTKEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr   HKLM "${UNINSTKEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegStr   HKLM "${UNINSTKEY}" "QuietUninstallString" '"$INSTDIR\uninstall.exe" /S'
  WriteRegDWORD HKLM "${UNINSTKEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINSTKEY}" "NoRepair" 1
  ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
  IntFmt $0 "0x%08X" $0
  WriteRegDWORD HKLM "${UNINSTKEY}" "EstimatedSize" "$0"
SectionEnd

Section "Start menu shortcuts" SecStart
  SetShellVarContext all
  CreateDirectory "$SMPROGRAMS\${APPNAME}"
  CreateShortcut "$SMPROGRAMS\${APPNAME}\${APPNAME}.lnk" "$INSTDIR\${APPEXE}"
  WriteINIStr "$SMPROGRAMS\${APPNAME}\XScript website.url" "InternetShortcut" "URL" "${WEBSITE}"
  CreateShortcut "$SMPROGRAMS\${APPNAME}\Uninstall ${APPNAME}.lnk" "$INSTDIR\uninstall.exe"
SectionEnd

Section /o "Desktop shortcut" SecDesktop
  SetShellVarContext all
  CreateShortcut "$DESKTOP\${APPNAME}.lnk" "$INSTDIR\${APPEXE}"
SectionEnd

Section "Open .xsproj project files with ${APPNAME}" SecAssoc
  WriteRegStr HKLM "Software\Classes\.xsproj" "" "${PROGID}"
  WriteRegStr HKLM "Software\Classes\${PROGID}" "" "XScript Studio project"
  WriteRegStr HKLM "Software\Classes\${PROGID}\DefaultIcon" "" "$INSTDIR\${APPEXE},0"
  WriteRegStr HKLM "Software\Classes\${PROGID}\shell\open\command" "" '"$INSTDIR\${APPEXE}" "%1"'
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
SectionEnd

Section /o "Install the XScript extension into VS Code" SecVsix
  ; needs the "code" command on the PATH; if it is not there the .vsix is still in the install folder (vscode)
  FindFirst $0 $1 "$INSTDIR\vscode\*.vsix"
  ${If} $1 != ""
    DetailPrint "Installing the VS Code extension $1..."
    nsExec::ExecToLog 'cmd /c code --install-extension "$INSTDIR\vscode\$1" --force'
    Pop $2
    ${If} $2 != 0
      DetailPrint "VS Code was not found ($2). Install it later with: code --install-extension $INSTDIR\vscode\$1"
    ${EndIf}
  ${EndIf}
  FindClose $0
SectionEnd

!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
  !insertmacro MUI_DESCRIPTION_TEXT ${SecMain} "The program, its configuration, the XML data and the translations."
  !insertmacro MUI_DESCRIPTION_TEXT ${SecStart} "Adds ${APPNAME} to the Start menu."
  !insertmacro MUI_DESCRIPTION_TEXT ${SecDesktop} "Adds a shortcut to the desktop."
  !insertmacro MUI_DESCRIPTION_TEXT ${SecVsix} "Installs the XScript language extension into Visual Studio Code (the .vsix is always copied to the vscode folder)."
  !insertmacro MUI_DESCRIPTION_TEXT ${SecAssoc} "Double-clicking a .xsproj file opens it in ${APPNAME}."
!insertmacro MUI_FUNCTION_DESCRIPTION_END

Section "Uninstall"
  SetRegView 64
  SetShellVarContext all
  nsExec::Exec 'taskkill /F /IM "${APPEXE}"'
  Pop $0

  Delete "$SMPROGRAMS\${APPNAME}\${APPNAME}.lnk"
  Delete "$SMPROGRAMS\${APPNAME}\XScript website.url"
  Delete "$SMPROGRAMS\${APPNAME}\Uninstall ${APPNAME}.lnk"
  RMDir "$SMPROGRAMS\${APPNAME}"
  Delete "$DESKTOP\${APPNAME}.lnk"

  ; only remove the file association if it is still ours
  ReadRegStr $0 HKLM "Software\Classes\.xsproj" ""
  ${If} $0 == "${PROGID}"
    DeleteRegKey HKLM "Software\Classes\.xsproj"
  ${EndIf}
  DeleteRegKey HKLM "Software\Classes\${PROGID}"
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'

  DeleteRegKey HKLM "${UNINSTKEY}"
  DeleteRegKey HKLM "Software\${COMPANY}\${APPNAME}"
  DeleteRegKey /ifempty HKLM "Software\${COMPANY}"

  ; the user's settings and projects are not in the install folder and are left alone
  Delete "$INSTDIR\uninstall.exe"
  RMDir /r "$INSTDIR"
SectionEnd
