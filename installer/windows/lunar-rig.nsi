; SPDX-License-Identifier: MIT
; Copyright (c) 2026 singularity098
;
; The Windows installer (owner, 2026-12-25; NSIS 3): the VST3 and the LV2 into the folders every DAW looks in, and an
; uninstaller in Windows' list of apps. Built by CI, and by hand on Windows or Linux from a finished Windows build:
;
;   makensis -DVERSION=0.1.0 -DBUILD=123 -DBIN=<build/bin> -DOUT=<setup.exe> installer/windows/lunar-rig.nsi
;
; Paths must be absolute (makensis works from this folder). Installing over an older version replaces it. /S installs silently. The user's settings,
; presets and libraries are never touched, by the uninstaller either.

Unicode true
!ifndef VERSION | BIN | OUT
  !error "Needs -DVERSION, -DBIN and -DOUT"
!endif
!ifndef BUILD
  !define BUILD 0
!endif

!define NAME "Lunar Rig"
!define PUBLISHER "Lunar Magma"
!define URL "https://github.com/singularity098/lunar-rig"
!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\Lunar Rig"

Name "${NAME}"
OutFile "${OUT}"
RequestExecutionLevel admin
!ifdef FAST ; a quick build, for trying the script
  SetCompress off
!else
  SetCompressor /SOLID lzma
!endif
ManifestDPIAware true
BrandingText "${NAME} ${VERSION}"
InstallDir "$PROGRAMFILES64\Lunar Rig" ; only the uninstaller; the plugins go where hosts look for them

VIProductVersion "${VERSION}.${BUILD}"
VIAddVersionKey "ProductName" "${NAME}"
VIAddVersionKey "CompanyName" "${PUBLISHER}"
VIAddVersionKey "FileDescription" "${NAME} installer"
VIAddVersionKey "FileVersion" "${VERSION}.${BUILD}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" "MIT License"

!include MUI2.nsh
!include LogicLib.nsh
!include Sections.nsh
!include x64.nsh
!include FileFunc.nsh

!define MUI_ICON "lunar-rig.ico"
!define MUI_UNICON "lunar-rig.ico"
!define MUI_WELCOMEFINISHPAGE_BITMAP "side.bmp"
!define MUI_UNWELCOMEFINISHPAGE_BITMAP "side.bmp"
!define MUI_ABORTWARNING

!define MUI_WELCOMEPAGE_TITLE "Lunar Rig ${VERSION}"
!define MUI_WELCOMEPAGE_TEXT "This installs Lunar Rig, a guitar rig plugin for your DAW.$\r$\n$\r$\nClose your DAW first, so that an older version of the plugin can be replaced.$\r$\n$\r$\nClick Next to continue."
!insertmacro MUI_PAGE_WELCOME
!define MUI_COMPONENTSPAGE_SMALLDESC
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_TITLE "Lunar Rig is installed"
!define MUI_FINISHPAGE_TEXT "Open your DAW, rescan its plugins if Lunar Rig isn't listed yet, and add Lunar Rig to a track.$\r$\n$\r$\nIt starts with a clean amp sound; more presets are in the preset menu, next to the logo."
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "English"

; The plugin is a DLL the DAW holds open: Windows then refuses to replace it. Try it before touching anything.
!macro WAIT_UNTIL_FREE UN
Function ${UN}WaitUntilFree ; the file on the stack
  Exch $0
  ${DoWhile} ${FileExists} "$0"
    ClearErrors
    FileOpen $1 "$0" a
    ${IfNot} ${Errors}
      FileClose $1
      ${Break}
    ${EndIf}
    MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "Lunar Rig is in use. Close your DAW, then click Retry." /SD IDCANCEL IDRETRY again
    SetErrorLevel 2
    Abort "Lunar Rig is in use: nothing was changed."
    again:
  ${Loop}
  Pop $0
FunctionEnd
!macroend
!insertmacro WAIT_UNTIL_FREE ""
!insertmacro WAIT_UNTIL_FREE "un."

!define VST3_DIR "$COMMONFILES64\VST3"
!define LV2_DIR "$COMMONFILES64\LV2"
!define VST3_DLL "${VST3_DIR}\lunar-rig.vst3\Contents\x86_64-win\lunar-rig.vst3"

!macro CHECK_FREE UN
  Push "${VST3_DLL}"
  Call ${UN}WaitUntilFree
  Push "${LV2_DIR}\lunar-rig.lv2\lunar-rig_dsp.dll"
  Call ${UN}WaitUntilFree
  Push "${LV2_DIR}\lunar-rig.lv2\lunar-rig_ui.dll"
  Call ${UN}WaitUntilFree
!macroend

Section "-Check"
  !insertmacro CHECK_FREE ""
SectionEnd

Section "VST3 plugin" SecVst3
  ; older versions' files that are gone since go too
  RMDir /r "${VST3_DIR}\lunar-rig.vst3"
  SetOutPath "${VST3_DIR}\lunar-rig.vst3"
  File /r "${BIN}\lunar-rig.vst3\*"
SectionEnd

Section /o "LV2 plugin" SecLv2 ; not ticked, or DAWs that take both would list Lunar Rig twice
  RMDir /r "${LV2_DIR}\lunar-rig.lv2"
  SetOutPath "${LV2_DIR}\lunar-rig.lv2"
  File /r "${BIN}\lunar-rig.lv2\*"
SectionEnd

Section "-Uninstaller"
  SetOutPath "$INSTDIR"
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  File "lunar-rig.ico"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayName" "${NAME}"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayIcon" "$INSTDIR\lunar-rig.ico"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "Publisher" "${PUBLISHER}"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "URLInfoAbout" "${URL}"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegStr HKLM "${UNINSTALL_KEY}" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
  WriteRegDWORD HKLM "${UNINSTALL_KEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINSTALL_KEY}" "NoRepair" 1
  StrCpy $1 0
  ${If} ${FileExists} "${VST3_DIR}\lunar-rig.vst3\*.*"
    ${GetSize} "${VST3_DIR}\lunar-rig.vst3" "/S=0K" $0 $2 $3
    IntOp $1 $1 + $0
  ${EndIf}
  ${If} ${FileExists} "${LV2_DIR}\lunar-rig.lv2\*.*"
    ${GetSize} "${LV2_DIR}\lunar-rig.lv2" "/S=0K" $0 $2 $3
    IntOp $1 $1 + $0
  ${EndIf}
  WriteRegDWORD HKLM "${UNINSTALL_KEY}" "EstimatedSize" $1
SectionEnd

!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
  !insertmacro MUI_DESCRIPTION_TEXT ${SecVst3} "For most DAWs: Reaper, Cubase, Ableton Live, FL Studio, Studio One, Bitwig..."
  !insertmacro MUI_DESCRIPTION_TEXT ${SecLv2} "For DAWs that use LV2, like Ardour. If you're not sure, the VST3 is all you need."
!insertmacro MUI_FUNCTION_DESCRIPTION_END

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_OK|MB_ICONSTOP "Lunar Rig needs 64-bit Windows." /SD IDOK
    SetErrorLevel 1
    Abort
  ${EndIf}
  SetRegView 64
  SetShellVarContext all
  ${If} ${FileExists} "${LV2_DIR}\lunar-rig.lv2\*.*" ; there from before: it's updated too
    !insertmacro SelectSection ${SecLv2}
  ${EndIf}
FunctionEnd

; at least one of the two
Function .onSelChange
  ${IfNot} ${SectionIsSelected} ${SecVst3}
  ${AndIfNot} ${SectionIsSelected} ${SecLv2}
    !insertmacro SelectSection ${SecVst3}
  ${EndIf}
FunctionEnd

Function un.onInit
  SetRegView 64
  SetShellVarContext all
FunctionEnd

Section "Uninstall"
  !insertmacro CHECK_FREE "un."
  RMDir /r "${VST3_DIR}\lunar-rig.vst3"
  RMDir /r "${LV2_DIR}\lunar-rig.lv2"
  RMDir "${LV2_DIR}" ; only if it's empty
  Delete "$INSTDIR\Uninstall.exe"
  Delete "$INSTDIR\lunar-rig.ico"
  RMDir "$INSTDIR"
  DeleteRegKey HKLM "${UNINSTALL_KEY}"
SectionEnd
