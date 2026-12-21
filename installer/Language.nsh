!ifndef GT_ZONE_LANGUAGE_NSH
!define GT_ZONE_LANGUAGE_NSH

; Include after the MUI page declarations. No language picker or saved
; language: the uninstaller also uses the current Windows UI language.
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "SimpChinese"
!insertmacro MUI_LANGUAGE "TradChinese"

!macro GTUseSystemLanguage
  System::Call 'kernel32::GetUserDefaultUILanguage() i .r0'
  !ifdef SMOKE_ROOT
    ; Only isolated test builds may simulate a different Windows display language.
    ReadEnvStr $1 "GTZONE_TEST_UI_LANG"
    ${If} $1 != ""
      StrCpy $0 $1
    ${EndIf}
  !endif

  ; Match i18n::detail::systemLanguage in src/AppLocale.h.
  IntOp $0 $0 & 0xFFFF
  IntOp $1 $0 & 0x03FF
  ${If} $1 != 4
    StrCpy $LANGUAGE ${LANG_ENGLISH}
  ${ElseIf} $0 = 0x0404 ; Taiwan
  ${OrIf} $0 = 0x0C04   ; Hong Kong
  ${OrIf} $0 = 0x1404   ; Macao
  ${OrIf} $0 = 0x7C04   ; zh-Hant
    StrCpy $LANGUAGE ${LANG_TRADCHINESE}
  ${Else}
    StrCpy $LANGUAGE ${LANG_SIMPCHINESE}
  ${EndIf}
!macroend

!macro GTVersionInfo id description
  VIAddVersionKey /LANG=${id} "ProductName" "${APP}"
  VIAddVersionKey /LANG=${id} "FileDescription" "${description}"
  VIAddVersionKey /LANG=${id} "ProductVersion" "${VERSION}"
  VIAddVersionKey /LANG=${id} "FileVersion" "${VERSION}"
  VIAddVersionKey /LANG=${id} "LegalCopyright" "${APP}"
!macroend
!insertmacro GTVersionInfo ${LANG_ENGLISH} "GT-Zone Setup"
!insertmacro GTVersionInfo ${LANG_SIMPCHINESE} "GT-Zone安装程序"
!insertmacro GTVersionInfo ${LANG_TRADCHINESE} "GT-Zone安裝程式"

!macro GTText key simplified traditional english
  LangString ${key} ${LANG_SIMPCHINESE} "${simplified}"
  LangString ${key} ${LANG_TRADCHINESE} "${traditional}"
  LangString ${key} ${LANG_ENGLISH} "${english}"
!macroend

!insertmacro GTText GTSetupTitle "GT-Zone安装程序" "GT-Zone安裝程式" "GT-Zone Setup"
!insertmacro GTText GTWelcomeTitle "欢迎安装GT-Zone" "歡迎安裝GT-Zone" "Welcome to GT-Zone Setup"
!insertmacro GTText GTWelcomeText \
  "安装前请先退出GT-Zone。$\r$\n$\r$\n安装程序会注册按需启动的清理服务。停止虚拟屏后，服务可重启空闲的Cherry驱动以释放内存，完成后自动退出。" \
  "安裝前請先結束GT-Zone。$\r$\n$\r$\n安裝程式會註冊按需啟動的清理服務。停止虛擬螢幕後，服務可重新啟動閒置的Cherry驅動程式以釋放記憶體，完成後自動結束。" \
  "Close GT-Zone before installing.$\r$\n$\r$\nSetup registers an on-demand cleanup service. After you stop virtual displays, it can restart the idle Cherry driver to free memory. The service then exits."
!insertmacro GTText GTFinishTitle "GT-Zone安装完成" "GT-Zone安裝完成" "GT-Zone is installed"
!insertmacro GTText GTFinishText \
  "选择安装完成后要执行的操作。" \
  "選擇安裝完成後要執行的動作。" \
  "Choose what to do when you finish setup."
!insertmacro GTText GTDesktopLink "添加桌面快捷方式" "建立桌面捷徑" "Create a desktop shortcut"
!insertmacro GTText GTLaunch "安装后打开GT-Zone" "安裝後開啟GT-Zone" "Launch GT-Zone"

!insertmacro GTText GTUninstallTitle "卸载GT-Zone" "解除安裝GT-Zone" "Uninstall GT-Zone"
!insertmacro GTText GTUninstallText \
  "确定要卸载GT-Zone及其清理服务吗？$\r$\n$\r$\n个人设置、诊断日志和虚拟显示驱动将保留。" \
  "確定要解除安裝GT-Zone及其清理服務嗎？$\r$\n$\r$\n個人設定、診斷記錄和虛擬顯示器驅動程式將會保留。" \
  "Do you want to uninstall GT-Zone and its cleanup service?$\r$\n$\r$\nYour settings, diagnostic logs and virtual display driver will be kept."
!insertmacro GTText GTInstallLocation "安装目录" "安裝位置" "Install location"
!insertmacro GTText GTRemovedTitle "GT-Zone已卸载" "GT-Zone已解除安裝" "GT-Zone has been uninstalled"
!insertmacro GTText GTRemovedText \
  "点击“完成”关闭卸载程序。" \
  "按一下「完成」關閉解除安裝程式。" \
  "Click Finish to close the uninstaller."

!insertmacro GTText GTRequiresX64 \
  "GT-Zone需要64位Windows。" \
  "GT-Zone需要64位元Windows。" \
  "GT-Zone requires 64-bit Windows."
!insertmacro GTText GTStillRunning \
  "请右键单击任务栏通知区域的GT-Zone图标，退出控制台后重试。" \
  "請在工作列通知區域的GT-Zone圖示上按右鍵，結束控制台後再試一次。" \
  "Right-click the GT-Zone icon in the system tray, exit the console, then click Retry."
!insertmacro GTText GTShortcutError \
  "无法创建桌面快捷方式，可从开始菜单打开GT-Zone。" \
  "無法建立桌面捷徑。請從「開始」功能表開啟GT-Zone。" \
  "Could not create a desktop shortcut. You can open GT-Zone from the Start menu."
!insertmacro GTText GTInstallError \
  "无法写入卸载程序或注册信息，请检查安装目录和权限。" \
  "無法寫入解除安裝程式或登錄資訊，請檢查安裝位置和權限。" \
  "Could not save the uninstaller or registry entries. Check the installation folder and permissions."
!insertmacro GTText GTHelperError \
  "无法安装驱动清理服务。请检查组件目录和权限后重试。" \
  "無法安裝驅動程式清理服務。請檢查元件目錄和權限後重試。" \
  "Could not install the cleanup service. Check the component folder and permissions, then try again."
!insertmacro GTText GTUnHelperError \
  "无法移除驱动清理服务。请等待清理结束后重试。组件缺失时请先重新安装GT-Zone。" \
  "無法移除驅動程式清理服務。請等待清理結束後重試。若缺少元件，請先重新安裝GT-Zone。" \
  "Could not remove the cleanup service. Wait for cleanup to finish and try again. Reinstall GT-Zone first if the component is missing."
!insertmacro GTText GTUninstallError \
  "无法卸载GT-Zone，请退出程序后重试。" \
  "無法解除安裝GT-Zone，請結束程式後再試一次。" \
  "Could not uninstall GT-Zone. Exit the app and try again."
!endif
