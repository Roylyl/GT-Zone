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
  "请先关闭虚拟屏并退出GT-Zone。安装只需一次管理员授权。$\r$\n$\r$\n安装程序会复用兼容的Parsec虚拟显示驱动。首次安装驱动需联网，程序会从Parsec官网下载并自动安装。$\r$\n$\r$\n设备在Windows中显示为GT-Tool。" \
  "請先關閉虛擬螢幕並結束GT-Zone。安裝只需一次系統管理員授權。$\r$\n$\r$\n安裝程式會沿用相容的Parsec虛擬顯示器驅動程式。首次安裝驅動程式需要網路連線，程式會從Parsec官網下載並自動安裝。$\r$\n$\r$\n裝置在Windows中顯示為GT-Tool。" \
  "Close all virtual displays and exit GT-Zone. Setup needs administrator approval once.$\r$\n$\r$\nSetup reuses a compatible Parsec virtual display driver. If needed, it downloads and installs the driver from Parsec. This requires an internet connection.$\r$\n$\r$\nWindows will list the adapter as GT-Tool."
!insertmacro GTText GTFinishTitle "GT-Zone安装完成" "GT-Zone安裝完成" "GT-Zone is installed"
!insertmacro GTText GTFinishText \
  "选择安装完成后要执行的操作。" \
  "選擇安裝完成後要執行的動作。" \
  "Choose what to do when you finish setup."
!insertmacro GTText GTDesktopLink "添加桌面快捷方式" "建立桌面捷徑" "Create a desktop shortcut"
!insertmacro GTText GTLaunch "安装后打开GT-Zone" "安裝後開啟GT-Zone" "Launch GT-Zone"

!insertmacro GTText GTUninstallTitle "卸载GT-Zone" "解除安裝GT-Zone" "Uninstall GT-Zone"
!insertmacro GTText GTUninstallText \
  "确定要卸载GT-Zone和驱动服务吗？$\r$\n$\r$\n由GT-Zone安装的Parsec虚拟显示驱动会一并卸载。原有驱动会保留，GT-Tool会恢复原设备名称。$\r$\n$\r$\n个人设置和日志会保留。" \
  "確定要解除安裝GT-Zone和驅動程式服務嗎？$\r$\n$\r$\n由GT-Zone安裝的Parsec虛擬顯示器驅動程式會一併移除。原有的驅動程式會保留，GT-Tool會還原原本的裝置名稱。$\r$\n$\r$\n個人設定和記錄會保留。" \
  "Uninstall GT-Zone and its driver service?$\r$\n$\r$\nThe uninstaller removes the Parsec virtual display driver only if GT-Zone installed it. If you already had the driver, it stays and GT-Tool reverts to its original device name.$\r$\n$\r$\nYour settings and logs will be kept."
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
  "无法安装驱动服务。请检查安装目录和权限后重试。" \
  "無法安裝驅動程式服務。請檢查安裝位置和權限後重試。" \
  "Could not install the driver service. Check the installation folder and permissions, then retry."
!insertmacro GTText GTUnHelperError \
  "无法移除驱动服务。请稍后重试。组件缺失时请先重新安装GT-Zone。" \
  "無法移除驅動程式服務。請稍後再試。若缺少元件，請先重新安裝GT-Zone。" \
  "Could not remove the driver service. Try again later. If a component is missing, reinstall GT-Zone first."
!insertmacro GTText GTDriverIncompatible \
  "现有Parsec虚拟显示驱动不兼容或不可用。请检查设备管理器中的Parsec或GT-Tool设备后重试。（$DriverResult）" \
  "現有的Parsec虛擬顯示器驅動程式不相容或無法使用。請檢查裝置管理員中的Parsec或GT-Tool裝置後重試。（$DriverResult）" \
  "The existing Parsec driver is incompatible or unavailable. Check the Parsec or GT-Tool adapter in Device Manager, then retry. ($DriverResult)"
!insertmacro GTText GTDriverNoResponse \
  "Parsec虚拟显示驱动未响应。请稍等片刻再重试。如果问题仍然存在，请重启电脑。（$DriverResult）" \
  "Parsec虛擬顯示器驅動程式沒有回應。請稍候再試。若問題仍然存在，請重新啟動電腦。（$DriverResult）" \
  "The Parsec virtual display driver did not respond. Wait a moment and retry. If the problem persists, restart Windows. ($DriverResult)"
!insertmacro GTText GTDriverDownloadError \
  "无法从Parsec官网下载虚拟显示驱动。请检查网络连接后重试。（$DriverResult）" \
  "無法從Parsec官網下載虛擬顯示器驅動程式。請檢查網路連線後重試。（$DriverResult）" \
  "Could not download the virtual display driver from Parsec. Check your internet connection and retry. ($DriverResult)"
!insertmacro GTText GTDriverInstallBusy \
  "虚拟显示设备正在使用，暂时无法安装GT-Tool。请关闭所有虚拟屏并退出使用它们的软件后重试。（$DriverResult）" \
  "虛擬顯示裝置正在使用中，暫時無法安裝GT-Tool。請關閉所有虛擬螢幕並結束使用它們的軟體後重試。（$DriverResult）" \
  "The virtual display adapter is in use. Close all virtual displays and exit the apps using them, then retry installing GT-Tool. ($DriverResult)"
!insertmacro GTText GTDriverInstallError \
  "无法安装GT-Tool虚拟显示驱动。请关闭使用虚拟屏的软件后重试。如仍失败，请重启电脑再安装。（$DriverResult）" \
  "無法安裝GT-Tool虛擬顯示器驅動程式。請關閉使用虛擬螢幕的軟體後重試。若仍失敗，請重新啟動電腦後再安裝。（$DriverResult）" \
  "Could not install the GT-Tool virtual display driver. Close apps using virtual displays and retry. If this persists, restart Windows and run setup again. ($DriverResult)"
!insertmacro GTText GTDriverReboot \
  "虚拟显示驱动的更改将在电脑重启后生效。请保存工作，稍后重启电脑。" \
  "重新啟動電腦後，虛擬顯示器驅動程式的變更才會生效。請儲存工作，稍後重新啟動電腦。" \
  "Restart Windows to finish applying the virtual display driver changes. Save your work and restart when ready."
!insertmacro GTText GTDriverSignatureError \
  "无法验证Parsec驱动安装包或驱动的签名。请检查系统日期和时间后重试。（$DriverResult）" \
  "無法驗證Parsec驅動程式安裝檔或驅動程式的簽章。請檢查系統日期和時間後重試。（$DriverResult）" \
  "Could not verify the signature of the Parsec installer or driver. Check the system date and time, then retry. ($DriverResult)"
!insertmacro GTText GTDriverFileError \
  "无法删除下载的驱动安装包。请关闭占用该文件的程序后重试。" \
  "無法刪除下載的驅動程式安裝檔。請關閉使用該檔案的程式後重試。" \
  "Could not delete the downloaded driver installer. Close apps using the file and retry."
!insertmacro GTText GTDriverBusy \
  "GT-Tool仍在使用。请关闭所有虚拟屏后选择“重试”。$\r$\n$\r$\n选择“忽略”会卸载GT-Zone并保留驱动。选择“中止”会取消卸载。" \
  "GT-Tool仍在使用中。請關閉所有虛擬螢幕後選擇「重試」。$\r$\n$\r$\n選擇「忽略」會解除安裝GT-Zone並保留驅動程式。選擇「中止」會取消解除安裝。" \
  "GT-Tool is still in use. Close all virtual displays and choose Retry.$\r$\n$\r$\nChoose Ignore to uninstall GT-Zone and keep the driver. Choose Abort to cancel."
!insertmacro GTText GTDriverChanged \
  "虚拟显示设备或驱动已变更，无法确认仍由GT-Zone管理。已保留当前驱动。" \
  "虛擬顯示裝置或驅動程式已變更，無法確認是否仍由GT-Zone管理。已保留目前的驅動程式。" \
  "The adapter or driver has changed. GT-Zone could no longer confirm ownership, so it kept the current driver."
!insertmacro GTText GTDriverRemoveError \
  "无法移除驱动或恢复原设备名称。请关闭所有虚拟屏后重试。（$DriverResult）" \
  "無法移除驅動程式或還原原本的裝置名稱。請關閉所有虛擬螢幕後重試。（$DriverResult）" \
  "Could not remove the driver or restore the original device name. Close all virtual displays and retry. ($DriverResult)"
!insertmacro GTText GTDriverKeepError \
  "无法将GT-Tool标记为保留。请重试，或取消并稍后重新卸载GT-Zone。（$DriverResult）" \
  "無法將GT-Tool標記為保留。請重試，或取消並稍後重新解除安裝GT-Zone。（$DriverResult）" \
  "Could not mark GT-Tool to keep it. Retry, or cancel and run the uninstaller again later. ($DriverResult)"
!insertmacro GTText GTUninstallError \
  "无法卸载GT-Zone，请退出程序后重试。" \
  "無法解除安裝GT-Zone，請結束程式後再試一次。" \
  "Could not uninstall GT-Zone. Exit the app and try again."
!endif
