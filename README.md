<p align="center">
  <img src="src/GT-Zone.svg" width="108" alt="GT-Zone图标">
</p>

<h1 align="center">GT-Zone</h1>

<p align="center">在雷鸟GT眼镜里使用1至4块独立扩展屏，支持3DoF头部追踪、曲面布局和Full SBS双眼显示。</p>

<p align="center">
  <a href="https://github.com/Roylyl/GT-Zone/releases"><img src="https://img.shields.io/badge/version-2.0.0-1677e8?style=flat-square" alt="版本2.0.0"></a>
  <a href="https://github.com/Roylyl/GT-Zone/stargazers"><img src="https://img.shields.io/github/stars/Roylyl/GT-Zone?style=flat-square&amp;logo=github&amp;label=Stars&amp;color=cc8b12" alt="GitHub收藏数"></a>
  <a href="https://github.com/Roylyl/GT-Zone/releases"><img src="https://img.shields.io/github/downloads/Roylyl/GT-Zone/total?style=flat-square&amp;label=Downloads&amp;color=16846c" alt="GitHub各版本发行附件累计下载量"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MITNC--1.0-475569?style=flat-square" alt="MITNC-1.0许可"></a>
  <br>
  <a href="#安装windows版"><img src="https://img.shields.io/badge/platform-Windows%2011%20x64-1677e8?style=flat-square" alt="Windows 11 x64"></a>
  <a href="#安装macos版"><img src="https://img.shields.io/badge/platform-macOS%2014%2B-475569?style=flat-square&amp;logo=apple" alt="macOS 14及以上"></a>
  <a href="docs/GT.md"><img src="https://img.shields.io/badge/RayNeo%20GT-3DoF-1677e8?style=flat-square" alt="雷鸟GT头部追踪"></a>
  <a href="#画面与刷新率"><img src="https://img.shields.io/badge/display-4K%20%2F%20120Hz-475569?style=flat-square" alt="4K虚拟桌面与120Hz刷新率"></a>
</p>

<p align="center">
  <a href="https://github.com/Roylyl/GT-Zone/releases">下载GT-Zone</a> ·
  <a href="#快速入门">安装与连接</a> ·
  <a href="#显示排列">显示排列</a> ·
  <a href="#双眼显示">双眼显示</a> ·
  <a href="#截屏与录屏">录制</a> ·
  <a href="#阅读与追踪">头部追踪</a> ·
  <a href="#快捷键与托盘">快捷键</a> ·
  <a href="#常见问题">常见问题</a> ·
  <a href="#从源码构建">源码构建</a> ·
  <a href="#捐赠">捐赠</a>
</p>

把VS Code放在正前方，浏览器放在右侧。向右转头看文档，转回来继续写代码。Windows和macOS都能在系统显示设置中识别这些扩展屏，鼠标和应用窗口可以直接跨屏移动。

## 快速入门

在[发行页](https://github.com/Roylyl/GT-Zone/releases)按电脑型号选择一个附件。下面列出2.0.0的安装包。Mac用户可打开“苹果菜单→关于本机”，查看“芯片”或“处理器”。

| 电脑 | 运行要求 | 安装包 |
| --- | --- | --- |
| [Windows电脑](#安装windows版) | Windows 11 x64，支持Direct3D 11 | `GT-Zone-2.0.0-Setup-x64.exe` |
| [Apple芯片Mac（M系列）](#安装macos版) | macOS 14及以上，支持Metal | `GT-Zone-2.0.0-macOS-arm64.dmg` |
| [Intel处理器Mac](#安装macos版) | macOS 14及以上，支持Metal | `GT-Zone-2.0.0-macOS-x86_64.dmg` |

准备好雷鸟GT和一根USB-C线。电脑接口与连接线都需要同时支持视频输出和USB数据传输，才能在显示画面的同时读取头部姿态。安装完成后，按[第一次启动](#第一次启动)连接眼镜。

### 安装Windows版

1. 如果旧版正在运行，先停止空间桌面，再右键点击任务栏通知区的GT-Zone图标，选择“退出GT-Zone控制台”。原有Cherry设备、驱动和配置会保留。
2. 双击EXE安装包，在管理员权限提示中选择“是”，按向导完成安装。首次安装虚拟显示驱动时请保持联网。
3. 从桌面快捷方式打开GT-Zone。驱动在“设备管理器→显示适配器”中显示为`GT-Tool`。

<details>
<summary>Windows安装程序如何处理已有的虚拟显示驱动？</summary>

安装程序只请求一次管理员权限。需要新装驱动时，GT-Zone会从`builds.parsec.app`下载原厂安装程序，核对文件和厂商签名后安装微软签名的Parsec VDD 0.45.0.0。整个过程无需手动添加设备，也不会导入证书。

| 安装前的设备状态 | 安装程序的操作 |
| --- | --- |
| 尚未安装Parsec VDD | 自动下载并安装驱动，创建GT-Tool设备 |
| 已有空闲的Parsec VDD 0.45.0.0 | 直接使用原设备，暂时将显示名称改为GT-Tool，卸载时恢复原名 |
| 已有GT-Zone管理的GT-Tool | 在现有设备上完成升级，不重复创建设备 |
| 驱动版本不兼容或设备冲突 | 保留原设备并提示原因。若设备正在使用，请先关闭其他虚拟屏再重试 |

如需检查、重装或卸载驱动，见[Windows驱动管理](#windows驱动管理)。

</details>

### 安装macOS版

1. 如果旧版正在运行，先停止空间桌面，右键点击菜单栏的眼镜图标，选择“退出GT-Zone控制台”。
2. 打开对应芯片的DMG，将左侧的`GT-Zone.app`拖到右侧的“应用程序”文件夹。更新时选择“替换”。安装完成后推出磁盘映像，从“应用程序”启动GT-Zone。Mac版无需安装GT-Tool或Xcode。
3. 在控制台打开“设置→系统权限”，按下表授权。如果系统提示重新打开应用，请完全退出后再启动。

| 权限 | 何时需要 | 用途 |
| --- | --- | --- |
| 屏幕与系统音频录制 | 启动空间桌面时必需 | 采集虚拟屏画面并显示在眼镜中。即使不录视频，也需要这项权限 |
| 辅助功能 | 可选 | 自动移动、找回和恢复其他应用的窗口。未开启时可手动拖动窗口 |

部分系统将这两项列在“隐私与安全”下的“录屏与系统录音”和“系统与App保护覆盖”。后者允许应用控制Mac和其他应用，请按需开启。

两个DMG中的应用均采用本地临时签名，尚未经过Apple公证，首次打开时系统可能会拦截。Mac版通过非公开接口`CGVirtualDisplay`创建扩展屏，系统更新可能影响兼容性。遇到授权或显示问题时，查看[macOS排障](#macos排障)。

### 第一次启动

1. 用USB-C直连GT，在眼镜上选择2D显示和Follow（随行）模式。如果还有其他显示器，Windows按`Win+P`选择“扩展”，macOS在“系统设置→显示器”中将GT设为扩展显示器。
2. 打开“空间桌面”，确认“眼镜”显示分辨率和刷新率，“GT头部追踪”显示更新频率。初次使用可保留默认的一块3840×2160、120Hz虚拟屏。如果GT不支持120Hz，先在“显示排列”中改为60Hz。
3. 点击“启动空间桌面”。坐正并平视前方，静止约3秒后点击“重新居中”，把当前方向设为正前方。Windows默认按`Ctrl+Alt+R`，macOS默认按`⌃⇧R`。
4. 将应用窗口拖到虚拟屏A。Windows还可按`Win+Shift+←`或`Win+Shift+→`跨屏移动当前窗口。需要多块屏幕时，先停止空间桌面，再选择屏幕数量并调整[显示排列](#显示排列)。
5. 用完后点击“停止空间桌面”，或使用[停止快捷键](#快捷键与托盘)。Windows默认按`Ctrl+Alt+Q`，macOS默认按`⌃⇧Q`。GT-Zone会先尝试移回窗口，再回收本次创建的虚拟屏。

只有GT一块活动显示器时，A屏会自动成为主屏。GT-Zone会把控制台移到A屏，并尝试移入其他应用的窗口。停止后GT恢复为主屏。启用了笔记本内屏或其他外接显示器时，原主屏保持不变，还可以选择“GT全屏及实屏预览”。

## 显示排列

在“空间桌面”选择虚拟屏数量，再打开“显示排列”。灰色代表已有显示器，蓝色代表虚拟屏。点选屏幕或下方的A至D标签，即可调整对应屏幕。

<table width="100%">
  <tr>
    <th width="50%" align="center">Windows</th>
    <th width="50%" align="center">macOS</th>
  </tr>
  <tr>
    <td width="50%" align="center" valign="top"><a href="docs/images/布局.png"><img src="docs/images/布局.png" width="100%" alt="Windows显示排列与A屏宽度、距离设置"></a></td>
    <td width="50%" align="center" valign="top"><a href="docs/images/macos-layout.png"><img src="docs/images/macos-layout.png" width="100%" alt="macOS显示排列与虚拟屏参数"></a></td>
  </tr>
</table>

| 想调整的内容 | 操作 |
| --- | --- |
| 鼠标从哪一侧跨屏 | 拖动蓝色屏幕，让相邻屏幕有一段边缘相接，再点“应用排列”。只碰到角点无法跨屏 |
| 转头时看到哪块屏 | 开启“同步空间布局”后，应用排列时以A屏为中心计算角度。关闭后可手动设置左右和上下角度 |
| 宽度和距离 | 拖动滑块，每档0.5米。需要更精细的调整时，在右侧输入数值并按回车，可精确到0.01米。范围均为0.2至50米 |
| 平面或曲面 | 拖动“水平弧度”，0°为平面，最大180°。每块屏独立保存，拖动时即时生效 |
| 桌面分辨率 | 选择1920×1080、2560×1440、3840×2160或填写自定义宽高。启动后可查看系统实际采用的模式 |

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

1. 停止空间桌面。在眼镜上[切换到3D显示](https://www.rayneo.com/en-ca/blogs/news/display-glasses-side-by-side-3d-movies-windows-laptop)，保持Follow模式。
2. 在系统显示器设置中选中GT，选择3840×1080、60Hz。Windows还需确认“活动信号模式”为3840×1080。虚拟屏A可以继续使用3840×2160。
3. 在“空间桌面→显示模式”切到“SBS-3D模式”，按实际瞳距调整滑块。范围为50至80mm，默认64mm。启动空间桌面后，可在“显示排列”里分别调节各屏的观看距离。

<table width="100%">
  <tr>
    <th width="50%" align="center">Windows</th>
    <th width="50%" align="center">macOS</th>
  </tr>
  <tr>
    <td width="50%" align="center" valign="top"><a href="docs/images/控制台.png"><img src="docs/images/控制台.png" width="100%" alt="Windows空间桌面的SBS-3D模式与瞳距设置"></a></td>
    <td width="50%" align="center" valign="top"><a href="docs/images/macos-desktop.png"><img src="docs/images/macos-desktop.png" width="100%" alt="macOS空间桌面的SBS-3D模式与瞳距设置"></a></td>
  </tr>
</table>

立体感来自虚拟屏在空间中的位置，屏幕上的普通网页、游戏和视频仍是原有内容。切回2D时，先停止空间桌面，再把眼镜和控制台都切回2D。各屏会恢复之前的刷新率设置。

## 截屏与录屏

启动空间桌面后，在左侧选择“录制”，或使用[快捷键](#快捷键与托盘)截屏、开始或结束录屏。PNG截图和MP4视频直接保存在桌面。点“打开桌面”即可找到文件。

2D模式录制当前视角。SBS-3D模式默认录制左右眼并排的画面，也可只录左眼或右眼。单眼录屏与2D共用分辨率和帧率设置，默认4K/60fps。

| 显示模式 | 录屏分辨率 | 目标帧率 |
| --- | --- | --- |
| 2D、SBS左眼或右眼 | 1080p（1920×1080）、2K（2560×1440）、4K（3840×2160） | 60、90或120fps |
| SBS双眼（默认） | 固定为3840×1080，左右眼并排 | 固定为60fps |

- SBS模式下，GT和虚拟屏仍以60Hz运行。单眼录屏选择90或120fps时，转头视角可以更频繁地更新，虚拟屏内的游戏、视频等内容每秒最多更新60次。
- SBS模式下，截图默认保存左眼画面（1920×1080），也可选择左右眼并排（3840×1080）。截图选项不影响录屏。
- “录制系统声音”默认开启，采集系统播放的声音，不使用麦克风。视频采用H.264编码，音轨为48kHz双声道AAC。更换播放设备后请重新开始录制。
- 按下录屏快捷键后会短暂显示“准备录屏…”。顶部出现红点和计时后，画面和声音开始写入文件。准备期间再次按快捷键可取消。
- 截屏成功后，视野中央的“已截屏”停留1秒再淡出。macOS上，录制中截屏时顶部计时仍然可见。SBS模式下双眼都能看到这些提示，文件中不会出现提示或计时条。
- 实际录屏帧率取决于渲染和编码速度，GT-Zone不会插帧。若“录制”页的丢帧数持续增加，可在下次录制2D或单眼画面前调低帧率或分辨率。停止空间桌面会自动结束录屏并保存。

## 画面与刷新率

GT-Zone通过USB读取眼镜的3DoF姿态。以4K虚拟屏和1080p的GT输出为例，Windows通过Windows.Graphics.Capture采集桌面，macOS通过ScreenCaptureKit采集。Direct3D 11和Metal都能保留整张3840×2160纹理，按头部姿态直接采样可见区域，再输出1920×1080画面。放大屏幕后，转头就能看到原先在视野外的内容。

<table width="100%">
  <tr>
    <th width="50%" align="center">直接从4K纹理取景</th>
    <th width="50%" align="center">先把整屏缩到1080p再放大</th>
  </tr>
  <tr>
    <td width="50%" align="center" valign="top"><a href="docs/images/direct-4k.png"><img src="docs/images/direct-4k.png" width="100%" alt="直接采样4K纹理的局部"></a></td>
    <td width="50%" align="center" valign="top"><a href="docs/images/scaled-1080p.png"><img src="docs/images/scaled-1080p.png" width="100%" alt="整屏先缩至1080p再放大的局部"></a></td>
  </tr>
</table>

2D模式下，只要有一块虚拟屏设为120Hz，启动时就会检查GT在当前分辨率下能否使用120Hz，必要时临时切换刷新率。“设置”里的“GT优先渲染”和“独立渲染光标”默认开启。即使桌面内容没有变化，光标和头部视角也能独立更新。

macOS版按眼镜的垂直同步节奏渲染。开启“GT优先渲染”后，如果眼镜画面出现长帧，程序会先暂停部分实屏预览。负载持续偏高时，程序会暂时将虚拟屏的画面采集上限调至60fps或30fps，稳定后逐步恢复。此时“实时诊断”会显示采集上限，眼镜的目标刷新率和头部追踪频率保持不变。

<details>
<summary>为什么桌面静止时，捕获帧率低于GT输出帧率？</summary>

“实时诊断”里的虚拟屏帧率只统计新捕获的桌面画面。阅读静止的页面时，GT-Zone可以重复使用上一帧桌面纹理，按当前头部姿态重新渲染。“GT输出”统计每秒提交的帧数。要看实际呈现帧率，Windows查看“DXGI呈现”，macOS查看“Metal呈现”。

“追踪与延迟”分别列出HID收包、A屏取到新帧和光标取样到提交画面的耗时。macOS还会显示“HID收包至Metal呈现”，方便判断画面提交后还等了多久。系统未提供呈现时间时显示“—”。P50是中位数，P95和P99有助于排查偶发卡顿。这些读数不包含眼镜面板发光所需的时间。

</details>

## 阅读与追踪

GT-Zone默认使用六轴追踪。在“头部追踪→响应与稳定性”中调整参数，改动即时生效。

| 使用场景 | 建议 |
| --- | --- |
| 静止看小字时发颤 | “动态稳像”默认开启。仍有抖动时，可把“阅读防抖”设为“中”，再按需要调整“阅读保持” |
| 缓慢转头时跟随不顺 | 保持“动态稳像”开启，持续朝同一方向转头时会减弱滤波。开启“阅读防抖”后，可先降低一档 |
| 转头停下时画面回弹 | 开启“自适应运动预测”，再逐步调低“运动预测”。设为0ms可关闭预测 |
| 低头后抬头，正前方偏移 | 保持“防止零偏误校准”开启。初次接入时先平视并静止约3秒，再点“重新居中” |
| 长时间使用后仍有漂移 | 进行[传感器校准](docs/GT.md#传感器校准)，再尝试“静止零偏修正”。磁力计校准可选，校准通过后仍需手动开启“磁力计防漂移” |

## 快捷键与托盘

两端的5组全局快捷键都只在空间桌面运行时生效。仅打开控制台或启动失败时不占用按键，停止空间桌面时立即释放。

macOS默认使用`Control+Shift`（⌃⇧）。可在“设置→全局快捷键”中改用`Control+Option`（⌃⌥）或关闭全局快捷键。`Control+Option`可能与旁白（VoiceOver）冲突，使用旁白时建议保留默认组合。

| 操作 | Windows | macOS默认 |
| --- | --- | --- |
| 显示或隐藏控制台 | `Ctrl+Alt+P` | `⌃⇧P` |
| 以当前朝向重新居中 | `Ctrl+Alt+R` | `⌃⇧R` |
| 截屏 | `Ctrl+Alt+A` | `⌃⇧A` |
| 开始或结束录屏 | `Ctrl+Alt+S` | `⌃⇧S` |
| 停止空间桌面，保留控制台 | `Ctrl+Alt+Q` | `⌃⇧Q` |

空间桌面运行且输出窗口在前台时，也可以按`Esc`停止。关闭控制台时选择“最小化”，空间桌面会继续运行。

- Windows可右键点击任务栏通知区的GT-Zone图标，重新打开控制台或完全退出。
- macOS可点击菜单栏的眼镜图标打开控制台，右键点击可选择“退出GT-Zone控制台”。

## 设置与更新

- “设置→关闭控制台时”可选每次询问、最小化或完全退出。勾选“不再提示”后，也可以在这里改回每次询问。
- 外观和语言默认跟随系统，也可单独选择浅色或深色模式，以及简体中文、繁體中文或English。Windows安装和卸载向导自动使用系统语言。
- 默认在启动时检查更新，之后每小时检查一次，控制台最小化后继续检查。可在“关于”中关闭自动检查、手动检查或查看发行说明。

<table width="100%">
  <tr>
    <th width="50%" align="center">Windows</th>
    <th width="50%" align="center">macOS</th>
  </tr>
  <tr>
    <td width="50%" align="center" valign="top"><a href="docs/images/设置.png"><img src="docs/images/设置.png" width="100%" alt="Windows设置页中的光标与驱动内存清理选项"></a></td>
    <td width="50%" align="center" valign="top"><a href="docs/images/macos-settings.png"><img src="docs/images/macos-settings.png" width="100%" alt="macOS设置页中的全局快捷键与系统权限"></a></td>
  </tr>
</table>

## Windows驱动管理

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

### 卸载Windows版

在Windows“设置→应用→安装的应用”中找到GT-Zone，选择“卸载”。卸载程序会移除应用、驱动服务和安装缓存，保留个人设置和日志。

- 如果电脑原本就有同版本的Parsec VDD，卸载时恢复原设备名称，保留设备和驱动。
- 如果Parsec VDD由GT-Zone首次安装，卸载时会一并移除。
- 如果设备仍在使用、存在冲突或归属不明，卸载程序不会强制移除或切换驱动。

## 常见问题

### 连接与画面

| 现象 | 处理方法 |
| --- | --- |
| 眼镜有画面，启动按钮却是灰色 | 确认GT独立显示，眼镜和控制台的模式一致。在“实时诊断→设备与画面”检查USB接口、更新率和最近收包时间。若一直收不到姿态，请换用支持数据传输的USB-C线直连 |
| 提示GT不支持120Hz | 停止空间桌面，在“显示排列”中把所有虚拟屏改为60Hz后重新启动 |
| 开启SBS后画面左右错位 | 确认眼镜已切到Full SBS，系统为GT选择了3840×1080、60Hz，控制台也已启用SBS-3D模式 |
| 新窗口被GT全屏画面遮住 | 在“空间桌面”点击“找回窗口”，或开启“自动将GT窗口移到A屏”。macOS需要允许“辅助功能” |
| 转头后画面倾斜或偏移 | 确认眼镜仍处于Follow模式。坐正并保持头部静止，再点击“重新居中”。详见[头部追踪与校正](docs/GT.md) |
| 视频没有系统声音 | 检查“录制系统声音”是否开启。Windows下请确认应用的声音从默认播放设备输出，声音不可用时GT-Zone仍会保存画面。macOS下请检查“屏幕与系统音频录制”权限。更换播放设备后请重新录制 |

### Windows排障

| 现象 | 处理方法 |
| --- | --- |
| 安装时无法下载驱动 | 确认电脑能访问`builds.parsec.app`，然后点击“重试” |
| 控制台显示为兼容界面 | 默认界面使用WinUI 3。缺少[Windows App Runtime 1.8 x64](https://learn.microsoft.com/windows/apps/windows-app-sdk/downloads)时，GT-Zone会使用兼容界面 |
| 无法连接虚拟显示驱动 | 在“设置→虚拟显示驱动”中点击“检查驱动”，必要时[重装驱动](#检查和重装驱动)。如果提示版本冲突，请附上提示内容反馈 |

### macOS排障

| 现象 | 处理方法 |
| --- | --- |
| 系统提示应用与这台Mac不兼容 | 在“关于本机”查看芯片型号。Apple芯片请选择`arm64.dmg`，Intel处理器请选择`x86_64.dmg`，两者都要求macOS 14及以上版本 |
| 提示“请允许屏幕录制后重试” | 在“设置→系统权限”点击“打开系统设置”，为GT-Zone开启“屏幕与系统音频录制”。完全退出后从“应用程序”重新打开 |
| 更新后系统设置仍显示开启，GT-Zone却未显示“已允许” | 确认打开的是“应用程序”中的新版。如果签名身份有变化，请在对应的权限列表中重新添加当前的`GT-Zone.app`，然后重启应用 |
| 能看到虚拟屏，其他应用的窗口却没有移到A屏 | 检查“辅助功能”是否显示“已允许”，再到“空间桌面”点击“找回窗口”。也可以手动拖动窗口 |
| “虚拟显示器”显示“不可用” | 确认系统为macOS 14或更高版本。若系统更新后才出现，请在反馈中注明macOS的具体版本。Mac版不使用Windows的GT-Tool驱动 |
| 提示系统未启用所选的扩展屏、分辨率或刷新率 | 在“系统设置→显示器”关闭镜像，先用一块1920×1080、60Hz虚拟屏启动，再逐步提高分辨率、刷新率或增加屏幕数量 |
| 运行时快捷键与旁白冲突 | 在“设置→全局快捷键”中切回`Control+Shift`或关闭全局快捷键，改用控制台按钮 |

### 诊断与反馈

在“实时诊断→设备与画面”查看GT固件、USB收包和各屏帧率。若转头时偶尔卡顿，切到“追踪与延迟”，对照[画面与刷新率](#画面与刷新率)查看耗时。

两端都可以在“关于→诊断日志”点击“导出日志”保存CSV。Windows的设置和日志位于`%LOCALAPPDATA%\GT-Zone`，macOS的日志位于`~/Library/Logs/GT-Zone`。在Mac访达中按`Command+Shift+G`，粘贴路径即可打开日志目录。

[反馈问题](https://github.com/Roylyl/GT-Zone/issues)时，请注明系统版本、GT固件、显示模式、分辨率和刷新率，并附上复现步骤。

## 从源码构建

[Windows客户端](src)和[macOS客户端](macOS)共用[姿态融合](src/Fusion.inl)、[传感器校准](src/Calibration.h)及[界面词库](src/AppLocale.h)。以下命令均在仓库根目录运行。

### Windows构建

安装Visual Studio 2022的MSVC x64工具和包含C++/WinRT的Windows SDK，打开PowerShell 7运行以下命令。

```powershell
.\build.ps1 app
```

首次构建会从NuGet获取Windows App SDK 1.8组件，缓存到`obj\winui`。编译完成后运行`bin\GT-Zone.exe`。`app`目标只编译应用，测试空间桌面前可通过GT-Zone安装包安装GT-Tool。

生成安装包需要PowerShell 7.2或更高版本、NSIS 3和x86-unicode版StdUtils插件。可通过`GTZONE_MAKENSIS`和`GTZONE_STDUTILS`指定编译器和插件路径。

Windows打包脚本生成单个EXE安装包。构建和打包阶段不下载或捆绑Parsec驱动二进制文件。原厂安装程序由用户电脑在安装时按需获取。

| 命令 | 用途 |
| --- | --- |
| `.\build.ps1 imu` | 构建原始IMU录制、回放和校准工具 |
| `.\build.ps1 panel` | 在离屏窗口中检查三种语言的WinUI控件与设置保存 |
| `.\build.ps1 capture` | 用合成画面检查双眼提示、截屏和录屏 |
| `.\build.ps1 cleanup` | 离线检查驱动清理条件，不注册服务或重启设备 |
| `.\tools\Build-Installer.ps1` | 使用已编译的应用在`dist`生成安装包，保留本机安装 |
| `.\build.ps1 release` | 重新编译打包，卸载本机已安装的GT-Zone，再将新安装包复制到桌面 |

完整的构建目标和参数见[build.ps1](build.ps1)。

### macOS构建

从源码构建需要Xcode 16或更高版本。可以打开[GT-Zone.xcodeproj](macOS/GT-Zone.xcodeproj)，选择`GT-Zone`方案和“My Mac”运行，也可以在终端执行以下命令。

```sh
./build-macos.sh
open build/macOS/Build/Products/Release/GT-Zone.app
```

| [构建命令](build-macos.sh) | 用途 |
| --- | --- |
| `./build-macos.sh` | 生成包含arm64和x86_64两种架构的Release应用 |
| `./build-macos.sh install` | [本机安装](tools/Install-macOS.swift)。停止当前空间桌面，正常退出并替换旧版，保留设置和校准数据。缺少权限时打开设置页 |
| `./build-macos.sh dmg` | [打包DMG](tools/Build-DMG.py)。分别提取arm64和x86_64，在`dist/`生成两个独立安装包，不替换本机应用 |

打包DMG还需安装[uv](https://docs.astral.sh/uv/)。首次打包时，uv会获取`dmgbuild`及其依赖。安装包的版本号取自应用的`Info.plist`。

本机已有开发证书时，可用`GTZONE_SIGN_IDENTITY="Apple Development" ./build-macos.sh install`为安装副本签名。后续更新建议沿用同一签名身份。DMG打包使用单独的临时签名，不会带入本机开发证书。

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
