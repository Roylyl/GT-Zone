#pragma once
#ifdef _WIN32
#include <windows.h>
#endif
#include <atomic>
#include <iterator>
#include <string>
#include <string_view>
#include <unordered_map>

namespace i18n {
enum class Language { System, Simplified, Traditional, English };

namespace detail {
#ifdef _WIN32
inline Language systemLanguage(LANGID id = GetUserDefaultUILanguage()) {
    if (PRIMARYLANGID(id) != LANG_CHINESE) return Language::English;
    switch (SUBLANGID(id)) {
    case SUBLANG_CHINESE_TRADITIONAL:
    case SUBLANG_CHINESE_HONGKONG:
    case SUBLANG_CHINESE_MACAU:
    case 0x1f: // zh-Hant
        return Language::Traditional;
    default:
        return Language::Simplified;
    }
}
#else
inline Language systemLanguage() { return Language::Simplified; }
#endif
inline std::atomic<Language> active{systemLanguage()};

struct Translation {
    std::wstring_view source, english, traditional;
};

// Keep printf arguments in their original order. Some status lines contain
// separate fragments around an ID, error code or measured refresh rate.
inline constexpr Translation phrases[] = {
    {L"偏航/俯仰/侧倾", L"Yaw / pitch / roll", L"偏航/俯仰/側傾"},
    {L"外观", L"Theme", L"外觀"},
    {L"实屏预览", L"Monitor preview", L"實體螢幕預覽"},
    // Tracking and calibration
    {L"已校准", L"Calibrated", L"已校準"},
    {L"基础设置", L"General", L"基本設定"},
    {L"传感器校准", L"Calibration", L"感測器校準"},
    {L"由阅读防抖接管", L"Controlled by reading stabilization", L"由閱讀防抖控制"},
    {L"实验性功能", L"Experimental", L"實驗性功能"},
    {L"阅读防抖", L"Reading stabilization", L"閱讀防抖"},
    {L"动态稳像", L"Dynamic stabilization", L"動態穩像"},
    {L"防止零偏误校准", L"Prevent false bias updates", L"防止零偏誤校準"},
    {L"关闭", L"Off", L"關閉"},
    {L"低", L"Low", L"低"},
    {L"中", L"Medium", L"中"},
    {L"高", L"High", L"高"},
    {L"极强", L"Max", L"極強"},
    {L"阅读保持", L"Reading Hold", L"閱讀保持"},
    {L"先开启阅读防抖", L"Enable reading stabilization first", L"請先開啟閱讀防抖"},
    {L"自适应运动预测", L"Adaptive prediction", L"自適應運動預測"},
    {L"静止零偏修正", L"Gyro bias refinement", L"靜止零偏修正"},
    {L"渲染前取姿态", L"Late pose sampling", L"渲染前取姿態"},
    {L"磁力计防漂移", L"Magnetic drift correction", L"磁力計防漂移"},
    {L"前往校准", L"Calibrate", L"前往校準"},
    {L"佩戴姿态", L"Head alignment", L"佩戴姿態"},
    {L"陀螺仪", L"Gyroscope", L"陀螺儀"},
    {L"磁力计（可选）", L"Compass (optional)", L"磁力計（選用）"},
    {L"将眼镜平放在稳固的桌面上", L"Lay the glasses flat on a steady surface", L"將眼鏡平放在穩固的桌面上"},
    {L"保持眼镜静止，移动会重新计时", L"Keep the glasses still. Motion restarts the timer.", L"保持眼鏡靜止，移動會重新計時"},
    {L"戴上眼镜，坐直并平视前方", L"Put the glasses on, sit upright and face forward", L"戴上眼鏡，坐直並平視前方"},
    {L"保持平视，头部静止", L"Look straight ahead and keep still", L"保持平視，頭部靜止"},
    {L"缓慢低头约15°", L"Slowly nod down about 15°", L"緩慢低頭約15°"},
    {L"回到平视位置，保持静止", L"Return to level and hold still", L"回到平視位置，保持靜止"},
    {L"可以保存，也可以继续校准磁力计", L"Save now or continue with compass calibration", L"可以儲存，也可以繼續校準磁力計"},
    {L"远离磁吸设备，缓慢左右转头、点头和左右歪头", L"Move away from magnets. Slowly turn, nod and tilt both ways.", L"遠離磁吸裝置，緩慢左右轉頭、點頭和左右歪頭"},
    {L"磁场不稳或转动范围不足，请重试", L"Unstable field or too little motion. Try again.", L"磁場不穩或轉動範圍不足，請重試"},
    {L"动作偏差过大，请重新校准", L"Movement was off axis. Recalibrate.", L"動作偏差過大，請重新校準"},
    {L"请先停止空间桌面", L"Stop the spatial desktop first", L"請先停止空間桌面"},
    {L"校准质量 %.0f%%", L"Calibration score %.0f%%", L"校準品質 %.0f%%"},
    {L"未校准", L"Uncalibrated", L"未校準"},
    {L"重新校准", L"Recalibrate", L"重新校準"},
    {L"开始校准", L"Start calibration", L"開始校準"},
    {L"恢复默认值", L"Reset calibration", L"還原預設值"},
    {L"取消", L"Cancel", L"取消"},
    {L"准备好了", L"Ready", L"準備好了"},
    {L"校准磁力计", L"Calibrate compass", L"校準磁力計"},
    {L"跳过", L"Skip", L"略過"},
    {L"保存校准", L"Save calibration", L"儲存校準"},
    {L"完成采集", L"Finish", L"完成採集"},
    {L"重试", L"Retry", L"重試"},
    {L"陀螺仪零偏", L"Gyro bias", L"陀螺儀零偏"},
    {L"已使用", L"Bias enabled", L"使用中"},
    {L"使用零偏", L"Use saved bias", L"使用零偏"},
    {L"磁场校准", L"Compass calibration", L"磁場校準"},
    {L"无有效磁场数据", L"No fresh field data", L"無有效磁場資料"},
    {L"修正中", L"Correcting", L"修正中"},
    {L"磁场干扰，已回退六轴", L"Interference, using 6-axis tracking", L"磁場干擾，已切回六軸"},
    {L"等待磁场稳定", L"Acquiring reference", L"等待磁場穩定"},
    {L"设备与画面", L"Device & video", L"裝置與畫面"},
    {L"追踪与延迟", L"Tracking & latency", L"追蹤與延遲"},
    {L"传感器", L"Sensors", L"感測器"},
    {L"校准质量", L"Calibration score", L"校準品質"},
    {L"磁力计", L"Magnetometer", L"磁力計"},
    {L"磁场XYZ", L"Field XYZ", L"磁場XYZ"},
    {L"航向偏差/累计修正", L"Yaw residual / correction", L"航向偏差/累計修正"},
    {L"阅读保持/预测/融合", L"Hold / lead / fusion", L"閱讀保持/預測/融合"},
    {L"保持中", L"Holding", L"保持中"},
    {L"跟随", L"Following", L"跟隨"},
    {L"软件耗时（ms）", L"Software timings (ms)", L"軟體耗時（ms）"},
    {L"跳过提交 %u帧", L"Skipped frames %u", L"略過提交%u幀"},
    {L"HID收包至Present", L"HID receipt to Present", L"HID收包至Present"},
    {L"Present调用", L"Present call", L"Present呼叫"},
    {L"提交间隔", L"Present interval", L"提交間隔"},
    {L"GT优先渲染", L"Prioritize GT rendering", L"GT優先渲染"},
    {L"独立渲染光标", L"Render cursor separately", L"獨立繪製游標"},
    {L"虚拟显示驱动", L"Virtual display driver", L"虛擬顯示驅動程式"},
    {L"停止后清理驱动内存", L"Free driver memory on stop", L"停止後釋放驅動程式記憶體"},
    {L"智能（256MiB）", L"Automatic (256 MiB)", L"智慧（256MiB）"},
    {L"每次停止后", L"After every stop", L"每次停止後"},
    {L"检查驱动",L"Check driver",L"檢查驅動程式"},
    {L"重装驱动",L"Reinstall driver",L"重新安裝驅動程式"},
    {L"正在重装…",L"Reinstalling…",L"正在重新安裝…"},
    {L"正在检查…",L"Checking…",L"正在檢查…"},
    {L"运行正常",L"Working",L"運作正常"},
    {L"未安装",L"Not installed",L"未安裝"},
    {L"版本不兼容或设备冲突",L"Incompatible driver or device conflict",L"版本不相容或裝置衝突"},
    {L"未响应",L"Not responding",L"沒有回應"},
    {L"需要修复",L"Repair required",L"需要修復"},
    {L"状态未知",L"Unknown status",L"狀態未知"},
    {L"驱动已重装",L"Driver reinstalled",L"驅動程式已重新安裝"},
    {L"已取消重装",L"Reinstallation cancelled",L"已取消重新安裝"},
    {L"请重新运行GT-Zone安装包",L"Run GT-Zone Setup again.",L"請重新執行GT-Zone安裝程式"},
    {L"请先关闭其他虚拟屏，再重装驱动",L"Close other virtual displays before reinstalling.",L"請先關閉其他虛擬螢幕，再重新安裝驅動程式"},
    {L"请重启电脑完成驱动安装",L"Restart Windows to finish installing the driver.",L"請重新啟動電腦以完成驅動程式安裝"},
    {L"Windows未信任驱动签名",L"Windows does not trust the driver signature.",L"Windows未信任驅動程式簽章"},
    {L"设备状态已改变，请重新检查驱动",L"Device status changed. Check the driver again.",L"裝置狀態已變更，請重新檢查驅動程式"},
    {L"驱动重装失败，请查看日志",L"Driver reinstallation failed. See the log.",L"驅動程式重新安裝失敗，請查看記錄"},
    {L"重装GT-Tool？显示器可能短暂闪烁。",L"Reinstall GT-Tool? Your displays may flicker briefly.",L"重新安裝GT-Tool？螢幕可能會短暫閃爍。"},
    {L"渲染调度", L"Render scheduling", L"算繪排程"},
    {L"DXGI呈现", L"DXGI presentation", L"DXGI呈現"},
    {L"累计长帧", L"Long frames", L"累計長幀"},
    {L"帧等待", L"Frame wait", L"幀等待"},
    {L"WGC取帧与提交复制", L"WGC pull and copy submission", L"WGC取幀與提交複製"},
    {L"A屏取到新帧至提交", L"Display A frame pickup to Present", L"A螢幕取得新幀至提交"},
    {L"光标取样到提交", L"Cursor sample to Present", L"游標取樣到提交"},
    {L"校准保存失败", L"Could not save calibration", L"校準儲存失敗"},
    {L"校准已保存", L"Calibration saved", L"校準已儲存"},
    {L"清除已保存的传感器校准？", L"Clear the saved sensor calibration?", L"清除已儲存的感測器校準？"},
    {L"无法清除校准", L"Could not clear calibration", L"無法清除校準"},
    {L"已恢复默认校准", L"Calibration reset", L"已還原預設校準"},
    {L"跟踪中 · 请静止3秒", L"Tracking · Hold still for 3 seconds", L"追蹤中 · 請靜止3秒"},
    // Navigation and preferences
    {L"空间桌面", L"Spatial Desktop", L"空間桌面"},
    {L"显示排列", L"Displays", L"顯示器排列"},
    {L"头部追踪", L"Head Tracking", L"頭部追蹤"},
    {L"实时诊断", L"Diagnostics", L"即時診斷"},
    {L"录制", L"Capture", L"錄製"},
    {L"截屏与录屏", L"Screenshots and recording", L"截圖與錄影"},
    {L"截屏", L"Screenshot", L"截圖"},
    {L"已截屏", L"Captured", L"已截圖"},
    {L"开始录屏", L"Start recording", L"開始錄影"},
    {L"结束录屏", L"Stop recording", L"結束錄影"},
    {L"录制状态", L"Status", L"錄製狀態"},
    {L"等待空间桌面", L"Waiting for the spatial desktop", L"等待空間桌面"},
    {L"已就绪", L"Ready", L"已就緒"},
    {L"录制中 · %02d:%02d:%02d", L"Recording · %02d:%02d:%02d", L"錄製中 · %02d:%02d:%02d"},
    {L"正在保存…", L"Saving…", L"正在儲存…"},
    {L"准备录屏…", L"Preparing…", L"準備錄影…"},
    {L"录屏分辨率", L"Recording resolution", L"錄影解析度"},
    {L"录屏画面", L"Recording view", L"錄影畫面"},
    {L"双眼", L"Both eyes", L"雙眼"},
    {L"左眼", L"Left eye", L"左眼"},
    {L"右眼", L"Right eye", L"右眼"},
    {L"画面与声音", L"Video and audio", L"畫面與聲音"},
    {L"录制系统声音", L"Record system audio", L"錄製系統聲音"},
    {L"录屏帧率", L"Recording frame rate", L"錄影幀率"},
    {L"系统声音不可用，仅录画面", L"System audio unavailable, video only", L"系統聲音無法使用，僅錄製畫面"},
    {L"录制丢帧%u", L"Dropped frames %u", L"錄影掉幀%u"},
    {L"截屏画面", L"Screenshot view", L"截圖畫面"},
    {L"当前视角", L"Current view", L"目前視角"},
    {L"左眼 · 1920×1080", L"Left eye · 1920×1080", L"左眼 · 1920×1080"},
    {L"双眼 · 3840×1080", L"Both eyes · 3840×1080", L"雙眼 · 3840×1080"},
    {L"保存位置", L"Save location", L"儲存位置"},
    {L"Windows桌面", L"Windows desktop", L"Windows桌面"},
    {L"打开桌面", L"Open desktop", L"開啟桌面"},
    {L"最近保存", L"Last saved", L"最近儲存"},
    {L"保存失败（0x%08X）", L"Save failed (0x%08X)", L"儲存失敗（0x%08X）"},
    {L"关于", L"About", L"關於"},
    {L"设置", L"Settings", L"設定"},
    {L"捐赠", L"Donate", L"捐贈"},
    {L"语言", L"Language", L"語言"},
    {L"显示设置", L"Appearance", L"顯示設定"},
    {L"跟随系统", L"System", L"跟隨系統"},
    {L"浅色模式", L"Light", L"淺色模式"},
    {L"深色模式", L"Dark", L"深色模式"},
    {L"每次询问", L"Ask every time", L"每次詢問"},
    {L"最小化", L"Minimize", L"最小化"},
    {L"完全关闭", L"Exit GT-Zone", L"完全關閉"},
    {L"完全退出", L"Exit GT-Zone", L"完全退出"},
    {L"关闭控制台时", L"On close", L"關閉控制台時"},
    {L"软件更新", L"Software updates", L"軟體更新"},
    {L"自动检查更新", L"Check automatically", L"自動檢查更新"},
    {L"检查更新", L"Check for updates", L"檢查更新"},
    {L"查看发行说明", L"Release notes", L"查看發行說明"},
    {L"项目主页", L"Homepage", L"專案首頁"},
    {L"无法打开链接", L"Could not open the link.", L"無法開啟連結"},
    {L"运行架构", L"Architecture", L"執行架構"},
    {L"版本", L"Version", L"版本"},
    {L"软件许可", L"License", L"軟體授權"},
    {L"关于GT-Zone", L"About GT-Zone", L"關於GT-Zone"},
    {L"支持GT-Zone", L"Support GT-Zone", L"支持GT-Zone"},
    {L"点击放大", L"Enlarge", L"點選放大"},
    {L"支付宝", L"Alipay", L"支付寶"},
    {L"微信支付", L"WeChat Pay", L"微信支付"},
    {L"通过PayPal捐赠", L"Donate via PayPal", L"透過PayPal捐贈"},
    {L"GT-Zone免费使用，捐赠完全自愿。", L"GT-Zone is free. Donations are voluntary.", L"GT-Zone可免費使用，捐贈完全出於自願。"},
    {L"首选项", L"Preferences", L"偏好設定"},
    {L"控制台设置", L"Console settings", L"控制台設定"},
    {L"GT-Zone控制台", L"GT-Zone Console", L"GT-Zone控制台"},
    {L"打开GT-Zone控制台", L"Open GT-Zone Console", L"開啟GT-Zone控制台"},
    {L"退出GT-Zone控制台", L"Exit GT-Zone Console", L"退出GT-Zone控制台"},
    {L"关闭控制台？", L"Close the console?", L"關閉控制台？"},
    {L"不再提示", L"Don't ask again", L"不再提示"},
    {L"最小化后，空间桌面会继续运行。", L"Minimize to keep your desktop running.", L"最小化後，空間桌面會繼續執行。"},
    {L"最小化后，可从任务栏托盘重新打开。", L"Reopen it from the system tray.", L"最小化後，可從工作列通知區域重新開啟。"},
    {L"全局快捷键", L"Global shortcuts", L"全域快捷鍵"},
    {L"显示或隐藏控制台", L"Show or hide console", L"顯示或隱藏控制台"},
    {L"重新居中", L"Recenter", L"重新置中"},
    {L"停止虚拟屏", L"Stop displays", L"停止虛擬螢幕"},
    {L"启动空间桌面", L"Start desktop", L"啟動空間桌面"},
    {L"控制台", L"Console", L"控制台"},
    {L"居中", L"Center", L"置中"},
    {L"停止", L"Stop", L"停止"},
    {L"快捷键冲突，可在输出窗口按Esc停止", L"Shortcut in use. Press Esc in the output window to stop.", L"快捷鍵衝突，可在輸出視窗按Esc停止"},
    {L"诊断日志", L"Diagnostic log", L"診斷記錄"},
    {L"日志写入失败", L"Cannot write log", L"記錄寫入失敗"},
    {L"已导出日志", L"Log exported", L"已匯出記錄"},
    {L"正在记录", L"Recording", L"記錄中"},
    {L"导出日志", L"Export log", L"匯出記錄"},
    {L"导出GT-Zone日志", L"Export GT-Zone log", L"匯出GT-Zone記錄"},
    {L"CSV日志文件 (*.csv)", L"CSV log files (*.csv)", L"CSV記錄檔 (*.csv)"},
    {L"无法打开保存窗口（%lu）。", L"Could not open the Save dialog (%lu).", L"無法開啟儲存視窗（%lu）。"},
    {L"日志导出失败（%lu），请更换文件名或保存位置。", L"Export failed (%lu). Try another file name or folder.", L"匯出記錄失敗（%lu），請更換檔名或儲存位置。"},
    {L"无法写入日志，请检查本地文件夹的权限和可用空间。", L"Cannot write log. Check folder permissions and available space.", L"無法寫入記錄，請檢查資料夾權限和可用空間。"},

    // Desktop and window management
    {L"已连接雷鸟GT", L"RayNeo GT connected", L"已連線雷鳥GT"},
    {L"等待设备连接", L"Waiting for device", L"等待裝置連線"},
    {L"连接与输出", L"Connection and output", L"連線與輸出"},
    {L"眼镜", L"Glasses", L"眼鏡"},
    {L"GT未连接", L"GT disconnected", L"GT未連線"},
    {L"GT处于复制模式", L"GT display is duplicated", L"GT處於同步顯示模式"},
    {L"GT头部追踪", L"GT head tracking", L"GT頭部追蹤"},
    {L"追踪中 · %.0fHz", L"Tracking · %.0f Hz", L"追蹤中 · %.0fHz"},
    {L"等待姿态数据", L"Waiting for tracking data", L"等待姿態資料"},
    {L"画面输出", L"Output", L"畫面輸出"},
    {L"显示模式", L"Display mode", L"顯示模式"},
    {L"2D模式", L"2D mode", L"2D模式"},
    {L"SBS-3D模式", L"SBS-3D mode", L"SBS-3D模式"},
    {L"瞳距", L"Interpupillary distance", L"瞳距"},
    {L"请将GT切至Full SBS（3840×1080）。每眼1920×1080，3D输出60Hz。", L"Set GT to Full SBS (3840×1080). Each eye receives 1920×1080 at 60 Hz.", L"請將GT切至Full SBS（3840×1080）。每眼1920×1080，3D輸出60Hz。"},
    {L"请将GT切至Full SBS，并在Windows中选择3840×1080。", L"Switch GT to Full SBS and select 3840×1080 in Windows.", L"請將GT切至Full SBS，並在Windows中選擇3840×1080。"},
    {L"请先将GT切回2D模式。", L"Switch GT back to 2D mode first.", L"請先將GT切回2D模式。"},
    {L"请确认GT已切换到Full SBS和Follow（随行）模式。", L"Make sure GT is in Full SBS and Follow mode.", L"請確認GT已切換至Full SBS和Follow（隨行）模式。"},
    {L"GT显示模式已改变，空间桌面已停止。", L"GT display mode changed. The spatial desktop has stopped.", L"GT顯示模式已變更，空間桌面已停止。"},
    {L"SBS-3D模式要求GT和所有虚拟屏均为60Hz。", L"SBS-3D requires 60 Hz on GT and all virtual displays.", L"SBS-3D模式要求GT和所有虛擬螢幕均為60Hz。"},
    {L"GT切换到60Hz失败（", L"Could not switch GT to 60 Hz (", L"GT切換至60Hz失敗（"},
    {L"Windows未确认GT已切换到60Hz。", L"Windows did not confirm 60 Hz on GT.", L"Windows未確認GT已切換至60Hz。"},
    {L"GT全屏窗口必须为3840×1080。", L"The GT full-screen window must be 3840×1080.", L"GT全螢幕視窗必須為3840×1080。"},
    {L"GT全屏", L"GT full screen", L"GT全螢幕"},
    {L"GT全屏及实屏预览", L"GT + monitor preview", L"GT全螢幕及實體螢幕預覽"},
    {L"工作区", L"Workspace", L"工作區"},
    {L"虚拟屏数量", L"Virtual displays", L"虛擬螢幕數量"},
    {L"%d块扩展屏", L"%d", L"%d個延伸螢幕"},
    {L"%d块虚拟屏", L"Displays (%d)", L"%d個虛擬螢幕"},
    {L"1块虚拟屏", L"1 virtual display", L"1個虛擬螢幕"},
    {L"2块虚拟屏", L"2 virtual displays", L"2個虛擬螢幕"},
    {L"3块虚拟屏", L"3 virtual displays", L"3個虛擬螢幕"},
    {L"4块虚拟屏", L"4 virtual displays", L"4個虛擬螢幕"},
    {L"分辨率与摆放", L"Resolution and layout", L"解析度與排列"},
    {L"自动将GT窗口移到A屏", L"Move GT windows to A", L"自動將GT視窗移到A螢幕"},
    {L"找回窗口", L"Recover", L"找回視窗"},
    {L"画面", L"Display", L"畫面"},
    {L"虚拟桌面A", L"Virtual desktop A", L"虛擬桌面A"},
    {L"GPU源纹理", L"GPU source texture", L"GPU來源紋理"},
    {L"视角", L"View", L"視角"},
    {L"原始分辨率", L"Native resolution", L"原始解析度"},
    {L"正在找回窗口…", L"Recovering windows…", L"正在找回視窗…"},
    {L"GT上没有可找回的窗口", L"No windows to recover on GT", L"GT上沒有可找回的視窗"},
    {L"已移到A屏 %d个窗口", L"Windows moved to A (%d)", L"已將%d個視窗移到A螢幕"},
    {L"  ·  %d个未移回", L"  ·  %d not moved", L"  ·  %d個未移回"},
    {L"自动移窗未完全启用，可点击“找回窗口”。", L"Automatic move unavailable. Select Recover.", L"自動移動視窗未完全啟用，可點選「找回視窗」。"},
    {L"等待GT姿态数据", L"Waiting for GT tracking data", L"等待GT姿態資料"},
    {L"请连接GT并启用独立显示。", L"Connect GT and enable an independent display.", L"請連接GT並啟用獨立顯示。"},
    {L"请确认GT已切换到2D和Follow（随行）模式。", L"Make sure GT is in 2D and Follow mode.", L"請確認GT已切換至2D和Follow（隨行）模式。"},
    {L"GT-Zone · 空间桌面提示", L"GT-Zone · Spatial Desktop", L"GT-Zone · 空間桌面提示"},
    {L"检测到空间键，请确认GT仍在Follow模式。", L"Mode button pressed. Make sure GT is still in Follow mode.", L"偵測到空間鍵，請確認GT仍處於Follow模式。"},

    // Display arrangement
    {L"物理屏", L"Monitor", L"實體螢幕"},
    {L"重置排列", L"Reset", L"重設排列"},
    {L"同步空间布局  ·  开", L"Sync layout  ·  On", L"同步空間配置  ·  開"},
    {L"同步空间布局  ·  关", L"Sync layout  ·  Off", L"同步空間配置  ·  關"},
    {L"正在应用", L"Applying", L"套用中"},
    {L"应用排列", L"Apply", L"套用排列"},
    {L"主屏", L"Primary", L"主螢幕"},
    {L"已生效", L"Active", L"已套用"},
    {L"计划", L"Planned", L"預設"},
    {L"桌面分辨率", L"Resolution", L"桌面解析度"},
    {L"自定义", L"Custom", L"自訂"},
    {L"自定义宽高…", L"Custom size…", L"自訂寬高…"},
    {L"空间角度", L"Orientation", L"空間角度"},
    {L"左右(°)", L"Yaw (°)", L"左右(°)"},
    {L"上下(°)", L"Pitch (°)", L"上下(°)"},
    {L"尺寸与距离", L"Size and distance", L"尺寸與距離"},
    {L"宽度(m)", L"Width (m)", L"寬度(m)"},
    {L"距离(m)", L"Distance (m)", L"距離(m)"},
    {L"%c屏水平弧度", L"Display %c curvature", L"螢幕%c水平弧度"},
    {L"平面", L"Flat", L"平面"},
    {L"刷新率", L"Refresh rate", L"更新頻率"},
    {L"向右扩展", L"Extend right", L"向右延伸"},
    {L"向左扩展", L"Extend left", L"向左延伸"},
    {L"向上扩展", L"Extend up", L"向上延伸"},
    {L"向下扩展", L"Extend down", L"向下延伸"},
    {L"排列尚未应用", L"Layout not applied", L"尚未套用排列"},
    {L"屏幕边缘未相连", L"Display edges must touch", L"螢幕邊緣未相連"},
    {L"请将屏幕边缘相连，并避免重叠。", L"Connect the display edges without overlap.", L"請將螢幕邊緣相連，並避免重疊。"},
    {L"屏幕宽度和观看距离范围为0.2到50米。", L"Width and distance must be between 0.2 and 50 m.", L"螢幕寬度和觀看距離須介於0.2至50公尺。"},
    {L"请输入320×200到8192×8192范围内的整数宽高。", L"Enter whole numbers from 320×200 to 8192×8192.", L"請輸入320×200至8192×8192範圍內的整數寬高。"},
    {L"上下角度范围为-85°到85°。", L"Pitch must be between -85° and 85°.", L"上下角度須介於-85°至85°。"},
    {L"左右角度范围为-180°到180°。", L"Yaw must be between -180° and 180°.", L"左右角度須介於-180°至180°。"},
    {L"水平视场角范围为20°到120°。", L"Horizontal FOV must be between 20° and 120°.", L"水平視角須介於20°至120°。"},
    {L"物理显示布局已变化，已恢复自动排列。确认后请重新启动。", L"Display setup changed. Check the reset layout and start again.", L"實體螢幕配置已變更。請確認自動排列後重新啟動。"},

    // Tracking and diagnostics
    {L"响应与稳定性", L"Response and stability", L"反應與穩定性"},
    {L"运动预测", L"Motion prediction", L"動作預測"},
    {L"静止稳像强度", L"Stabilization at rest", L"靜止穩像強度"},
    {L"水平视场角(°)", L"Horizontal FOV (°)", L"水平視角(°)"},
    {L"轴向校正", L"Axis calibration", L"軸向校正"},
    {L"轴顺序", L"Axis order", L"軸順序"},
    {L"偏航 · 俯仰 · 侧倾", L"Yaw · Pitch · Roll", L"偏航 · 俯仰 · 側傾"},
    {L"偏航 · 侧倾 · 俯仰", L"Yaw · Roll · Pitch", L"偏航 · 側傾 · 俯仰"},
    {L"俯仰 · 偏航 · 侧倾", L"Pitch · Yaw · Roll", L"俯仰 · 偏航 · 側傾"},
    {L"俯仰 · 侧倾 · 偏航", L"Pitch · Roll · Yaw", L"俯仰 · 側傾 · 偏航"},
    {L"侧倾 · 偏航 · 俯仰", L"Roll · Yaw · Pitch", L"側傾 · 偏航 · 俯仰"},
    {L"侧倾 · 俯仰 · 偏航", L"Roll · Pitch · Yaw", L"側傾 · 俯仰 · 偏航"},
    {L"偏航 · 向右转头", L"Yaw · Turn right", L"偏航 · 向右轉頭"},
    {L"俯仰 · 抬头", L"Pitch · Look up", L"俯仰 · 抬頭"},
    {L"侧倾 · 向右倾斜", L"Roll · Tilt right", L"側傾 · 向右傾斜"},
    {L"反向", L"Invert", L"反向"},
    {L"打开记录文件夹", L"Open log folder", L"開啟記錄資料夾"},
    {L"USB与姿态", L"USB and tracking", L"USB與姿態"},
    {L"设备ID与固件", L"Device ID and firmware", L"裝置ID與韌體"},
    {L"当前接口", L"Interface", L"使用中介面"},
    {L"最近收包", L"Last packet", L"最近收包"},
    {L"更新率", L"Sample rate", L"取樣率"},
    {L"偏航", L"Yaw", L"偏航"},
    {L"俯仰", L"Pitch", L"俯仰"},
    {L"侧倾", L"Roll", L"側傾"},
    {L"角速度", L"Angular speed", L"角速度"},
    {L"运动状态", L"Motion", L"動作狀態"},
    {L"未连接", L"Offline", L"未連線"},
    {L"静止", L"Still", L"靜止"},
    {L"运动", L"Moving", L"移動中"},
    {L"捕获与输出", L"Capture and output", L"擷取與輸出"},
    {L"虚拟屏%c", L"Display %c", L"虛擬螢幕%c"},
    {L"捕获 %.1ffps", L"Capture %.1f fps", L"擷取 %.1ffps"},
    {L"实屏 %.1ffps", L"Preview %.1f fps", L"預覽 %.1ffps"},
    {L"实屏已断开", L"Monitor disconnected", L"實體螢幕已中斷連線"},
    {L"低延迟队列", L"Low latency", L"低延遲佇列"},
    {L"常规队列", L"Standard", L"一般佇列"},
    {L"GT输出", L"GT output", L"GT輸出"},
    {L"%d×%d%s  ·  渲染 %.1ffps  ·  %s", L"%d×%d%s  ·  Render %.1f fps  ·  %s", L"%d×%d%s  ·  算繪 %.1ffps  ·  %s"},
    {L"等待启动", L"Not started", L"等待啟動"},
    {L"姿态状态", L"Tracking status", L"姿態狀態"},
    {L"%s   ·   %llu包   ·   %s", L"%s   ·   %llu packets   ·   %s", L"%s   ·   %llu個封包   ·   %s"},
    {L"零偏已校准", L"Bias calibrated", L"零偏已校正"},
    {L"等待静止", L"Hold still", L"等待靜止"},

    // USB and tracking states
    {L"单接口", L"Single interface", L"單一介面"},
    {L"等待眼镜接入", L"Waiting for glasses", L"等待眼鏡連線"},
    {L"等待IMU数据", L"Waiting for IMU", L"等待IMU資料"},
    {L"跟踪中 · 请静止1秒", L"Hold still for 1 s", L"追蹤中 · 請靜止1秒"},
    {L"静止跟踪中", L"Tracking at rest", L"靜止追蹤中"},
    {L"未收到有效IMU帧 · 正在重试", L"No IMU data · Retrying", L"未收到有效IMU資料 · 正在重試"},
    {L"无匹配的传感器报告", L"No matching sensor report", L"無相符的感測器報告"},
    {L"已停止", L"Stopped", L"已停止"},
    {L"姿态跟踪中", L"Tracking", L"姿態追蹤中"},
    {L"姿态中断 · 正在重连", L"Tracking lost · Reconnecting", L"姿態中斷 · 正在重新連線"},
    {L"Air系列 1BBB:AF50", L"Air series 1BBB:AF50", L"Air系列 1BBB:AF50"},
    {L"GT系列 3941:AF50", L"GT series 3941:AF50", L"GT系列 3941:AF50"},
    {L"HID打开失败 · ", L"HID open failed · ", L"HID開啟失敗 · "},

    // Update check
    {L"尚未检查更新", L"Not checked yet", L"尚未檢查更新"},
    {L"发行页不可访问（404）", L"Release page unavailable (404)", L"無法存取發行頁面（404）"},
    {L"GitHub拒绝访问或已限流", L"GitHub denied or limited access", L"GitHub拒絕存取或已限制流量"},
    {L"检查过于频繁，请稍后再试", L"Too many requests. Try later.", L"檢查過於頻繁，請稍後再試"},
    {L"检查更新超时", L"Update check timed out", L"檢查更新逾時"},
    {L"检查失败（", L"Check failed (", L"檢查失敗（"},
    {L"发行信息格式异常", L"Invalid release data", L"發行資訊格式異常"},
    {L"暂无正式版", L"No stable releases yet", L"暫無正式版"},
    {L"已是最新版本", L"Up to date", L"已是最新版本"},
    {L"发现新版本", L"Update available · ", L"發現新版本"},
    {L"无法连接GitHub", L"Cannot connect to GitHub", L"無法連線至GitHub"},
    {L"发行信息过大", L"Release data too large", L"發行資訊過大"},
    {L"正在检查更新…", L"Checking for updates…", L"正在檢查更新…"},
    {L"检查更新失败", L"Update check failed", L"檢查更新失敗"},
    {L"无法启动更新检查", L"Cannot start update check", L"無法啟動更新檢查"},

    // Session, GT mode and rendering
    {L"等待GT重新连接，可按停止回收虚拟屏。", L"Waiting for GT. Select Stop to remove virtual displays.", L"等待GT重新連線，可按停止移除虛擬螢幕。"},
    {L"等待GT姿态恢复", L"Waiting for GT tracking", L"等待GT恢復追蹤"},
    {L"等待Windows恢复虚拟扩展屏…", L"Waiting for Windows to restore extended displays…", L"等待Windows還原延伸螢幕…"},
    {L"建立空间桌面失败。", L"Could not start the spatial desktop.", L"建立空間桌面失敗。"},
    {L"空间锚定中", L"Tracking the anchored desktop", L"空間定位中"},
    {L"请在Win+P中选择扩展，等待GT独立输出…", L"Select Extend in Win+P and wait for GT…", L"請在Win+P選擇延伸，等待GT獨立輸出…"},
    {L"无法建立输出窗口。", L"Could not create the output window.", L"無法建立輸出視窗。"},
    {L"虚拟显示器已断开，请重新启动空间桌面。", L"Virtual display disconnected. Restart the spatial desktop.", L"虛擬顯示器已中斷連線，請重新啟動空間桌面。"},
    {L"已结束空间桌面。", L"Spatial desktop stopped.", L"已結束空間桌面。"},
    {L"正在等待首帧…", L"Waiting for the first frame…", L"正在等待第一個畫面…"},
    {L"正在恢复捕获 · ", L"Resuming capture · ", L"正在恢復擷取 · "},
    {L"正在建立Windows扩展屏…", L"Creating Windows displays…", L"正在建立Windows延伸螢幕…"},
    {L"正在移回窗口并回收虚拟屏…", L"Restoring windows and removing displays…", L"正在移回視窗並移除虛擬螢幕…"},
    {L"正在停止捕获并移回窗口…", L"Stopping capture and restoring windows…", L"正在停止擷取並移回視窗…"},
    {L" 回收失败：", L" Could not remove displays. ", L" 移除虛擬螢幕失敗。"},
    {L" GT刷新率恢复失败。", L" Could not restore the GT refresh rate.", L" 無法還原GT更新頻率。"},
    {L"GT当前为", L"GT is at ", L"GT目前為"},
    {L"Hz，请切到120Hz后重试。", L" Hz. Switch to 120 Hz and retry.", L"Hz，請切換至120Hz後重試。"},
    {L"无法读取GT独立显示模式，请检查连接和扩展设置。", L"Cannot read GT mode. Check the connection and extended layout.", L"無法讀取GT獨立顯示模式，請檢查連線和延伸設定。"},
    {L"无法确认GT原刷新率，未切换显示模式。", L"Could not read the GT refresh rate. Mode unchanged.", L"無法確認GT原更新頻率，未切換顯示模式。"},
    {L"GT当前分辨率不支持120Hz，请检查眼镜显示模式。", L"120 Hz is unavailable at this resolution. Check the GT display mode.", L"GT目前的解析度不支援120Hz，請檢查眼鏡顯示模式。"},
    {L"GT切换到120Hz失败（", L"Could not switch GT to 120 Hz (", L"GT切換至120Hz失敗（"},
    {L"Windows未确认GT已切换到120Hz。", L"Windows did not confirm 120 Hz on GT.", L"Windows未確認GT已切換至120Hz。"},
    {L"）。", L").", L"）。"},
    {L"）", L")", L"）"},
    {L"捕获或渲染", L"Capture or rendering", L"擷取或算繪"},
    {L"捕获源已断开，请重新启动空间桌面", L"Capture source disconnected. Restart the spatial desktop.", L"擷取來源已中斷連線，請重新啟動空間桌面"},
    {L"初始化D3D11", L"D3D11 initialization", L"初始化D3D11"},
    {L"此会话不支持Windows.Graphics.Capture", L"This session does not support Windows.Graphics.Capture.", L"此工作階段不支援Windows.Graphics.Capture"},
    {L"画面尺寸超出D3D11支持范围", L"Image dimensions exceed D3D11 limits.", L"畫面尺寸超出D3D11支援範圍"},
    {L"屏幕宽度和距离必须大于零", L"Width and distance must be positive.", L"螢幕寬度和距離必須大於零"},
    {L"启动Windows屏幕捕获", L"Windows capture startup", L"啟動Windows螢幕擷取"},
    {L"请提供输出窗口和1至4个显示器", L"Select an output window and 1–4 displays.", L"請提供輸出視窗和1至4個顯示器"},
    {L"尚未初始化渲染器", L"Renderer not initialized.", L"尚未初始化算繪器"},
    {L"失败", L" failed", L"失敗"},
    {L"实屏窗口不可用", L"Preview window unavailable.", L"實體螢幕預覽視窗無法使用"},
    {L"视场角或屏幕数量不正确", L"Invalid field of view or display count.", L"視角或螢幕數量不正確"},
    {L"头部姿态无效", L"Invalid head pose.", L"頭部姿態無效"},
    {L"未收到虚拟屏画面，请确认已扩展桌面", L"No frames received. Check that the desktop is extended.", L"未收到虛擬螢幕畫面，請確認已延伸桌面"},

    // Display configuration and driver
    {L" 退出前未能复查物理屏设置，已跳过模式恢复", L" Could not verify monitor settings. Restore skipped.", L" 結束前無法重新檢查實體螢幕設定，已略過還原"},
    {L"布局超出Windows桌面坐标范围", L"Layout exceeds Windows desktop bounds.", L"配置超出Windows桌面座標範圍"},
    {L"个窗口未能确认移回物理屏", L")", L"個視窗未能確認移回實體螢幕"},
    {L"没有检测到独立扩展屏，请检查GT-Tool、分辨率和Windows显示设置",L"No extended display found. Check GT-Tool, the resolution and Windows display settings.",L"未偵測到獨立延伸螢幕，請檢查GT-Tool、解析度和Windows顯示設定"},
    {L"无法下载GT-Tool，请检查网络后重试",L"Cannot download GT-Tool. Check your network and try again.",L"無法下載GT-Tool，請檢查網路後重試"},
    {L"无法设置GT-Tool显示模式",L"Cannot configure GT-Tool display modes",L"無法設定GT-Tool顯示模式"},
    {L"GT-Tool自定义模式已满",L"No free custom modes for GT-Tool",L"GT-Tool自訂模式已滿"},
    {L"GT-Tool正在使用中",L"GT-Tool is in use",L"GT-Tool正在使用中"},
    {L"GT-Tool显示模式恢复失败",L"Failed to restore GT-Tool display modes",L"GT-Tool顯示模式還原失敗"},
    {L"虚拟显示会话已启动",L"A virtual display session is already running.",L"虛擬顯示工作階段已啟動"},
    {L"无法启动虚拟显示驱动心跳",L"Could not start the display driver keepalive.",L"無法啟動虛擬顯示驅動程式心跳"},
    {L"创建虚拟屏失败",L"Could not create the virtual display.",L"建立虛擬螢幕失敗"},
    {L"无法连接GT-Tool，请在设置中检查驱动",L"Cannot connect to GT-Tool. Check the driver in Settings.",L"無法連線至GT-Tool，請在設定中檢查驅動程式"},
    {L"屏幕", L"Display ", L"螢幕"},
    {L"启动时原有显示器已更换，请重新确认排列", L"Display setup changed during startup. Check the layout.", L"啟動時原顯示器已更換，請重新確認排列"},
    {L"请保持运行中的屏幕数量", L"Stop the desktop before changing the display count.", L"變更螢幕數量前請停止空間桌面"},
    {L"请求", L" requested ", L"要求"},
    {L"请让所有屏幕通过边缘相连，不能留缝或只在角点相接", L"Connect displays along their edges. Avoid gaps and corner-only contact.", L"請讓所有螢幕邊緣相連，避免留縫或僅在角落相接"},
    {L"请选择1至4块虚拟屏", L"Select 1–4 virtual displays.", L"請選擇1至4個虛擬螢幕"},
    {L"驱动未确认回收本次虚拟屏", L"Driver did not confirm display removal.", L"驅動程式未確認移除本次虛擬螢幕"},
    {L"驱动状态已被其他程序更改", L"Another app changed the driver state.", L"驅動程式狀態已被其他程式變更"},
    {L"未能读取退出前显示布局，无法确认窗口位置，已跳过模式恢复", L"Cannot read the layout or verify window positions. Restore skipped.", L"無法讀取結束前的顯示配置或確認視窗位置，已略過還原"},
    {L"未能枚举所有待移回窗口", L"Could not list all windows to restore.", L"無法列出所有待移回的視窗"},
    {L"未找到本次创建的虚拟屏", L"This session’s virtual display was not found.", L"找不到本次建立的虛擬螢幕"},
    {L"未找到可接收窗口的物理屏", L"No physical monitor is available for these windows.", L"找不到可接收視窗的實體螢幕"},
    {L"未找到GT显示器", L"GT display not found.", L"找不到GT顯示器"},
    {L"无法创建通信事件", L"Could not create a driver communication event.", L"無法建立通訊事件"},
    {L"无法读取Windows当前布局", L"Cannot read the current Windows layout.", L"無法讀取Windows目前的配置"},
    {L"无法还原原有显示器的分辨率，请等待显示稳定后重试", L"Could not restore the resolution. Wait for the displays to settle and retry.", L"無法還原顯示器解析度，請等待畫面穩定後重試"},
    {L"无法获取当前Windows桌面", L"Cannot read the current Windows desktop.", L"無法取得目前的Windows桌面"},
    {L"无法记录待移动窗口", L"Could not record the windows to move.", L"無法記錄待移動的視窗"},
    {L"无法连接Cherry虚拟显示驱动，请退出GT-Zone后重新运行安装程序", L"Cannot connect to the Cherry virtual display driver. Exit GT-Zone and run the installer again.", L"無法連線至Cherry虛擬顯示驅動程式，請結束GT-Zone後重新執行安裝程式"},
    {L"无法同时启用原显示器和虚拟屏，正在还原桌面", L"Cannot enable both original and virtual displays. Restoring the desktop.", L"無法同時啟用原顯示器和虛擬螢幕，正在還原桌面"},
    {L"物理显示布局已变化，请重新启动空间桌面", L"Display setup changed. Restart the spatial desktop.", L"實體顯示配置已變更，請重新啟動空間桌面"},
    {L"虚拟屏", L"Virtual display ", L"虛擬螢幕"},
    {L"虚拟屏不再是独立扩展屏", L"Virtual display is no longer extended.", L"虛擬螢幕已非獨立延伸螢幕"},
    {L"虚拟屏宽高需在320×200到8192×8192之间", L"Use dimensions from 320×200 to 8192×8192.", L"虛擬螢幕尺寸須介於320×200至8192×8192"},
    {L"虚拟屏已断开或属于其他会话", L"Virtual display disconnected or owned by another session.", L"虛擬螢幕已中斷連線或屬於其他工作階段"},
    {L"虚拟屏支持60Hz、90Hz或120Hz", L"Choose 60, 90 or 120 Hz.", L"虛擬螢幕支援60Hz、90Hz或120Hz"},
    {L"虚拟显示驱动通信失败", L"Virtual display driver communication failed.", L"虛擬顯示驅動程式通訊失敗"},
    {L"虚拟显示驱动未返回有效状态", L"Invalid virtual display driver state.", L"虛擬顯示驅動程式未傳回有效狀態"},
    {L"虚拟显示驱动响应超时", L"Virtual display driver timed out.", L"虛擬顯示驅動程式回應逾時"},
    {L"虚拟显示驱动写入不完整", L"Incomplete write to the virtual display driver.", L"虛擬顯示驅動程式寫入不完整"},
    {L"虚拟显示驱动已断开", L"Virtual display driver disconnected.", L"虛擬顯示驅動程式已中斷連線"},
    {L"有", L"Unconfirmed window moves (", L"有"},
    {L"与其他显示器重叠，请拖到空白区域", L" overlaps another display. Drag it to a free area.", L"與其他顯示器重疊，請拖到空白區域"},
    {L"在线排列时请保持当前分辨率和刷新率", L"Stop the desktop before changing resolution or refresh rate.", L"線上排列時請保留目前的解析度和更新頻率"},
    {L"找不到原有桌面", L"Original desktop not found.", L"找不到原有桌面"},
    {L"Cherry驱动没有足够的空闲接口", L"Not enough free Cherry display slots.", L"Cherry驅動程式沒有足夠的可用介面"},
    {L"Hz，Windows实际为", L" Hz. Windows applied ", L"Hz，Windows實際為"},
    {L"Windows拒绝虚拟屏布局或分辨率", L"Windows rejected the layout or resolution.", L"Windows拒絕虛擬螢幕配置或解析度"},
    {L"Windows仍在切换显示布局", L"Windows is still changing the display layout.", L"Windows仍在切換顯示配置"},
    {L"Windows未按指定坐标或分辨率应用布局，正在还原原桌面", L"Windows did not apply the requested layout. Restoring the desktop.", L"Windows未依指定座標或解析度套用配置，正在還原原桌面"},
    {L"Windows未按指定坐标排列显示器，请检查布局", L"Windows did not apply these positions. Check the layout.", L"Windows未依指定座標排列顯示器，請檢查配置"},
    {L"Windows未将虚拟屏A设为主显示器，正在恢复GT", L"Windows did not make A primary. Restoring GT.", L"Windows未將虛擬螢幕A設為主顯示器，正在還原GT"},
    {L"Windows未能恢复原显示模式", L"Windows could not restore the original display mode.", L"Windows無法還原原顯示模式"},
    {L"Windows无法把虚拟屏切换为独立扩展屏", L"Windows could not extend the desktop to the virtual display.", L"Windows無法將虛擬螢幕切換為獨立延伸螢幕"},
    {L"Windows虚拟显示操作失败", L"Windows display operation failed.", L"Windows虛擬顯示操作失敗"},
};

// Index once, not on every paint. Prefer the longest matching phrase so
// "虚拟屏数量" wins over "虚拟屏", including inside a composed status line.
inline const Translation* match(std::wstring_view rest) {
    static const auto index = [] {
        std::unordered_multimap<wchar_t, const Translation*> map;
        map.reserve(std::size(phrases));
        for (const auto& p : phrases) map.emplace(p.source.front(), &p);
        return map;
    }();
    const auto [first, end] = index.equal_range(rest.front());
    const Translation* best = nullptr;
    for (auto it = first; it != end; ++it) {
        const auto* p = it->second;
        if (best && p->source.size() <= best->source.size()) continue;
        if((p->source==L"中" || p->source==L"高" || p->source==L"低") && rest.size()>1)continue;
        if (p->source == L"有" && (rest.size()<2 || rest[1]<L'0' || rest[1]>L'9')) continue;
        if (rest.starts_with(p->source)) best = p;
    }
    return best;
}
} // namespace detail

inline void set(Language language) {
    detail::active.store(language == Language::System ? detail::systemLanguage() : language,
                         std::memory_order_relaxed);
}

inline bool english() {
    return detail::active.load(std::memory_order_relaxed) == Language::English;
}

inline std::wstring tr(const std::wstring& value) {
    const auto language = detail::active.load(std::memory_order_relaxed);
    if (language == Language::Simplified || value.empty()) return value;
    // Language names stay in their own script; rendered numbers, English
    // strings and device identifiers never need a dictionary lookup.
    if (value == L"简体中文" || value == L"繁體中文") return value;
    bool hasHan = false;
    for (wchar_t c : value) {
        if (c >= 0x3400 && c <= 0x9fff) { hasHan = true; break; }
    }
    if (!hasHan) return value;

    std::wstring_view rest(value);
    std::wstring out;
    while (!rest.empty()) {
        if (const auto* p = detail::match(rest)) {
            const auto text = language == Language::English ? p->english : p->traditional;
            if (p->source.size() == value.size()) return std::wstring(text);
            out.append(text);
            rest.remove_prefix(p->source.size());
        } else {
            out.push_back(rest.front());
            rest.remove_prefix(1);
        }
    }
    return out;
}
} // namespace i18n
