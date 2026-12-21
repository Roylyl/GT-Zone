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
  !define HELPER_PARENT "${SMOKE_ROOT}"
  InstallDir "${SMOKE_ROOT}\app"
!else
  RequestExecutionLevel admin
  !define ARP "Software\Microsoft\Windows\CurrentVersion\Uninstall\GT-Zone"
  !define CONTEXT all
  !define DESKTOP_DIR "$DESKTOP"
  !define MENU_DIR "$SMPROGRAMS"
  !define HELPER_PARENT "$PROGRAMFILES64"
  InstallDir "$PROGRAMFILES64\GT-Zone"
  InstallDirRegKey HKLM "${ARP}" "InstallLocation"
!endif
!define HELPER_DIR "${HELPER_PARENT}\GT-Zone Driver Helper"
!define HELPER_EXE "${HELPER_DIR}\GTZoneDriver.exe"
!define DRIVER_PACKAGE "${HELPER_DIR}\GT-Tool-Package.exe"
Var HelperState
Var DriverResult
Var DriverAttempted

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

; The service runs outside the user-selectable app directory. A first install
; must create its own child of Program Files and inherit that directory's ACL.
; Reject a pre-existing, unregistered folder and never follow a reparse point.
!macro CheckHelperEntry path expected failure
  System::Call 'kernel32::GetFileAttributesW(w "${path}") i .r0'
  IntOp $0 $0 & 0x410 ; FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY
  ; IntOp emits decimal, while callers use hex masks. Compare numerically.
  IntCmp $0 ${expected} 0 ${failure} ${failure}
!macroend

; Replace directory entries, never write through an existing hard link.
!macro StageProtectedFile source name failure
  StrCpy $4 ""
  ClearErrors
  GetTempFileName $4 "${HELPER_DIR}"
  IfErrors ${failure}
  File "/oname=$4" "${source}"
  IfErrors ${failure}
  System::Call 'kernel32::MoveFileExW(w r4, w "${HELPER_DIR}\${name}", i 9) i .r0'
  StrCmp $0 0 ${failure}
  StrCpy $4 ""
  !insertmacro CheckHelperEntry "${HELPER_DIR}\${name}" 0 ${failure}
!macroend

!macro CleanDriverPackage
  ${If} ${FileExists} "${DRIVER_PACKAGE}"
    Delete "${DRIVER_PACKAGE}"
  ${EndIf}
!macroend

; Test builds exercise the same decision paths without running a helper.
!macro DriverCommand command testResult
  ClearErrors
  !ifdef SMOKE_ROOT
    ReadEnvStr $DriverResult "GTZONE_TEST_${testResult}"
    ${If} $DriverResult == ""
      StrCpy $DriverResult 0
    ${EndIf}
  !else
    ExecWait '"${HELPER_EXE}" --${command}' $DriverResult
    ${If} ${Errors}
      StrCpy $DriverResult 5
    ${EndIf}
  !endif
  ClearErrors
!macroend

Function EnsureDriver
  checkDriver:
    !insertmacro DriverCommand ensure-driver ENSURE_DRIVER
    ${If} $DriverResult == 20
      ; The elevated helper obtains the signed installer from Parsec.
      ; Do not embed the vendor binaries or request elevation a second time.
      !ifdef SMOKE_ROOT
        ; Mimic only the cache entry, never download or run a driver here.
        FileOpen $0 "${DRIVER_PACKAGE}" w
        IfErrors cacheFailed
        FileWrite $0 "GT-Zone isolated setup test"
        FileClose $0
      !endif
      StrCpy $DriverAttempted 1
      !insertmacro DriverCommand install-driver INSTALL_DRIVER
    ${EndIf}
    ${If} $DriverResult == 22
      MessageBox MB_OK|MB_ICONINFORMATION "$(GTDriverReboot)" /SD IDOK
      IfSilent 0 +2
        SetErrorLevel 3010
      StrCpy $DriverResult 0
    ${ElseIf} $DriverResult == 21
      MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "$(GTDriverIncompatible)" /SD IDCANCEL IDRETRY checkDriver
    ${ElseIf} $DriverResult == 23
      MessageBox MB_RETRYCANCEL|MB_ICONSTOP "$(GTDriverSignatureError)" /SD IDCANCEL IDRETRY checkDriver
    ${ElseIf} $DriverResult == 25
      MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "$(GTDriverInstallBusy)" /SD IDCANCEL IDRETRY checkDriver
    ${ElseIf} $DriverResult == 26
      MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "$(GTDriverNoResponse)" /SD IDCANCEL IDRETRY checkDriver
    ${ElseIf} $DriverResult == 28
      MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "$(GTDriverDownloadError)" /SD IDCANCEL IDRETRY checkDriver
    ${ElseIf} $DriverResult != 0
      MessageBox MB_RETRYCANCEL|MB_ICONSTOP "$(GTDriverInstallError)" /SD IDCANCEL IDRETRY checkDriver
    ${EndIf}
    Return
  !ifdef SMOKE_ROOT
  cacheFailed:
    StrCpy $DriverResult 5
  !endif
FunctionEnd

Function InstallHelper
  ; Only roll back components we created. Upgrades keep the existing
  ; service and ownership record even if driver setup is cancelled.
  StrCpy $HelperState "existing"
  !insertmacro CheckHelperEntry "${HELPER_PARENT}" 0x10 helperFailed
  ReadRegStr $1 SHCTX "${ARP}" "DriverHelper"
  ${If} $1 == ""
    System::Call 'kernel32::CreateDirectoryW(w "${HELPER_DIR}", p 0) i .r0'
    StrCmp $0 0 helperFailed
    StrCpy $HelperState "new"
  ${ElseIf} $1 != "${HELPER_EXE}"
    Goto helperFailed
  ${EndIf}
  !insertmacro CheckHelperEntry "${HELPER_DIR}" 0x10 helperFailed
  ${If} ${FileExists} "${HELPER_EXE}"
    !insertmacro CheckHelperEntry "${HELPER_EXE}" 0 helperFailed
  ${EndIf}
  SetOutPath "${HELPER_DIR}"
  !insertmacro StageProtectedFile "${HELPER_FILE}" "GTZoneDriver.exe" stageFailed
  ${If} $HelperState == "new"
    ; Ensure the uninstall record is writable before creating a service.
    ClearErrors
    WriteRegStr SHCTX "${ARP}" "DriverHelper" "${HELPER_EXE}"
    IfErrors helperFailed
    StrCpy $HelperState "registered"
  ${EndIf}
  !ifndef SMOKE_ROOT
    ClearErrors
    ExecWait '"${HELPER_EXE}" --install' $1
    IfErrors helperFailed
    StrCmp $1 0 0 helperFailed
  !endif
  Call EnsureDriver
  StrCmp $DriverResult 0 ready
  Call RollbackHelper
  ready:
    Return
  stageFailed:
    StrCmp $4 "" +2
      Delete "$4"
  helperFailed:
    StrCpy $DriverResult 5
    MessageBox MB_OK|MB_ICONSTOP "$(GTHelperError)" /SD IDOK
    Call RollbackHelper
FunctionEnd

Function RollbackHelper
  ; Keep the original error for unattended installs. Upgrades retain their
  ; existing service and device even when setup is cancelled or interrupted.
  StrCpy $5 $DriverResult
  ${If} $HelperState == "registered"
    ${If} $DriverAttempted == 1
      undoDriver:
        !insertmacro DriverCommand remove-driver REMOVE_DRIVER
        ${If} $DriverResult != 0
        ${AndIf} $DriverResult != 22
        ${AndIf} $DriverResult != 24
          MessageBox MB_RETRYCANCEL|MB_ICONSTOP "$(GTDriverRemoveError)" /SD IDCANCEL IDRETRY undoDriver
          Goto rollbackFailed
        ${EndIf}
    ${EndIf}
    !ifndef SMOKE_ROOT
      ClearErrors
      ExecWait '"${HELPER_EXE}" --uninstall' $1
      IfErrors rollbackFailed
      StrCmp $1 0 0 rollbackFailed
    !endif
    DeleteRegValue SHCTX "${ARP}" "DriverHelper"
    DeleteRegKey /ifempty SHCTX "${ARP}"
  ${EndIf}
  SetOutPath "$TEMP"
  ${If} $HelperState != "existing"
    !insertmacro CleanDriverPackage
    Delete "${HELPER_EXE}"
    RMDir "${HELPER_DIR}"
  ${EndIf}
  SetErrorLevel $5
  Abort
  rollbackFailed:
    !insertmacro CleanDriverPackage
    MessageBox MB_OK|MB_ICONSTOP "$(GTUnHelperError)" /SD IDOK
    SetErrorLevel 5
    Abort
FunctionEnd

Function un.RemoveDriver
  remove:
    !insertmacro DriverCommand remove-driver REMOVE_DRIVER
    ${If} $DriverResult == 25
      MessageBox MB_ABORTRETRYIGNORE|MB_ICONEXCLAMATION|MB_DEFBUTTON2 "$(GTDriverBusy)" /SD IDIGNORE IDRETRY remove IDIGNORE keep
      Goto failed
    ${ElseIf} $DriverResult == 24
      MessageBox MB_OK|MB_ICONINFORMATION "$(GTDriverChanged)" /SD IDOK
    ${ElseIf} $DriverResult == 22
      MessageBox MB_OK|MB_ICONINFORMATION "$(GTDriverReboot)" /SD IDOK
      IfSilent 0 +2
        SetErrorLevel 3010
    ${ElseIf} $DriverResult != 0
      MessageBox MB_RETRYCANCEL|MB_ICONSTOP "$(GTDriverRemoveError)" /SD IDCANCEL IDRETRY remove
      Goto failed
    ${EndIf}
    Return
  keep:
    !insertmacro DriverCommand keep-driver KEEP_DRIVER
    StrCmp $DriverResult 0 0 +2
      Return
    MessageBox MB_RETRYCANCEL|MB_ICONSTOP "$(GTDriverKeepError)" /SD IDCANCEL IDRETRY keep
  failed:
    ; Leave the app and uninstall entry functional for another attempt.
    !ifndef SMOKE_ROOT
      ClearErrors
      ExecWait '"${HELPER_EXE}" --install' $1
      IfErrors 0 +2
        StrCpy $1 5
      ${If} $1 != 0
        MessageBox MB_OK|MB_ICONSTOP "$(GTHelperError)" /SD IDOK
      ${EndIf}
    !endif
    SetErrorLevel $DriverResult
    Abort
FunctionEnd

Function un.RemoveHelper
  ReadRegStr $1 SHCTX "${ARP}" "DriverHelper"
  StrCmp $1 "" done
  StrCmp $1 "${HELPER_EXE}" 0 helperFailed
  !insertmacro CheckHelperEntry "${HELPER_PARENT}" 0x10 helperFailed
  !insertmacro CheckHelperEntry "${HELPER_DIR}" 0x10 helperFailed
  !insertmacro CheckHelperEntry "${HELPER_EXE}" 0 helperFailed
  SetOutPath "${HELPER_DIR}"
  !ifndef SMOKE_ROOT
    ClearErrors
    ExecWait '"${HELPER_EXE}" --uninstall' $1
    IfErrors helperFailed
    StrCmp $1 0 0 helperFailed
  !endif
  Call un.RemoveDriver
  cleanFiles:
    ClearErrors
    !insertmacro CleanDriverPackage
    ${If} ${Errors}
      MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "$(GTDriverFileError)" /SD IDCANCEL IDRETRY cleanFiles
      SetErrorLevel 6
      Abort
    ${EndIf}
  ; Never try to remove our current directory, including in isolated tests.
  SetOutPath "$TEMP"
  ClearErrors
  Delete "${HELPER_EXE}"
  IfErrors helperFailed
  RMDir "${HELPER_DIR}"
  DeleteRegValue SHCTX "${ARP}" "DriverHelper"
  done:
    Return
  helperFailed:
    SetErrorLevel 6
    Abort "$(GTUnHelperError)"
FunctionEnd

Section "GT-Zone" Main
  !insertmacro CheckClosed
  ; Reject both the helper directory and its descendants before creating
  ; any app files. Include the separator to allow similarly named siblings.
  StrCpy $0 "$INSTDIR"
  System::Call 'kernel32::GetFullPathNameW(w r0, i ${NSIS_MAX_STRLEN}, w .r1, p 0) i .r2'
  StrCmp $2 0 failed
  IntCmp $2 ${NSIS_MAX_STRLEN} failed +1 failed
  StrCpy $0 "${HELPER_DIR}\"
  StrLen $2 $0
  StrCpy $1 "$1\" $2
  StrCmp $1 $0 failed
  ; Check driver installation before replacing the app or its shortcuts.
  Call InstallHelper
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
  File "..\LICENSES\parsec-vdd-MIT.txt"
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
    ${If} $HelperState == "registered"
      MessageBox MB_OK|MB_ICONSTOP "$(GTInstallError)" /SD IDOK
      StrCpy $DriverResult 3
      Call RollbackHelper
    ${EndIf}
    SetErrorLevel 3
    Abort "$(GTInstallError)"
  done:
SectionEnd

Section "Uninstall"
  !insertmacro CheckClosed
  SetOutPath "$TEMP"
  ; A previous install directory may still have its own old uninstaller.
  ReadRegStr $0 SHCTX "${ARP}" "InstallLocation"
  ${If} $0 == $INSTDIR
    Call un.RemoveHelper
  ${EndIf}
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
  Delete "$INSTDIR\parsec-vdd-MIT.txt"
  ReadRegStr $0 SHCTX "${ARP}" "InstallLocation"
  StrCmp $0 "$INSTDIR" 0 skipLinks
    Delete "${MENU_DIR}\GT-Zone.lnk"
    Delete "${DESKTOP_DIR}\GT-Zone.lnk"
    DeleteRegKey SHCTX "${ARP}"
  skipLinks:
  Delete "$INSTDIR\${UNINSTALLER}"
  RMDir "$INSTDIR"
SectionEnd
