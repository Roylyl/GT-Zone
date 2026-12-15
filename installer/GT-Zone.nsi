Unicode true
!include "MUI2.nsh"
!include "x64.nsh"
!include "LogicLib.nsh"
!addplugindir /x86-unicode "${PLUGIN_DIR}"

!define APP "GT-Zone"
!define UNINSTALLER "Uninstall GT-Zone.exe"
!define APP_ICON "..\src\GT-Zone.ico"
Name "${APP}"
Caption "$(GTSetupTitle)"
UninstallCaption "$(GTUninstallTitle)"
OutFile "${SETUP_FILE}"
SetCompressor /SOLID lzma
ShowInstDetails nevershow
ShowUninstDetails nevershow
BrandingText "GT-Zone ${VERSION}"
VIProductVersion "${VERSION}.0"

!ifdef SMOKE_ROOT
  ; Test builds never request elevation or write to a real shell folder.
  RequestExecutionLevel user
  !define ARP "Software\GT-Zone.InstallTest\${SMOKE_ID}"
  !define CONTEXT current
  !define DESKTOP_DIR "${SMOKE_ROOT}\Desktop"
  !define MENU_DIR "${SMOKE_ROOT}\Start"
  InstallDir "${SMOKE_ROOT}\app"
!else
  RequestExecutionLevel admin
  !define ARP "Software\Microsoft\Windows\CurrentVersion\Uninstall\GT-Zone"
  !define CONTEXT all
  !define DESKTOP_DIR "$DESKTOP"
  !define MENU_DIR "$SMPROGRAMS"
  InstallDir "$PROGRAMFILES64\GT-Zone"
  InstallDirRegKey HKLM "${ARP}" "InstallLocation"
!endif

!define MUI_ICON "${APP_ICON}"
!define MUI_UNICON "${APP_ICON}"
!define MUI_WELCOMEFINISHPAGE_BITMAP "${ART_DIR}\Wizard.bmp"
!define MUI_UNWELCOMEFINISHPAGE_BITMAP "${ART_DIR}\Wizard.bmp"
!define MUI_HEADERIMAGE
!define MUI_HEADERIMAGE_RIGHT
!define MUI_HEADERIMAGE_BITMAP "${ART_DIR}\Header.bmp"
!define MUI_HEADERIMAGE_UNBITMAP "${ART_DIR}\Header.bmp"
!define MUI_ABORTWARNING
!define MUI_WELCOMEPAGE_TITLE "$(GTWelcomeTitle)"
!define MUI_WELCOMEPAGE_TEXT "GT-Zone ${VERSION}  ·  Windows 11 x64$\r$\n$\r$\n$(GTWelcomeText)"
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES

; MUI2 provides two finish-page actions. Use the first (checked) for the
; shortcut and the second (opt-in) for launching as the desktop user.
!define MUI_FINISHPAGE_TITLE "$(GTFinishTitle)"
!define MUI_FINISHPAGE_TEXT "$(GTFinishText)"
!define MUI_FINISHPAGE_RUN
!define MUI_FINISHPAGE_RUN_TEXT "$(GTDesktopLink)"
!define MUI_FINISHPAGE_RUN_FUNCTION CreateDesktopLink
!define MUI_FINISHPAGE_SHOWREADME
!define MUI_FINISHPAGE_SHOWREADME_TEXT "$(GTLaunch)"
!define MUI_FINISHPAGE_SHOWREADME_NOTCHECKED
!define MUI_FINISHPAGE_SHOWREADME_FUNCTION StartGTZone
!insertmacro MUI_PAGE_FINISH
!define MUI_UNCONFIRMPAGE_TEXT_TOP "$(GTUninstallText)"
!define MUI_UNCONFIRMPAGE_TEXT_LOCATION "$(GTInstallLocation)"
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!define MUI_FINISHPAGE_TITLE "$(GTRemovedTitle)"
!define MUI_FINISHPAGE_TEXT "$(GTRemovedText)"
!insertmacro MUI_UNPAGE_FINISH
!include "Language.nsh"

Function .onInit
  !insertmacro GTUseSystemLanguage
  ${IfNot} ${RunningX64}
    MessageBox MB_OK|MB_ICONSTOP "$(GTRequiresX64)" /SD IDOK
    Abort
  ${EndIf}
  SetRegView 64
  SetShellVarContext ${CONTEXT}
FunctionEnd

Function un.onInit
  !insertmacro GTUseSystemLanguage
  SetRegView 64
  SetShellVarContext ${CONTEXT}
FunctionEnd

!macro CheckClosed
!ifndef SMOKE_ROOT
  checkRunning:
    FindWindow $0 "GT-Zone.Console"
    StrCmp $0 0 closed
    MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "$(GTStillRunning)" /SD IDCANCEL IDRETRY checkRunning
    SetErrorLevel 2
    Abort
  closed:
!endif
!macroend

Function CreateDesktopLink
  SetOutPath "$INSTDIR"
  ClearErrors
  CreateShortcut "${DESKTOP_DIR}\GT-Zone.lnk" "$INSTDIR\GT-Zone.exe" "" "$INSTDIR\GT-Zone.exe" 0
  IfErrors 0 +2
    MessageBox MB_OK|MB_ICONEXCLAMATION "$(GTShortcutError)" /SD IDOK
FunctionEnd

Function StartGTZone
  ; Launch through the user's shell so the desktop app doesn't inherit UAC.
  Push "$INSTDIR\GT-Zone.exe"
  Push "open"
  Push ""
  StdUtils::ExecShellAsUser
  Pop $0
FunctionEnd

Section "GT-Zone" Main
  !insertmacro CheckClosed
  SetOutPath "$INSTDIR"
  !ifdef SMOKE_ROOT
    CreateDirectory "${DESKTOP_DIR}"
    CreateDirectory "${MENU_DIR}"
  !endif
  File "/oname=GT-Zone.exe" "${APP_FILE}"
  File "/oname=Microsoft.WindowsAppRuntime.Bootstrap.dll" "${BOOTSTRAP_FILE}"
  File "..\LICENSES\WindowsAppSDK.txt"
  File "..\LICENSE"
  File "..\LICENSES\RayNeo-SDK-MIT.txt"
  File "..\LICENSES\Screen-XREAL-1S-MIT.txt"
  ClearErrors
  WriteUninstaller "$INSTDIR\${UNINSTALLER}"
  IfErrors failed
  WriteRegStr SHCTX "${ARP}" "DisplayName" "GT-Zone"
  WriteRegStr SHCTX "${ARP}" "DisplayVersion" "${VERSION}"
  WriteRegStr SHCTX "${ARP}" "DisplayIcon" "$INSTDIR\GT-Zone.exe,0"
  WriteRegStr SHCTX "${ARP}" "InstallLocation" "$INSTDIR"
  WriteRegStr SHCTX "${ARP}" "UninstallString" '"$INSTDIR\${UNINSTALLER}"'
  WriteRegStr SHCTX "${ARP}" "QuietUninstallString" '"$INSTDIR\${UNINSTALLER}" /S'
  WriteRegDWORD SHCTX "${ARP}" "NoModify" 1
  WriteRegDWORD SHCTX "${ARP}" "NoRepair" 1
  IfErrors failed
  CreateShortcut "${MENU_DIR}\GT-Zone.lnk" "$INSTDIR\GT-Zone.exe" "" "$INSTDIR\GT-Zone.exe" 0
  Goto done
  failed:
    SetErrorLevel 3
    Abort "$(GTInstallError)"
  done:
SectionEnd

Section "Uninstall"
  !insertmacro CheckClosed
  SetOutPath "$TEMP"
  ClearErrors
  Delete "$INSTDIR\GT-Zone.exe"
  IfErrors 0 +3
    SetErrorLevel 4
    Abort "$(GTUninstallError)"
  Delete "$INSTDIR\Microsoft.WindowsAppRuntime.Bootstrap.dll"
  Delete "$INSTDIR\WindowsAppSDK.txt"
  Delete "$INSTDIR\LICENSE"
  Delete "$INSTDIR\RayNeo-SDK-MIT.txt"
  Delete "$INSTDIR\Screen-XREAL-1S-MIT.txt"
  ReadRegStr $0 SHCTX "${ARP}" "InstallLocation"
  StrCmp $0 "$INSTDIR" 0 skipLinks
    Delete "${MENU_DIR}\GT-Zone.lnk"
    Delete "${DESKTOP_DIR}\GT-Zone.lnk"
    DeleteRegKey SHCTX "${ARP}"
  skipLinks:
  Delete "$INSTDIR\${UNINSTALLER}"
  RMDir "$INSTDIR"
SectionEnd
