param([Parameter(Mandatory)][string]$Installer)
$ErrorActionPreference = 'Stop'
$project = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$package = Get-Item -LiteralPath $Installer
if ($package.DirectoryName -ne "$project\dist" -or $package.Name -notmatch '^GT-Zone-\d+\.\d+\.\d+-Setup-x64\.exe$' -or
    $package.VersionInfo.ProductName -ne 'GT-Zone') { throw '未找到本项目生成的GT-Zone安装包。' }

$desktop = [Environment]::GetFolderPath([Environment+SpecialFolder]::DesktopDirectory)
if (!$desktop -or !(Test-Path -LiteralPath $desktop -PathType Container)) { throw '无法定位Windows桌面。' }
$destination = Join-Path $desktop $package.Name
if ((Test-Path -LiteralPath $destination) -and ((Get-Item -LiteralPath $destination -Force).LinkType -or
    (Get-Item -LiteralPath $destination).VersionInfo.ProductName -ne 'GT-Zone')) {
    throw "桌面已存在同名的其他文件，已保留原文件。新包位于$($package.FullName)"
}

function Get-GTZoneInstallation {
    $roots = 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall',
             'HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall',
             'HKCU:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall'
    $locations = @()
    foreach ($root in $roots) {
        $key = Join-Path $root 'GT-Zone'
        if (!(Test-Path -LiteralPath $key)) { continue }
        $entry = Get-ItemProperty -LiteralPath $key
        if ($entry.DisplayName -ne 'GT-Zone' -or !$entry.InstallLocation) { continue }
        $locations += $entry.InstallLocation
    }
    foreach ($dir in @("$env:ProgramFiles\GT-Zone", "$env:LOCALAPPDATA\Programs\GT-Zone", "${env:ProgramFiles(x86)}\GT-Zone")) {
        if ((Test-Path -LiteralPath "$dir\Uninstall GT-Zone.exe" -PathType Leaf) -and
            (Test-Path -LiteralPath "$dir\GT-Zone.exe" -PathType Leaf)) { $locations += $dir }
    }
    $locations | ForEach-Object { [IO.Path]::GetFullPath($_).TrimEnd('\') } | Sort-Object -Unique
}

$installed = @(Get-GTZoneInstallation)
if (!$installed.Count) { Write-Host '未发现已安装的GT-Zone，跳过卸载。' }
foreach ($location in $installed) { & "$PSScriptRoot\Uninstall-GTZone.ps1" -Location $location }
Copy-Item -LiteralPath $package.FullName -Destination $destination -Force
Write-Output "桌面安装包已生成 $destination"
