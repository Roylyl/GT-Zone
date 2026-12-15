<p align="center">
  <img src="src/GT-Zone.svg" width="104" alt="GT-Zone图标">
</p>

<h1 align="center">GT-Zone</h1>

<p align="center">为雷鸟GT打造的Windows空间桌面，支持1至4块独立扩展屏。</p>

<p align="center">
  <a href="src/GT-Zone.rc"><img src="https://img.shields.io/badge/version-1.1.0-1677e8?style=flat-square" alt="版本1.1.0"></a>
  <a href="#快速入门"><img src="https://img.shields.io/badge/platform-Windows%2011%20x64-475569?style=flat-square" alt="Windows 11 x64"></a>
  <a href="docs/GT.md"><img src="https://img.shields.io/badge/RayNeo%20GT-3DoF-1677e8?style=flat-square" alt="雷鸟GT头部追踪"></a>
  <a href="#画面与刷新率"><img src="https://img.shields.io/badge/display-4K%20%2F%20120Hz-1677e8?style=flat-square" alt="4K虚拟桌面与120Hz刷新率"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-16846c?style=flat-square" alt="MIT许可证"></a>
</p>

<p align="center">
  <a href="https://github.com/Roylyl/GT-Zone/releases">下载发行版</a> ·
  <a href="#快速入门">快速入门</a> ·
  <a href="#显示排列">显示排列</a> ·
  <a href="#阅读与追踪">阅读与追踪</a> ·
  <a href="#快捷键与托盘">快捷键</a> ·
  <a href="#常见问题">常见问题</a> ·
  <a href="#从源码构建">源码构建</a> ·
  <a href="#捐赠">捐赠</a>
</p>

把VS Code放在正前方，浏览器放在右侧。向右转头看文档，转回来继续写代码。每块屏幕都能在Windows的“设置→系统→显示”中找到，鼠标和普通应用窗口可以直接跨屏移动。

## 快速入门

需要Windows 11 x64、支持Direct3D 11的显卡和雷鸟GT。电脑的USB-C接口与连接线都要支持视频输出和USB数据传输。

### 安装

1. 先安装支持0.4协议的Cherry虚拟显示驱动。在[驱动作者的发布帖](https://github.com/MolotovCherry/virtual-display-rs/issues/115)中下载`driver.zip`，按帖内提示和[手动安装步骤](https://github.com/MolotovCherry/virtual-display-rs#how-to-install-portable-version)操作。装好后，在“设备管理器→显示适配器”中确认有Cherry的“Virtual Display”。
2. 从[GT-Zone发行页](https://github.com/Roylyl/GT-Zone/releases)选择安装版或便携版。两者都需要上述驱动，日常使用无需以管理员身份运行。

| 版本 | 文件 | 使用方式 |
| --- | --- | --- |
| 安装版 | `GT-Zone-1.1.0-Setup-x64.exe` | 确认管理员权限，按向导安装。默认创建桌面快捷方式 |
| 便携版 | `GT-Zone-1.1.0-win-x64.zip` | 解压后运行`GT-Zone.exe` |

控制台使用WinUI 3。请将`Microsoft.WindowsAppRuntime.Bootstrap.dll`和`GT-Zone.exe`放在同一目录。缺少[Windows App Runtime 1.8 x64](https://learn.microsoft.com/windows/apps/windows-app-sdk/downloads)时，会使用兼容界面。

### 第一次启动

1. 用USB-C直连GT。在眼镜上选择2D显示和Follow（随行）模式，让电脑负责空间定位。若同时使用内屏或外接显示器，按`Win+P`选择“扩展”。
2. 打开GT-Zone，确认“眼镜”显示分辨率和刷新率，“GT头部追踪”显示更新频率。默认使用一块3840×2160、120Hz的虚拟屏，输出为“GT全屏”。
3. 点击“启动空间桌面”。平视正前方，保持头部静止。等“实时诊断”显示“静止跟踪中”，按`Ctrl+Alt+R`重新居中。
4. 把窗口拖到虚拟屏A，或用`Win+Shift+←`和`Win+Shift+→`移动当前窗口。用完按`Ctrl+Alt+Q`，程序会先尝试移回窗口，再回收本次创建的虚拟屏。

<p align="center"><img src="docs/images/控制台.png" width="800" alt="WinUI 3控制台中的连接状态、工作区与画面设置"></p>

## 显示排列

在“空间桌面”选择虚拟屏数量，再打开“显示排列”。拖动蓝色屏幕，把一条边贴到相邻屏幕上，点击“应用排列”。灰色屏幕表示原有显示器。

<p align="center"><img src="docs/images/布局.png" width="800" alt="显示排列中GT与四块虚拟屏的相对位置"></p>

| 想调整的内容 | 操作 |
| --- | --- |
| 鼠标跨屏的方向 | 拖动屏幕改变Windows排列。相邻边要有一段相接，不能只碰到角点 |
| 转头时看到的屏幕位置 | 默认开启“同步空间布局”，应用排列时以A屏为中心计算角度。关闭后可以单独调整左右和上下角度 |
| 眼镜里的画面大小 | 宽度和观看距离均可设为0.2至50米。增大宽度或缩短距离可以放大画面 |
| 每块屏的分辨率和刷新率 | 选择1920×1080、2560×1440、3840×2160或自定义宽高。刷新率可选60Hz、90Hz、120Hz |

排列、角度、尺寸和距离可以在运行中调整。修改屏幕数量、分辨率、刷新率或输出方式前，请先停止空间桌面。启动后，“显示排列”会显示Windows实际采用的模式。

只有GT一块活动显示器时，A屏会成为主屏。控制台和已打开的普通窗口会自动移到A屏，停止后恢复GT。另有内屏或外接显示器时，保留原主屏，还可以选择“GT全屏及实屏预览”，在电脑上同步查看眼镜里的画面。详见[多屏排列与窗口管理](docs/Displays.md)。

## 画面与刷新率

以4K虚拟屏和1080p的GT为例，Windows.Graphics.Capture按3840×2160捕获桌面。GPU保留完整的4K纹理，根据GT最新的3DoF姿态采样当前视野，再输出1920×1080画面。放大桌面后，可以从下图的小字和细竖线看出两种处理方式的差别。

| GT-Zone直接采样4K原图 | 先把整屏缩到1080p再放大 |
| --- | --- |
| ![直接采样4K纹理的局部](docs/images/direct-4k.png) | ![整屏先缩至1080p再放大的局部](docs/images/scaled-1080p.png) |

只要有一块虚拟屏设为120Hz，启动时就会检查GT是否支持当前分辨率下的120Hz输出，必要时临时切换刷新率。

“设置→GT优先渲染”默认开启。使用120Hz时，GT-Zone优先为眼镜提交画面。时间不够时会跳过当次实屏预览。停止空间桌面后可以关闭这个选项。

在“实时诊断”中，虚拟屏帧率表示每秒取到的桌面新帧数，“GT输出”显示渲染提交帧率，“DXGI呈现”显示Windows报告的呈现帧率。桌面静止时，捕获帧率可能很低，转头时视角仍会更新。游戏、捕获和眼镜输出的实际帧率取决于各自的负载。

## 阅读与追踪

在“头部追踪→响应与稳定性”中调整。首次启动沿用六轴追踪，新增选项默认关闭，调整后立即生效。

| 使用场景 | 建议 |
| --- | --- |
| 看文档时小字轻微发颤 | 将“阅读防抖”调到“中”。可单独关闭“阅读保持”，比较缓慢滚动视线时的跟随感 |
| 转头停下后画面回弹 | 开启“自适应运动预测”。如果仍有回弹，逐步降低运动预测毫秒数 |
| 戴久后正前方偏移 | 先做[传感器校准](docs/GT.md#传感器校准)，再试“静止零偏修正”。磁力计可选，校准通过后仍需手动开启 |
| 想比较两种渲染时机 | 切换“渲染前取姿态”，在“实时诊断→追踪与延迟”查看HID收包至Present的耗时 |

## 快捷键与托盘

| 快捷键 | 操作 |
| --- | --- |
| `Ctrl+Alt+P` | 显示或隐藏控制台 |
| `Ctrl+Alt+R` | 以当前朝向重新居中 |
| `Ctrl+Alt+Q` | 停止空间桌面，保留控制台 |
| `Esc` | 输出窗口处于前台时停止空间桌面 |

关闭控制台时，选“最小化”可让空间桌面继续运行，选“完全退出”会先停止空间桌面。勾选“不再提示”后，可在“设置→关闭控制台时”改回“每次询问”。右键单击任务栏通知区域的GT-Zone图标，可以重新打开控制台或退出程序。

## 设置与更新

- 主题和语言默认跟随系统，可单独选择浅色或深色模式，以及简体中文、繁體中文或English。切换后立即生效。
- 安装和卸载向导始终跟随Windows显示语言。简体中文和繁体中文系统使用对应中文界面，其他系统使用英文。
- 默认每次启动时检查更新，之后每小时检查一次，最小化到托盘后仍会检查。在“关于”中可以关闭自动检查、手动检查或查看发行说明。发现新版后由你选择是否下载安装。

<details>
<summary>查看深色模式下的设置页</summary>

<p align="center"><img src="docs/images/设置.png" width="800" alt="深色模式下的主题、语言、GT优先渲染和关闭控制台选项"></p>

</details>

## 常见问题

| 现象 | 处理方法 |
| --- | --- |
| 眼镜有画面，启动按钮却是灰色 | 确认GT独立显示，并在“实时诊断”检查USB接口、更新率和最近收包时间。只有视频信号时无法启动 |
| 提示GT不支持120Hz | 先停止空间桌面，把所有虚拟屏都改为60Hz，再重新启动 |
| 新窗口被GT全屏画面遮住 | 默认会将GT上的普通窗口移到A屏。可在“空间桌面”点“找回窗口”，或用Windows跨屏快捷键手动移回 |
| 转头后画面倾斜或中心偏移 | 确认眼镜仍处于Follow模式，坐正并保持头部静止，再按`Ctrl+Alt+R`。详见[头部追踪与校正](docs/GT.md) |
| 停下时画面回弹或文字抖动 | 见[阅读与追踪](#阅读与追踪)。关闭阅读防抖后，原来的“静止稳像强度”重新生效 |

[反馈问题](https://github.com/Roylyl/GT-Zone/issues)时，请注明GT固件、屏幕排列、分辨率和刷新率，并附上复现步骤。可从“关于→导出日志”保存CSV。设置和日志保存在`%LOCALAPPDATA%\GT-Zone`，卸载后保留。

## 从源码构建

安装Visual Studio 2022的MSVC x64工具和包含C++/WinRT的Windows SDK。在仓库根目录打开PowerShell 7，运行以下命令。

```powershell
.\build.ps1 app
```

首次构建会从NuGet获取Windows App SDK 1.8组件，缓存到`obj\winui`。编译完成后运行`bin\GT-Zone.exe`。生成安装包还需要NSIS 3和x86-unicode版StdUtils插件，可通过`GTZONE_MAKENSIS`和`GTZONE_STDUTILS`指定对应文件路径。

| 命令 | 用途 |
| --- | --- |
| `.\build.ps1 imu` | 构建原始IMU录制、回放和校准工具 |
| `.\tools\Build-Installer.ps1` | 使用已编译的应用在`dist`生成安装包，保留本机安装 |
| `.\build.ps1 release` | 重新编译打包，卸载本机已安装的GT-Zone，再将新安装包复制到桌面 |

## 开源许可与致谢

GT-Zone采用[MIT许可证](LICENSE)。

- 磁场数据解析、阅读保持和姿态预测的设计参考了Akshay Reddy Gujjula的[RayNeo Spatial](https://github.com/AkshayReddyGujjula/Rayneo-Spatial-App/tree/main/src/imu)（[Apache-2.0](https://github.com/AkshayReddyGujjula/Rayneo-Spatial-App/blob/main/LICENSE)）。GT-Zone独立实现了校准、融合和滤波。
- WinUI 3使用Windows App SDK。[Microsoft许可条款](LICENSES/WindowsAppSDK.txt)
- GT设备识别和姿态读取参考了[verncat的RayNeo实现](https://github.com/verncat/RayNeo-Air-3S-Pro-OpenVR)和[wheaney的分支](https://github.com/wheaney/RayNeo-Air-3S-Pro-OpenVR)。[许可声明](LICENSES/RayNeo-SDK-MIT.txt)
- Windows扩展屏、画面捕获和空间渲染参考了[Screen-XREAL-1S](https://github.com/nikryden/Screen-XREAL-1S)。[许可声明](LICENSES/Screen-XREAL-1S-MIT.txt)
- 虚拟显示驱动由Cherry的[virtual-display-rs](https://github.com/MolotovCherry/virtual-display-rs)项目提供。

## 捐赠

GT-Zone免费使用，捐赠完全自愿。感谢你支持GT-Zone的开发。

<table>
  <tr>
    <th>微信支付</th>
    <th>支付宝</th>
    <th>AlipayHK</th>
  </tr>
  <tr>
    <td align="center"><a href="src/donation/wechat.jpg"><img src="src/donation/wechat.jpg" width="200" alt="微信支付收款码"></a></td>
    <td align="center"><a href="src/donation/alipay.jpg"><img src="src/donation/alipay.jpg" width="200" alt="支付宝收款码"></a></td>
    <td align="center"><a href="src/donation/alipayhk.jpg"><img src="src/donation/alipayhk.jpg" width="200" alt="AlipayHK收款码"></a></td>
  </tr>
</table>

<a href="https://paypal.me/RoyRoylyl"><img src="https://img.shields.io/badge/PayPal-RoyRoylyl-0070ba?style=flat-square" alt="通过PayPal捐赠"></a>
