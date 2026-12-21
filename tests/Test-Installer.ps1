# Run after building GT-Zone. Never execute the production installer here.
param([string]$ReleaseInstaller)
$ErrorActionPreference = 'Stop'
$project = Split-Path -Parent $PSScriptRoot
$root = Join-Path $project ('obj\setup-test-' + [guid]::NewGuid().ToString('N'))
$setup = Join-Path $root 'GT-Zone-Installer-Test.exe'
$app = Join-Path $root 'app\GT-Zone.exe'
$helperDir = Join-Path $root 'GT-Zone Driver Helper'
$helper = Join-Path $helperDir 'GTZoneDriver.exe'
$driverPackage = Join-Path $helperDir 'GT-Tool-Package.exe'
$uninstaller = Join-Path $root 'app\Uninstall GT-Zone.exe'
$links = @('Desktop', 'Start') | ForEach-Object { Join-Path $root "$_\GT-Zone.lnk" }

if (-not ('GTZoneWizard' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Text;
using System.Runtime.InteropServices;
using System.Xml;

public static class GTZoneWizard {
    [DllImport("kernel32")] public static extern ushort GetUserDefaultUILanguage();
    [DllImport("kernel32", CharSet=CharSet.Unicode)] static extern IntPtr LoadLibraryEx(string path, IntPtr h, uint flags);
    [DllImport("kernel32", CharSet=CharSet.Unicode)] static extern IntPtr FindResource(IntPtr h, IntPtr name, IntPtr type);
    [DllImport("kernel32")] static extern IntPtr LoadResource(IntPtr h, IntPtr info);
    [DllImport("kernel32")] static extern IntPtr LockResource(IntPtr res);
    [DllImport("kernel32")] static extern int SizeofResource(IntPtr h, IntPtr info);
    [DllImport("kernel32")] static extern bool FreeLibrary(IntPtr h);
    public static string Level(string path) {
        var module = LoadLibraryEx(path, IntPtr.Zero, 0x22); // data + resource image, no execution
        if (module == IntPtr.Zero) throw new Exception("Cannot read " + path);
        try {
            var info = FindResource(module, (IntPtr)1, (IntPtr)24);
            int length = SizeofResource(module, info);
            if (length == 0) throw new Exception("Missing RT_MANIFEST in " + path);
            var data = new byte[length];
            Marshal.Copy(LockResource(LoadResource(module, info)), data, 0, length);
            var doc = new XmlDocument();
            doc.LoadXml(Encoding.UTF8.GetString(data).Trim('\uFEFF','\0'));
            return doc.SelectSingleNode("//*[local-name()='requestedExecutionLevel']/@level").Value;
        } finally { FreeLibrary(module); }
    }

    delegate bool Visit(IntPtr hwnd, IntPtr arg);
    [DllImport("user32")] static extern bool EnumChildWindows(IntPtr parent, Visit visit, IntPtr arg);
    [DllImport("user32")] static extern IntPtr GetDlgItem(IntPtr dlg, int id);
    [DllImport("user32", CharSet=CharSet.Unicode)] static extern IntPtr FindWindowEx(IntPtr parent,IntPtr previous,string cls,string title);
    [DllImport("user32")] static extern uint GetWindowThreadProcessId(IntPtr hwnd, out int pid);
    [DllImport("user32")] static extern bool IsWindowEnabled(IntPtr hwnd);
    [DllImport("user32", CharSet=CharSet.Unicode)] static extern IntPtr SendMessageTimeout(IntPtr h,int msg,IntPtr w,StringBuilder l,int flags,int ms,out IntPtr result);
    [DllImport("user32", CharSet=CharSet.Unicode)] static extern bool PostMessage(IntPtr h,int msg,IntPtr w,IntPtr l);

    static string Read(IntPtr control, int message, out int result) {
        var text = new StringBuilder(128);
        IntPtr value;
        if (SendMessageTimeout(control,message,(IntPtr)(message==13?128:0),text,2,1000,out value)==IntPtr.Zero)
            throw new Exception("Installer control did not respond");
        result = value.ToInt32();
        return text.ToString();
    }

    // MUI2 uses a nested dialog for page-specific controls. Advance only
    // a recognized page of the child process, without focus or key injection.
    public static string Advance(int pid, int step, string[] labels) {
        IntPtr dlg=IntPtr.Zero;
        while ((dlg=FindWindowEx(IntPtr.Zero,dlg,"#32770",null))!=IntPtr.Zero) {
            int owner;
            GetWindowThreadProcessId(dlg,out owner);
            if (owner!=pid) continue;
            var next = GetDlgItem(dlg,1);
            if (next==IntPtr.Zero || !IsWindowEnabled(next)) continue;
            string title=Read(next,13,out _);
            if (!title.Replace("&","").StartsWith(labels[step], StringComparison.Ordinal)) continue;
            if (step==0 || step==4) {
                string heading=labels[step==0 ? 7 : 8];
                bool found=false;
                EnumChildWindows(dlg, (ctrl, arg) => {
                    found=Read(ctrl,13,out _)==heading;
                    return !found;
                }, IntPtr.Zero);
                if (!found) continue;
                title += " [" + heading + "]";
            }
            if (step==2) {
                int shortcut=-1, start=-1;
                EnumChildWindows(dlg, (ctrl, arg) => {
                    string t=Read(ctrl,13,out _).Replace("&","");
                    if (t==labels[5]) Read(ctrl,0xF0,out shortcut);
                    if (t==labels[6]) Read(ctrl,0xF0,out start);
                    return true;
                }, IntPtr.Zero);
                if (shortcut==-1 || start==-1) continue;
                if (shortcut!=1 || start!=0)
                    throw new Exception($"Unexpected defaults: desktop={shortcut}, launch={start}");
                title += " [desktop=1, launch=0]";
            }
            if (!PostMessage(dlg,0x111,(IntPtr)1,next)) throw new Exception("Wizard navigation failed");
            return title;
        }
        return null;
    }
}
'@
}

if ($ReleaseInstaller) {
    $release = (Resolve-Path -LiteralPath $ReleaseInstaller).Path
    if ([GTZoneWizard]::Level($release) -ne 'requireAdministrator') { throw '正式安装包缺少管理员权限清单。' }
    Write-Output '正式包清单为requireAdministrator，未运行正式安装包。'
}
New-Item -ItemType Directory -Path $root | Out-Null
& (Join-Path $project 'tools\Build-Installer.ps1') -SmokeRoot $root
if ($LASTEXITCODE) { throw "隔离版编译失败 $LASTEXITCODE" }
if ([GTZoneWizard]::Level($setup) -ne 'asInvoker') { throw '只允许运行非提权隔离版。' }

# Use Windows' actual display language for one case. Override the input
# LANGID in the other isolated processes only. Do not change Windows settings.
$cases = @{
    zhCN = @{ Id='4100'; Labels=@('下一步','安装','完成','解除安装','完成','添加桌面快捷方式','安装后打开GT-Zone','欢迎安装GT-Zone','GT-Zone已卸载') }
    zhTW = @{ Id='3076'; Labels=@('下一步','安裝','完成','解除安裝','完成','建立桌面捷徑','安裝後開啟GT-Zone','歡迎安裝GT-Zone','GT-Zone已解除安裝') }
    en   = @{ Id='1033'; Labels=@('Next','Install','Finish','Uninstall','Finish','Create a desktop shortcut','Launch GT-Zone','Welcome to GT-Zone Setup','GT-Zone has been uninstalled') }
}
$lang = [GTZoneWizard]::GetUserDefaultUILanguage()
$system = if ($lang -in 1028,3076,5124,31748) { 'zhTW' } elseif (($lang -band 1023) -eq 4) { 'zhCN' } else { 'en' }
$cases[$system].Id = $null

function Invoke-GTZoneTestWizard([string]$Language,[switch]$Uninstall) {
    $spec = $cases[$Language]
    $params = @{ FilePath=$setup; Environment=@{ GTZONE_TEST_UI_LANG=$spec.Id } }
    $steps = 0..2
    if ($Uninstall) {
        if ([GTZoneWizard]::Level($uninstaller) -ne 'asInvoker') { throw '只允许运行非提权隔离卸载器。' }
        # Run a copy outside the target directory. The NSIS _?= suffix keeps
        # the wizard in this process so we can address its controls by PID.
        $params.FilePath = Join-Path $root 'Uninstall-Test.exe'
        Copy-Item -LiteralPath $uninstaller -Destination $params.FilePath -Force
        $params.ArgumentList = "_?=$(Split-Path -Parent $app)"
        $steps = 3..4
    }
    $process = Start-Process @params -WindowStyle Hidden -PassThru
    try {
        foreach ($step in $steps) {
            $deadline = [DateTime]::UtcNow.AddSeconds(15)
            do {
                Start-Sleep -Milliseconds 100
                if ($process.HasExited) { throw "向导提前退出 $($process.ExitCode)" }
                $page = [GTZoneWizard]::Advance($process.Id, $step, $spec.Labels)
                if ([DateTime]::UtcNow -ge $deadline) { throw "$($Language)向导第$($step)页超时，预期按钮为$($spec.Labels[$step])" }
            } until ($page)
            Write-Output "[$Language] $page"
        }
        if (!$process.WaitForExit(5000) -or $process.ExitCode) { throw '向导未正常结束。' }
    } finally {
        if (!$process.HasExited) { Stop-Process -InputObject $process -Force }
        $process.Dispose()
    }
}

$winuiFiles = @('Microsoft.WindowsAppRuntime.Bootstrap.dll','WindowsAppSDK.txt') | ForEach-Object { Join-Path $root "app\$_" }
function Test-GTZoneDriverFiles([switch]$Downloaded) {
    if (!(Test-Path -LiteralPath $helper -PathType Leaf)) { throw "缺少隔离的驱动服务组件$helper" }
    $packagePresent = Test-Path -LiteralPath $driverPackage -PathType Leaf
    if ($packagePresent -ne $Downloaded.IsPresent) { throw '驱动安装包缓存状态不符合预期。' }
    if ($packagePresent -and (Get-Content -LiteralPath $driverPackage -Raw) -ne 'GT-Zone isolated setup test') {
        throw '隔离测试中只允许使用模拟驱动安装包。'
    }
    $leftovers = Get-ChildItem -LiteralPath $helperDir -Force | Where-Object { $_.FullName -notin @($helper,$driverPackage) }
    if ($leftovers) { throw "服务目录有意外文件$leftovers" }
}

function Test-GTZoneRemoved {
    $remaining = @($links + $winuiFiles + @($app,$uninstaller,$helperDir,$driverPackage) | Where-Object { Test-Path -LiteralPath $_ })
    if ($remaining.Count) { throw "隔离卸载或回滚有残留$remaining" }
}

function Invoke-GTZoneDriverCase([hashtable]$Responses,[int]$Expected,[switch]$Uninstall) {
    $file = $setup
    $arguments = '/S'
    if ($Uninstall) {
        if ([GTZoneWizard]::Level($uninstaller) -ne 'asInvoker') { throw '只允许运行非提权隔离卸载器。' }
        $file = Join-Path $root 'Uninstall-Test.exe'
        Copy-Item -LiteralPath $uninstaller -Destination $file -Force
        $arguments += " _?=$(Split-Path -Parent $app)"
    }
    $process = Start-Process -FilePath $file -ArgumentList $arguments -Environment $Responses -WindowStyle Hidden -PassThru
    try {
        if (!$process.WaitForExit(15000)) { throw '隔离驱动测试超时。' }
        if ($process.ExitCode -ne $Expected) { throw "预期安装程序返回$Expected，实际返回$($process.ExitCode)。" }
    } finally {
        if (!$process.HasExited) { Stop-Process -InputObject $process -Force }
        $process.Dispose()
    }
}

function Test-GTZoneInstallation {
    Test-GTZoneDriverFiles
    foreach ($dependency in $winuiFiles) {
        if (!(Test-Path -LiteralPath $dependency -PathType Leaf)) { throw "缺少WinUI组件 $dependency" }
    }
    Start-Sleep -Milliseconds 350
    if (Get-Process -Name 'GT-Zone' -ErrorAction SilentlyContinue | Where-Object Path -eq $app) {
        throw '完成页未经勾选就启动了GT-Zone。'
    }
    $shell = New-Object -ComObject WScript.Shell
    foreach ($path in $links) {
        if (!(Test-Path -LiteralPath $path) -or $shell.CreateShortcut($path).TargetPath -ne $app) {
            throw "快捷方式不存在或目标错误 $path"
        }
    }
    Add-Type -AssemblyName System.Drawing
    $icons = @($app,$uninstaller) | ForEach-Object { [Drawing.Icon]::ExtractAssociatedIcon($_) }
    $images = $icons | ForEach-Object { $_.ToBitmap() }
    try {
        if ($images[0].Size -ne $images[1].Size) { throw '卸载器图标尺寸不一致。' }
        for ($y=0; $y -lt $images[0].Height; $y++) {
            for ($x=0; $x -lt $images[0].Width; $x++) {
                if ($images[0].GetPixel($x,$y) -ne $images[1].GetPixel($x,$y)) { throw '卸载器图标与应用不一致。' }
            }
        }
    } finally { foreach ($item in $icons + $images) { $item.Dispose() } }
    Write-Output '隔离版安装正常，未自动启动。已解包服务组件，未注册服务或下载驱动。两个快捷方式和卸载器图标已核对。'
}

# These responses only exist in the non-elevated build. Simulate the
# download with a text marker. No service, network or device is used.
try {
    Invoke-GTZoneDriverCase @{ GTZONE_TEST_ENSURE_DRIVER='25' } 25
    Test-GTZoneRemoved
    foreach ($failure in '23','26','28') {
        Invoke-GTZoneDriverCase @{ GTZONE_TEST_ENSURE_DRIVER='20'; GTZONE_TEST_INSTALL_DRIVER=$failure } ([int]$failure)
        Test-GTZoneRemoved
    }
    # Reusing an existing driver must skip download and installation.
    Invoke-GTZoneDriverCase @{ GTZONE_TEST_ENSURE_DRIVER='0'; GTZONE_TEST_INSTALL_DRIVER='28' } 0
    Test-GTZoneDriverFiles
    Invoke-GTZoneDriverCase @{ GTZONE_TEST_REMOVE_DRIVER='24' } 0 -Uninstall
    Test-GTZoneRemoved

    Invoke-GTZoneDriverCase @{ GTZONE_TEST_ENSURE_DRIVER='20' } 0
    Test-GTZoneDriverFiles -Downloaded
    # A managed adapter must not be reinstalled on upgrade.
    Invoke-GTZoneDriverCase @{ GTZONE_TEST_ENSURE_DRIVER='0'; GTZONE_TEST_INSTALL_DRIVER='23' } 0
    Test-GTZoneDriverFiles -Downloaded
    # A failed upgrade must leave the app, helper and cache intact.
    Invoke-GTZoneDriverCase @{ GTZONE_TEST_ENSURE_DRIVER='21' } 21
    Test-GTZoneDriverFiles -Downloaded
    # Busy drivers default to keep. If recording that choice fails, the
    # uninstaller must remain available and a subsequent retry must work.
    Invoke-GTZoneDriverCase @{ GTZONE_TEST_REMOVE_DRIVER='25'; GTZONE_TEST_KEEP_DRIVER='5' } 5 -Uninstall
    Test-GTZoneDriverFiles -Downloaded
    Invoke-GTZoneDriverCase @{ GTZONE_TEST_REMOVE_DRIVER='25' } 0 -Uninstall
    Test-GTZoneRemoved
    Write-Output '模拟驱动下载、安装失败回滚、复用、升级、卸载及缓存清理通过。未运行驱动组件。'
} finally {
    if (Test-Path -LiteralPath $uninstaller) {
        Invoke-GTZoneDriverCase @{ GTZONE_TEST_REMOVE_DRIVER='0' } 0 -Uninstall
    }
}

# Rotate languages to catch an uninstaller reusing the installer's language.
Write-Output "跟随Windows显示语言的测试项为$system"
$languages = @('zhCN','zhTW','en')
for ($i=0; $i -lt $languages.Count; $i++) {
    try {
        Invoke-GTZoneTestWizard $languages[$i]
        Test-GTZoneInstallation
        Invoke-GTZoneTestWizard $languages[($i+1)%$languages.Count] -Uninstall
        Test-GTZoneRemoved
        Write-Output '隔离卸载正常。'
    } finally {
        if ((Test-Path -LiteralPath $uninstaller) -and (Test-Path -LiteralPath $app)) {
            if ([GTZoneWizard]::Level($uninstaller) -ne 'asInvoker') { throw '只允许运行非提权隔离卸载器。' }
            & (Join-Path $project 'tools\Uninstall-GTZone.ps1') -Location (Split-Path $uninstaller)
        }
    }
}
