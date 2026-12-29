; ---------------------------------------------------------------------------
;  Mikser by Avko – Windows installer (NSIS 3)
;  Built by scripts\make-installer-windows.ps1, which stages the plugins and calls:
;    makensis /DVERSION=0.14.0 /DSTAGE=<folder with Mikser *.vst3> /DOUTFILE=<setup.exe> installers\windows\mikser.nsi
;  Installs every Mikser VST3 into C:\Program Files\Common Files\VST3 (the folder all DAWs scan),
;  removes older Fatboard / FB copies so nothing shows up twice, and registers an uninstaller.
; makensis runs inside this folder, so mikser.ico and wizard.bmp are found next to this file.
; Saved as UTF-8 WITH byte order mark: without it NSIS reads umlauts as ANSI (Ã¶ instead of ö).
; ---------------------------------------------------------------------------
Unicode true
!ifndef VERSION
  !define VERSION "0.0.0"
!endif
!ifndef STAGE
  !error "STAGE is not set (folder with the Mikser *.vst3 bundles)"
!endif
!ifndef OUTFILE
  !define OUTFILE "Mikser-Windows-Setup.exe"
!endif

!include "MUI2.nsh"
!include "x64.nsh"
!include "FileFunc.nsh"

Name "Mikser ${VERSION}"
OutFile "${OUTFILE}"
InstallDir "$PROGRAMFILES64\Mikser"
RequestExecutionLevel admin
SetCompressor /SOLID lzma
BrandingText "Mikser by Avko · mikser.app"
VIProductVersion "${VERSION}.0"
VIAddVersionKey /LANG=1033 "ProductName" "Mikser"
VIAddVersionKey /LANG=1033 "CompanyName" "Avko"
VIAddVersionKey /LANG=1033 "FileDescription" "Mikser plugins setup"
VIAddVersionKey /LANG=1033 "FileVersion" "${VERSION}"
VIAddVersionKey /LANG=1033 "LegalCopyright" "Avko"

!define UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\Mikser"
!define MUI_ABORTWARNING
!define MUI_ICON "mikser.ico"
!define MUI_UNICON "mikser.ico"
!define MUI_WELCOMEFINISHPAGE_BITMAP "wizard.bmp"
!define MUI_UNWELCOMEFINISHPAGE_BITMAP "wizard.bmp"
!define MUI_WELCOMEPAGE_TITLE "Mikser ${VERSION}"
!define MUI_WELCOMEPAGE_TEXT "$(WelcomeText)"
!define MUI_FINISHPAGE_TITLE "$(DoneTitle)"
!define MUI_FINISHPAGE_TEXT "$(DoneText)"
!define MUI_FINISHPAGE_LINK "mikser.app"
!define MUI_FINISHPAGE_LINK_LOCATION "https://mikser.app"

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "German"
!insertmacro MUI_LANGUAGE "English"

LangString WelcomeText ${LANG_GERMAN}  "Installiert alle Mikser-Plugins (VST3, 64-bit) für jede DAW auf diesem Computer.$\r$\n$\r$\nSchließe vorher FL Studio oder deine DAW und klicke dann auf Weiter."
LangString WelcomeText ${LANG_ENGLISH} "Installs every Mikser plugin (VST3, 64-bit) for every DAW on this computer.$\r$\n$\r$\nClose FL Studio or your DAW first, then click Next."
LangString DoneTitle   ${LANG_GERMAN}  "Fertig"
LangString DoneTitle   ${LANG_ENGLISH} "Done"
LangString DoneText    ${LANG_GERMAN}  "Öffne deine DAW und lass die Plugins neu suchen.$\r$\nFL Studio: Options > Manage plugins > Find installed plugins."
LangString DoneText    ${LANG_ENGLISH} "Open your DAW and rescan plugins.$\r$\nFL Studio: Options > Manage plugins > Find installed plugins."
LangString Need64      ${LANG_GERMAN}  "Mikser braucht 64-bit Windows."
LangString Need64      ${LANG_ENGLISH} "Mikser needs 64-bit Windows."

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_OK|MB_ICONSTOP "$(Need64)"
    Abort
  ${EndIf}
  SetRegView 64
FunctionEnd

!macro RemoveOld NAME
  RMDir /r "$COMMONFILES64\VST3\${NAME}.vst3"
!macroend

Section "Mikser" SecMain
  SectionIn RO
  ; older names of the same plugins (Fatboard, then FB …)
  !insertmacro RemoveOld "Scrub"
  !insertmacro RemoveOld "Scrub Pro"
  !insertmacro RemoveOld "Harun"
  !insertmacro RemoveOld "Smash"
  !insertmacro RemoveOld "Sog"
  !insertmacro RemoveOld "Samt"
  !insertmacro RemoveOld "Funke"
  !insertmacro RemoveOld "Dig"
  !insertmacro RemoveOld "Tap"
  !insertmacro RemoveOld "Platz"
  !insertmacro RemoveOld "Biss"
  !insertmacro RemoveOld "Echo"
  !insertmacro RemoveOld "Zwilling"
  !insertmacro RemoveOld "Glut"
  !insertmacro RemoveOld "Ton"
  !insertmacro RemoveOld "Mikser Paint"
  !insertmacro RemoveOld "FB Clean"
  !insertmacro RemoveOld "FB Clean Pro"
  !insertmacro RemoveOld "FB Stack"
  !insertmacro RemoveOld "FB Drum Bus"
  !insertmacro RemoveOld "FB Swell"
  !insertmacro RemoveOld "FB Smooth Comp"
  !insertmacro RemoveOld "FB Ideas"
  !insertmacro RemoveOld "FB Sampler"
  !insertmacro RemoveOld "FB Finger Drums"
  !insertmacro RemoveOld "FB Duck"
  !insertmacro RemoveOld "FB Fast Comp"
  !insertmacro RemoveOld "FB Delay"
  !insertmacro RemoveOld "FB Double"
  !insertmacro RemoveOld "FB Drive"
  !insertmacro RemoveOld "FB Tune"
  !insertmacro RemoveOld "FB De-Ess"
  !insertmacro RemoveOld "FB Reverb"
  !insertmacro RemoveOld "FB Limit"
  !insertmacro RemoveOld "FB One-Shot"

  SetOutPath "$COMMONFILES64\VST3"
  File /r "${STAGE}\*"

  SetOutPath "$INSTDIR"
  WriteUninstaller "$INSTDIR\Uninstall Mikser.exe"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayName" "Mikser Plugins"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKLM "${UNINST_KEY}" "Publisher" "Avko"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayIcon" "$INSTDIR\Uninstall Mikser.exe"
  WriteRegStr HKLM "${UNINST_KEY}" "URLInfoAbout" "https://mikser.app"
  WriteRegStr HKLM "${UNINST_KEY}" "InstallLocation" "$COMMONFILES64\VST3"
  WriteRegStr HKLM "${UNINST_KEY}" "UninstallString" '"$INSTDIR\Uninstall Mikser.exe"'
  WriteRegDWORD HKLM "${UNINST_KEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINST_KEY}" "NoRepair" 1
  ${GetSize} "$COMMONFILES64\VST3" "/M=Mikser *.vst3 /S=0K /G=1" $0 $1 $2
  IntFmt $0 "0x%08X" $0
  WriteRegDWORD HKLM "${UNINST_KEY}" "EstimatedSize" "$0"
SectionEnd

Function un.onInit
  SetRegView 64
FunctionEnd

Section "Uninstall"
  ; every "Mikser *.vst3" bundle in the VST3 folder
  FindFirst $0 $1 "$COMMONFILES64\VST3\Mikser *.vst3"
  loop:
    StrCmp $1 "" done
    RMDir /r "$COMMONFILES64\VST3\$1"
    FindNext $0 $1
    Goto loop
  done:
  FindClose $0
  DeleteRegKey HKLM "${UNINST_KEY}"
  Delete "$INSTDIR\Uninstall Mikser.exe"
  RMDir "$INSTDIR"
SectionEnd
