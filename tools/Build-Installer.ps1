param(
    [string]$AppFile = (Join-Path $PSScriptRoot '..\bin\GT-Zone.exe'),
    [string]$SmokeRoot
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath "$PSScriptRoot\..").Path
$AppFile = (Resolve-Path -LiteralPath $AppFile).Path
$bootstrap = Join-Path (Split-Path -LiteralPath $AppFile) 'Microsoft.WindowsAppRuntime.Bootstrap.dll'
if (!(Test-Path -LiteralPath $bootstrap -PathType Leaf)) { throw '缺少Windows App Runtime引导组件，请重新运行build.ps1 app。' }
$helper = Join-Path (Split-Path -LiteralPath $AppFile) 'GTZoneDriver.exe'
if (!(Test-Path -LiteralPath $helper -PathType Leaf)) { throw '缺少GTZoneDriver.exe，请先构建驱动服务组件。' }
$version = (Get-Item -LiteralPath $AppFile).VersionInfo.ProductVersion
if ($version -notmatch '^\d+\.\d+\.\d+$') { throw 'GT-Zone.exe版本号无效。' }

# Prefer an explicit toolchain, then the local electron-builder cache or NSIS 3.
$cache = Join-Path $env:LOCALAPPDATA 'electron-builder\Cache'
$compiler = $env:GTZONE_MAKENSIS
if (!$compiler) {
    $compiler = Get-ChildItem -Path "$cache\nsis-*\*\makensis.exe","$cache\nsis-*\makensis.exe" -File -ErrorAction SilentlyContinue |
        Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
}
if (!$compiler) { $compiler = (Get-Command makensis.exe -ErrorAction SilentlyContinue).Source }
if (!$compiler) { $compiler = "${env:ProgramFiles(x86)}\NSIS\makensis.exe" }
if (!(Test-Path -LiteralPath $compiler -PathType Leaf)) { throw '找不到NSIS 3，请设置GTZONE_MAKENSIS。' }
$plugin = $env:GTZONE_STDUTILS
if (!$plugin) {
    $plugin = Get-ChildItem -Path "$cache\nsis-resources-*\*\plugins\x86-unicode\StdUtils.dll","$cache\nsis-resources-*\plugins\x86-unicode\StdUtils.dll" -File -ErrorAction SilentlyContinue |
        Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
}
if (!$plugin) { $plugin = Join-Path (Split-Path $compiler) 'Plugins\x86-unicode\StdUtils.dll' }
if (!(Test-Path -LiteralPath $plugin -PathType Leaf)) { throw '请用GTZONE_STDUTILS指定NSIS的x86-unicode版StdUtils.dll。' }

$defines = @()
if ($SmokeRoot) {
    $SmokeRoot = [IO.Path]::GetFullPath($SmokeRoot).TrimEnd('\')
    if (!$SmokeRoot.StartsWith("$root\obj\",[StringComparison]::OrdinalIgnoreCase)) {
        throw '隔离安装目录必须位于项目obj目录内。'
    }
    $defines += @("/DSMOKE_ROOT=$SmokeRoot", "/DSMOKE_ID=$([guid]::NewGuid().ToString('N'))")
    $out = Join-Path $SmokeRoot 'GT-Zone-Installer-Test.exe'
    $art = Join-Path $SmokeRoot 'art'
} else {
    $out = Join-Path $root "dist\GT-Zone-$version-Setup-x64.exe"
    $art = Join-Path $root 'obj\installer'
}
New-Item -ItemType Directory -Path (Split-Path $out),$art -Force | Out-Null

# Supply branded bitmaps for the MUI2 welcome, finish and header panels.
Add-Type -AssemblyName System.Drawing
$icon = [Drawing.Icon]::new("$root\src\GT-Zone.ico",128,128)
try {
    foreach($type in 'Wizard','Header'){
        $wizard = $type -eq 'Wizard'
        $width,$height = if($wizard){164,314}else{150,57}
        $bitmap = [Drawing.Bitmap]::new($width,$height,[Drawing.Imaging.PixelFormat]::Format24bppRgb)
        $g = [Drawing.Graphics]::FromImage($bitmap)
        try {
            $g.Clear($(if($wizard){[Drawing.Color]::FromArgb(233,241,255)}else{[Drawing.Color]::White}))
            $g.TextRenderingHint = [Drawing.Text.TextRenderingHint]::AntiAliasGridFit
            if($wizard) {
                $g.DrawIcon($icon,[Drawing.Rectangle]::new(36,89,92,92))
                $font = [Drawing.Font]::new('Segoe UI Semibold',19,[Drawing.GraphicsUnit]::Pixel)
                $ink = [Drawing.SolidBrush]::new([Drawing.Color]::FromArgb(16,28,48))
                try {
                    $textSize = $g.MeasureString('GT-Zone',$font)
                    $g.DrawString('GT-Zone',$font,$ink,[single](($width-$textSize.Width)/2),[single]194)
                } finally { $font.Dispose(); $ink.Dispose() }
            } else {
                $g.DrawIcon($icon,[Drawing.Rectangle]::new(94,8,40,40))
            }
            $bitmap.Save("$art\$type.bmp",[Drawing.Imaging.ImageFormat]::Bmp)
        } finally { $g.Dispose(); $bitmap.Dispose() }
    }
} finally { $icon.Dispose() }

$defines += @("/DVERSION=$version", "/DPLUGIN_DIR=$(Split-Path $plugin)", "/DAPP_FILE=$AppFile", "/DBOOTSTRAP_FILE=$bootstrap",
    "/DHELPER_FILE=$helper", "/DART_DIR=$art", "/DSETUP_FILE=$out")
& $compiler /V2 /INPUTCHARSET UTF8 @defines "$root\installer\GT-Zone.nsi" | Out-Host
if ($LASTEXITCODE) { throw "NSIS编译失败，退出码$LASTEXITCODE。" }
if (!(Test-Path -LiteralPath $out -PathType Leaf)) { throw "安装包没有生成。" }
Write-Output $out
