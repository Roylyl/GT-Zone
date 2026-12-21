<p align="center">
  <img src="src/GT-Zone.svg" width="108" alt="GT-Zone图标">
</p>

<h1 align="center">GT-Zone</h1>

<p align="center">为雷鸟GT打造的Windows空间桌面。支持1至4块独立扩展屏、曲面显示和Full SBS双眼输出。</p>

<p align="center">
  <a href="src/GT-Zone.rc"><img src="https://img.shields.io/badge/version-2.0.0-1677e8?style=flat-square" alt="版本2.0.0"></a>
  <a href="#快速入门"><img src="https://img.shields.io/badge/platform-Windows%2011%20x64-475569?style=flat-square" alt="Windows 11 x64"></a>
  <a href="docs/GT.md"><img src="https://img.shields.io/badge/RayNeo%20GT-3DoF-1677e8?style=flat-square" alt="雷鸟GT头部追踪"></a>
  <a href="#画面与刷新率"><img src="https://img.shields.io/badge/display-4K%20%2F%20120Hz-1677e8?style=flat-square" alt="4K虚拟桌面与120Hz刷新率"></a>
  <a href="#双眼显示"><img src="https://img.shields.io/badge/mode-2D%20%2F%20Full%20SBS-475569?style=flat-square" alt="2D和Full SBS双眼显示"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MITNC--1.0-16846c?style=flat-square" alt="MITNC-1.0许可"></a>
</p>

<p align="center">
  <a href="https://github.com/Roylyl/GT-Zone/releases">下载GT-Zone</a> ·
  <a href="#快速入门">快速入门</a> ·
  <a href="#显示排列">显示排列</a> ·
  <a href="#双眼显示">双眼显示</a> ·
  <a href="#截屏与录屏">录制</a> ·
  <a href="#阅读与追踪">头部追踪</a> ·
  <a href="#快捷键与托盘">快捷键</a> ·
  <a href="#常见问题">常见问题</a> ·
  <a href="#从源码构建">源码构建</a> ·
  <a href="#捐赠">捐赠</a>
</p>

把VS Code放在正前方，浏览器放在右侧。向右转头看文档，转回来继续写代码。每块虚拟屏都能在Windows的“设置→系统→显示”里找到，鼠标和应用窗口可以直接跨屏移动。

## 快速入门

准备一台运行Windows 11 x64、支持Direct3D 11的电脑和一副雷鸟GT。电脑的USB-C接口和连接线都需要支持视频输出与USB数据传输。

### 安装GT-Zone

1. 从[发行页](https://github.com/Roylyl/GT-Zone/releases)下载`GT-Zone-2.0.0-Setup-x64.exe`。只需这一个文件。首次安装驱动时请保持联网。
2. 如果旧版正在运行，先停止空间桌面，再右键点击任务栏通知区的GT-Zone图标，选择“退出GT-Zone控制台”。
3. 双击安装包，在Windows权限提示中选择“是”，按向导完成安装。默认会在桌面创建GT-Zone快捷方式。

安装程序只请求一次管理员权限。需要新装驱动时，GT-Zone会从`builds.parsec.app`自动下载原厂安装程序，核对文件和厂商签名后安装。驱动采用微软签名的Parsec VDD 0.45.0.0，在“设备管理器→显示适配器”中显示为`GT-Tool`。整个过程无需手动添加设备，也不会导入证书。

| 安装前的设备状态 | 安装程序的操作 |
| --- | --- |
| 尚未安装Parsec VDD | 自动下载并安装驱动，创建GT-Tool设备 |
| 已有空闲的Parsec VDD 0.45.0.0 | 直接使用原设备，暂时将显示名称改为GT-Tool，卸载时恢复原名 |
| 已有GT-Zone管理的GT-Tool | 在现有设备上完成升级，不重复创建设备 |
| 驱动版本不兼容或设备冲突 | 保留原设备并提示原因。若设备正在使用，请先关闭其他虚拟屏再重试 |

从旧版升级时，无需卸载Cherry。GT-Zone不会改动原有的Cherry设备、驱动或配置。

控制台使用WinUI 3。缺少[Windows App Runtime 1.8 x64](https://learn.microsoft.com/windows/apps/windows-app-sdk/downloads)时，程序会使用兼容界面。

### 第一次启动

1. 用USB-C直连GT，先选2D显示和Follow（随行）模式。电脑还启用了其他显示器时，按`Win+P`选择“扩展”。
2. 打开“空间桌面”，确认“眼镜”显示分辨率和刷新率，“GT头部追踪”显示更新频率。首次启动默认创建一块3840×2160、120Hz的虚拟屏。
3. 点击“启动空间桌面”。坐正并平视前方，静止约3秒，按`Ctrl+Alt+R`把当前方向设为正前方。
4. 将应用窗口拖到虚拟屏A，或按`Win+Shift+←`、`Win+Shift+→`跨屏移动当前窗口。结束时按`Ctrl+Alt+Q`，GT-Zone会先尝试移回窗口，再回收本次创建的虚拟屏。

只有GT一块活动显示器时，A屏会自动成为主屏，控制台和已打开的普通窗口也会移到A屏。停止后，GT恢复为主屏。启用了笔记本内屏或外接显示器时，原主屏保持不变，还可以选择“GT全屏及实屏预览”。

## 显示排列

在“空间桌面”选择虚拟屏数量，再打开“显示排列”。灰色代表已有显示器，蓝色代表虚拟屏。点选屏幕或下方的A至D标签，即可调整对应屏幕。

<p align="center"><img src="docs/images/布局.png" width="800" alt="显示排列中A屏的宽度、距离滑块及数值输入框"></p>

| 想调整的内容 | 操作 |
| --- | --- |
| 鼠标从哪一侧跨屏 | 拖动蓝色屏幕，让相邻屏幕有一段边缘相接，再点“应用排列”。只碰到角点无法跨屏 |
| 转头时看到哪块屏 | 开启“同步空间布局”后，应用排列时以A屏为中心计算角度。关闭后可手动设置左右和上下角度 |
| 宽度和距离 | 拖动滑块，每档0.5米。需要更精细的调整时，在右侧输入数值并按回车，可精确到0.01米。范围均为0.2至50米 |
| 平面或曲面 | 拖动“水平弧度”，0°为平面，最大180°。每块屏独立保存，拖动时即时生效 |
| 桌面分辨率 | 选择1920×1080、2560×1440、3840×2160或填写自定义宽高。启动后可查看Windows实际采用的模式 |

想放大画面，可以增加宽度或缩短距离。曲面屏的宽度按展开后的长度计算，距离从眼睛量到屏幕中心。例如，输入宽度2.40米、距离1.50米，再把水平弧度调到92°，屏幕两端和中心到眼睛的距离就基本相同。

运行中可以调整排列、角度、尺寸、距离和弧度。更改屏幕数量、分辨率、刷新率或输出模式前，请先停止空间桌面。[多屏排列与窗口管理](docs/Displays.md)

## 双眼显示

优先考虑刷新率时选2D模式。想看出多块屏幕之间的远近差异时选SBS-3D模式，GT-Zone会分别渲染左右眼的视角。两种模式都支持平面屏和曲面屏。

| 项目 | 2D模式 | SBS-3D模式 |
| --- | --- | --- |
| GT全屏输出 | 使用GT当前显示分辨率 | Full SBS，3840×1080，左右眼各1920×1080 |
| 虚拟屏刷新率 | 每屏可选60Hz、90Hz或120Hz | GT及所有虚拟屏均为60Hz |
| 实屏预览 | 当前视角 | 左眼视角 |

### 切换到Full SBS

1. 按`Ctrl+Alt+Q`停止空间桌面。在眼镜上[切换到3D显示](https://www.rayneo.com/en-ca/blogs/news/display-glasses-side-by-side-3d-movies-windows-laptop)，保持Follow模式。
2. 在Windows的“设置→系统→显示”中选中GT，确认显示分辨率和活动信号均为3840×1080。虚拟屏A可以继续使用3840×2160。
3. 在“空间桌面→显示模式”切到“SBS-3D模式”，按实际瞳距调整滑块。范围为50至80mm，默认64mm。启动空间桌面后，可在“显示排列”里分别调节各屏的观看距离。

<p align="center"><img src="docs/images/控制台.png" width="800" alt="GT-Zone控制台中的SBS-3D模式开关与瞳距滑块"></p>

立体感来自虚拟屏在空间中的位置，屏幕上的普通网页、游戏和视频仍是原有内容。切回2D时，先停止空间桌面，再把眼镜和控制台都切回2D。各屏会恢复之前的刷新率设置。

## 截屏与录屏

启动空间桌面后，在左侧选择“录制”，或按`Ctrl+Alt+A`截屏、`Ctrl+Alt+S`开始或结束录屏。PNG截图和MP4视频直接保存在Windows桌面。点“打开桌面”即可找到文件。

2D模式录制当前视角。SBS-3D模式默认录制左右眼并排的画面，也可只录左眼或右眼。单眼录屏与2D共用分辨率和帧率设置，默认4K/60fps。

| 显示模式 | 录屏分辨率 | 目标帧率 |
| --- | --- | --- |
| 2D、SBS左眼或右眼 | 1080p（1920×1080）、2K（2560×1440）、4K（3840×2160） | 60、90或120fps |
| SBS双眼（默认） | 固定为3840×1080，左右眼并排 | 固定为60fps |

- SBS模式下，GT和虚拟屏仍以60Hz运行。单眼录屏选择90或120fps时，转头视角可以更频繁地更新，虚拟屏内的游戏、视频等内容每秒最多更新60次。
- SBS模式下，截图默认保存左眼画面（1920×1080），也可选择左右眼并排（3840×1080）。截图选项不影响录屏。
- “录制系统声音”默认开启，采集Windows默认播放设备的声音，不使用麦克风。视频采用H.264编码，音轨为48kHz双声道AAC。更换播放设备后请重新开始录制。
- 按下录屏快捷键后会短暂显示“准备录屏…”。顶部出现红点和计时后，画面和声音开始写入文件。准备期间再次按快捷键可取消。
- 截屏成功后，视野中央的“已截屏”停留1秒再淡出。SBS模式下双眼都能看到这些提示，文件中不会出现提示或计时条。
- 实际录屏帧率取决于渲染和编码速度，GT-Zone不会插帧。若“录制”页的丢帧数持续增加，可在下次录制2D或单眼画面前调低帧率或分辨率。停止空间桌面会自动结束录屏并保存。

## 画面与刷新率

GT-Zone通过USB读取眼镜的3DoF姿态。以4K虚拟屏和1080p的GT输出为例，Windows.Graphics.Capture按3840×2160捕获桌面，GPU保留整张4K纹理，按头部姿态直接采样可见区域，再输出1920×1080画面。放大屏幕后，转头就能看到原先在视野外的内容。

| 直接从4K纹理取景 | 先把整屏缩到1080p再放大 |
| --- | --- |
| ![直接采样4K纹理的局部](docs/images/direct-4k.png) | ![整屏先缩至1080p再放大的局部](docs/images/scaled-1080p.png) |

2D模式下，只要有一块虚拟屏设为120Hz，启动时就会检查GT在当前分辨率下能否使用120Hz，必要时临时切换刷新率。“设置”里的“GT优先渲染”和“独立渲染光标”默认开启。渲染时间不足时，程序会跳过当次实屏预览。桌面内容没有更新时，光标和头部视角仍可独立更新。

<details>
<summary>为什么桌面静止时，捕获帧率低于GT输出帧率？</summary>

“实时诊断”里的虚拟屏帧率只统计新捕获的桌面画面。阅读静止的页面时，GT-Zone可以重复使用上一帧桌面纹理，按当前头部姿态重新渲染。“GT输出”统计每秒提交的帧数，“DXGI呈现”显示Windows能提供的实际呈现统计。

“追踪与延迟”分别列出HID收包、A屏取到新帧和光标取样到提交画面的耗时。P50是中位数，P95和P99有助于排查偶发卡顿。这些读数不包含眼镜面板发光所需的时间。

</details>

## 阅读与追踪

GT-Zone默认使用六轴追踪。在“头部追踪→响应与稳定性”中调整参数，改动即时生效。

| 使用场景 | 建议 |
| --- | --- |
| 静止看小字时发颤 | “动态稳像”默认开启。仍有抖动时，可把“阅读防抖”设为“中”，再按需要调整“阅读保持” |
| 缓慢转头时跟随不顺 | 保持“动态稳像”开启，持续朝同一方向转头时会减弱滤波。开启“阅读防抖”后，可先降低一档 |
| 转头停下时画面回弹 | 开启“自适应运动预测”，再逐步调低“运动预测”。设为0ms可关闭预测 |
| 低头后抬头，正前方偏移 | 保持“防止零偏误校准”开启。初次接入时先平视并静止约3秒，再按`Ctrl+Alt+R` |
| 长时间使用后仍有漂移 | 进行[传感器校准](docs/GT.md#传感器校准)，再尝试“静止零偏修正”。磁力计校准可选，校准通过后仍需手动开启“磁力计防漂移” |

## 快捷键与托盘

| 快捷键 | 操作 |
| --- | --- |
| `Ctrl+Alt+P` | 显示或隐藏控制台 |
| `Ctrl+Alt+R` | 以当前朝向重新居中 |
| `Ctrl+Alt+A` | 截屏 |
| `Ctrl+Alt+S` | 开始或结束录屏 |
| `Ctrl+Alt+Q` | 停止空间桌面，保留控制台 |
| `Esc` | 输出窗口处于前台时停止空间桌面 |

截屏和录屏快捷键只在空间桌面运行时启用。关闭控制台时选“最小化”，可让空间桌面继续运行。右键单击任务栏通知区域的GT-Zone图标，可以重新打开控制台或完全退出。

## 设置与更新

- “设置→关闭控制台时”可选每次询问、最小化或完全退出。勾选“不再提示”后，也可以在这里改回每次询问。
- 外观和语言默认跟随系统，也可单独选择浅色或深色模式，以及简体中文、繁體中文或English。安装和卸载向导自动使用系统语言。
- 默认在启动时检查更新，之后每小时检查一次，最小化到托盘后继续检查。可在“关于”中关闭自动检查、手动检查或查看发行说明。

<details>
<summary>查看深色模式下的设置页</summary>

<p align="center"><img src="docs/images/设置.png" width="800" alt="深色模式下的设置页，包含光标与驱动内存清理选项"></p>

</details>

### 检查和重装驱动

打开“设置→虚拟显示驱动”即可查看“驱动状态”。如果空间桌面提示无法连接驱动，先停止空间桌面，再点击“检查驱动”刷新状态。检查不会改动驱动。

需要修复时，先关闭正在使用虚拟屏的应用，再点击“重装驱动”并确认管理员权限。已有兼容设备时，GT-Zone会在原设备上重新应用驱动。需要重新安装原厂程序时，优先使用已校验的本地缓存，缺少安装文件时自动联网获取。

### 临时显示模式与驱动清理

安装时会注册按需启动的系统服务。启动空间桌面时，服务为虚拟屏设置所需的分辨率和刷新率。停止后回收本次创建的虚拟屏及临时显示模式，日常使用无需以管理员身份运行控制台。

Parsec VDD提供5个自定义显示模式槽位。GT-Zone优先复用已有的相同模式，只在空位写入新配置，保留用户原有设置。空位不足时，可以让多块屏使用相同的分辨率和刷新率，减少所需的模式数量。

| 清理方式 | 停止空间桌面后的操作 |
| --- | --- |
| 智能（256MiB），默认 | 驱动宿主的私有提交量持续达到256MiB时，重启空闲的GT-Tool设备 |
| 每次停止后 | 跳过内存阈值判断，确认设备空闲后重启 |
| 关闭 | 释放画面资源、回收虚拟屏并恢复原显示布局 |

还有其他虚拟屏在使用该驱动、无法确认驱动空闲或原布局尚未恢复时，程序会跳过重启。导出日志后，查找`driver`记录可查看清理前后的内存占用或跳过原因。

### 卸载GT-Zone

在Windows“设置→应用→安装的应用”中找到GT-Zone，选择“卸载”。卸载程序会移除应用、驱动服务和安装缓存，保留个人设置和日志。

- 如果电脑原本就有同版本的Parsec VDD，卸载时恢复原设备名称，保留设备和驱动。
- 如果Parsec VDD由GT-Zone首次安装，卸载时会一并移除。
- 如果设备仍在使用、存在冲突或归属不明，卸载程序不会强制移除或切换驱动。

## 常见问题

| 现象 | 处理方法 |
| --- | --- |
| 眼镜有画面，启动按钮却是灰色 | 确认GT独立显示，眼镜和控制台的模式一致。在“实时诊断”检查USB接口、更新率和最近收包时间 |
| 安装时无法下载驱动 | 确认电脑能访问`builds.parsec.app`，然后点击“重试” |
| 无法连接虚拟显示驱动 | 在“设置→虚拟显示驱动”中点击“检查驱动”，必要时[重装驱动](#检查和重装驱动)。如果提示版本冲突，请附上提示内容反馈 |
| 提示GT不支持120Hz | 停止空间桌面，把所有虚拟屏改为60Hz后重新启动 |
| 新窗口被GT全屏画面遮住 | 在“空间桌面”点击“找回窗口”，或开启“自动将GT窗口移到A屏” |
| 转头后画面倾斜或偏移 | 确认眼镜仍处于Follow模式。坐正并保持头部静止，再按`Ctrl+Alt+R`。详见[头部追踪与校正](docs/GT.md) |
| 视频没有系统声音 | 检查“录制系统声音”是否开启，确认应用声音从Windows默认播放设备输出。声音不可用时，GT-Zone仍会保存画面 |

[反馈问题](https://github.com/Roylyl/GT-Zone/issues)时，请注明GT固件、显示模式、分辨率和刷新率，并附上复现步骤。可从“关于→导出日志”保存CSV。设置和日志位于`%LOCALAPPDATA%\GT-Zone`。

## 从源码构建

安装Visual Studio 2022的MSVC x64工具和包含C++/WinRT的Windows SDK。在仓库根目录打开PowerShell 7，运行以下命令。

```powershell
.\build.ps1 app
```

首次构建会从NuGet获取Windows App SDK 1.8组件，缓存到`obj\winui`。编译完成后运行`bin\GT-Zone.exe`。`app`目标只编译应用，测试空间桌面前可通过GT-Zone安装包安装GT-Tool。

生成安装包需要PowerShell 7.2或更高版本、NSIS 3和x86-unicode版StdUtils插件。可通过`GTZONE_MAKENSIS`和`GTZONE_STDUTILS`指定编译器和插件路径。

GT-Zone仅发布一个EXE安装包。构建和打包阶段不下载或捆绑Parsec驱动二进制文件。原厂安装程序由用户电脑在安装时按需获取。

| 命令 | 用途 |
| --- | --- |
| `.\build.ps1 imu` | 构建原始IMU录制、回放和校准工具 |
| `.\build.ps1 panel` | 在离屏窗口中检查三种语言的WinUI控件与设置保存 |
| `.\build.ps1 capture` | 用合成画面检查双眼提示、截屏和录屏 |
| `.\build.ps1 cleanup` | 离线检查驱动清理条件，不注册服务或重启设备 |
| `.\tools\Build-Installer.ps1` | 使用已编译的应用在`dist`生成安装包，保留本机安装 |
| `.\build.ps1 release` | 重新编译打包，卸载本机已安装的GT-Zone，再将新安装包复制到桌面 |

完整的构建目标和参数见[build.ps1](build.ps1)。

## 许可与致谢

从1.2.0起，GT-Zone自有代码采用[MIT + NO CLAUDE（MITNC-1.0）](LICENSE)源码可用许可。除条款列明的Anthropic及相关方外，个人和企业可按许可使用、修改、分发和商用。再分发时须保留版权声明、许可声明和第2条限制。此前按MIT发布的版本及第三方组件沿用各自的许可。

- 磁场数据解析、阅读保持和姿态预测的设计参考了Akshay Reddy Gujjula的[RayNeo Spatial](https://github.com/AkshayReddyGujjula/Rayneo-Spatial-App/tree/main/src/imu)（[Apache-2.0](https://github.com/AkshayReddyGujjula/Rayneo-Spatial-App/blob/main/LICENSE)）。GT-Zone独立实现了校准、融合和滤波。
- WinUI 3使用Windows App SDK。[Microsoft许可条款](LICENSES/WindowsAppSDK.txt)
- GT设备识别和姿态读取参考了[verncat的RayNeo实现](https://github.com/verncat/RayNeo-Air-3S-Pro-OpenVR)和[wheaney的分支](https://github.com/wheaney/RayNeo-Air-3S-Pro-OpenVR)。[许可声明](LICENSES/RayNeo-SDK-MIT.txt)
- Windows扩展屏、画面捕获和空间渲染参考了[Screen-XREAL-1S](https://github.com/nikryden/Screen-XREAL-1S)。[许可声明](LICENSES/Screen-XREAL-1S-MIT.txt)
- GT-Tool的驱动控制接口参考了[nomi-san/parsec-vdd](https://github.com/nomi-san/parsec-vdd)的MIT许可源码。Parsec VDD驱动由Parsec提供，适用原厂许可。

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
