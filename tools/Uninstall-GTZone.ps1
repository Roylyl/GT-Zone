param([Parameter(Mandatory)][string]$Location)
$ErrorActionPreference = 'Stop'
$project = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$Location = [IO.Path]::GetFullPath($Location).TrimEnd('\')
$testBuild = $Location -match ('^' + [regex]::Escape("$project\obj\setup-test-") + '[0-9a-f]{32}\\app$')
$app = Join-Path $Location 'GT-Zone.exe'
$uninstaller = Join-Path $Location 'Uninstall GT-Zone.exe'
if ((!$testBuild -and $Location.StartsWith("$project\",[StringComparison]::OrdinalIgnoreCase)) -or
    $Location -eq $project -or !(Test-Path -LiteralPath $app -PathType Leaf) -or
    !(Test-Path -LiteralPath $uninstaller -PathType Leaf)) {
    throw "无法确认正式安装目录或卸载程序，已保留原文件。$Location"
}
foreach ($path in @($app,$uninstaller)) {
    $file = Get-Item -LiteralPath $path -Force
    if ($file.LinkType -or $file.VersionInfo.ProductName -ne 'GT-Zone') {
        throw "无法确认GT-Zone程序身份，已跳过卸载。$path"
    }
}

# A console minimized to the notification area has no Process.MainWindowHandle.
# Address only the verified installation's console, never an output window.
foreach ($process in @(Get-Process -Name 'GT-Zone' -ErrorAction SilentlyContinue | Where-Object Path -eq $app)) {
    if (!('GTZoneShutdown' -as [type])) {
        Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class GTZoneShutdown {
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    static extern IntPtr FindWindow(string cls, string title);
    [DllImport("user32.dll")]
    static extern uint GetWindowThreadProcessId(IntPtr hwnd, out uint pid);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    static extern IntPtr SendMessageTimeout(IntPtr hwnd, uint msg, IntPtr w, IntPtr l, uint flags, uint timeout, out UIntPtr result);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    static extern bool PostMessage(IntPtr hwnd, uint msg, IntPtr w, IntPtr l);
    public static void Request(int expected) {
        var h = FindWindow("GT-Zone.Console", null);
        uint pid;
        if(h==IntPtr.Zero || GetWindowThreadProcessId(h,out pid)==0 || pid!=expected) return;
        UIntPtr handled;
        // WM_APP+26 bypasses close preferences. Older versions return zero.
        if(SendMessageTimeout(h,0x801A,IntPtr.Zero,IntPtr.Zero,2,3000,out handled)!=IntPtr.Zero &&
           handled==UIntPtr.Zero && GetWindowThreadProcessId(h,out pid)!=0 && pid==expected)
            PostMessage(h,0x0010,IntPtr.Zero,IntPtr.Zero);
    }
}
'@
    }
    [GTZoneShutdown]::Request($process.Id)
    if (!$process.WaitForExit(12000)) { throw 'GT-Zone未能正常关闭，已停止卸载以保留当前显示布局。' }
}
$result = Start-Process -FilePath $uninstaller -ArgumentList '/S' -WindowStyle Hidden -Wait -PassThru
if ($result.ExitCode) { throw "GT-Zone卸载器返回$($result.ExitCode)。" }
$deadline = [DateTime]::UtcNow.AddSeconds(15)
while ((Test-Path -LiteralPath $app) -or (Test-Path -LiteralPath $uninstaller)) {
    if ([DateTime]::UtcNow -gt $deadline) { throw "本地GT-Zone尚未卸载完成。$Location" }
    Start-Sleep -Milliseconds 200
}
if (!$testBuild) { Write-Host "已卸载本地GT-Zone，保留用户配置。$Location" }
