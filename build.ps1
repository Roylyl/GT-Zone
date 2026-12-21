param(
    [ValidateSet('app','inspect','test','all','env','probes','motion','imu','panel','preferences','capture','cleanup','release')][string]$Target='app',
    [string]$Output='bin'
)
$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $PSScriptRoot
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if ($LASTEXITCODE -or !$vs) { throw '需要Visual Studio的C++ x64编译工具。' }
$vc = (Get-ChildItem -Directory "$vs\VC\Tools\MSVC" | Sort-Object Name -Descending | Select-Object -First 1).FullName
$kit = (Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows Kits\Installed Roots').KitsRoot10
$sdk = (Get-ChildItem -Directory "$kit\Include" | Where-Object { Test-Path "$_\cppwinrt\winrt\Windows.Graphics.Capture.h" } | Sort-Object Name -Descending | Select-Object -First 1).Name
if (!$sdk) { throw '需要含C++/WinRT的Windows SDK。' }
$env:PATH = "$vc\bin\Hostx64\x64;$kit\bin\$sdk\x64;$env:PATH"
$env:INCLUDE = "$vc\include;" + ((@('ucrt','shared','um','winrt','cppwinrt') | ForEach-Object { "$kit\Include\$sdk\$_" }) -join ';')
$env:LIB = "$vc\lib\x64;$kit\Lib\$sdk\um\x64;$kit\Lib\$sdk\ucrt\x64"
New-Item -ItemType Directory -Force -Path obj,$Output | Out-Null
$flags = @('/nologo','/std:c++20','/EHsc','/utf-8','/W3','/O2','/MT','/DNOMINMAX','/DUNICODE','/D_UNICODE','/DWIN32_LEAN_AND_MEAN','/D_WIN32_WINNT=0x0A00','/Isrc','/Foobj\','/MP','/permissive-','/Zc:__cplusplus')
$libs = @('user32.lib','gdi32.lib','dwmapi.lib','shell32.lib','ole32.lib','comctl32.lib','windowsapp.lib','advapi32.lib','shcore.lib')
$media = @('/DELAYLOAD:mfplat.dll','/DELAYLOAD:mfreadwrite.dll')
if ($Target -eq 'env') { return }
if ($Target -in 'app','all','release','cleanup') {
    cl.exe @flags src\GTZoneDriver.cpp "/Fe:$Output\GTZoneDriver.exe" /link /SUBSYSTEM:WINDOWS @libs
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
if ($Target -eq 'cleanup') {
    cl.exe @flags tests\DriverCleanupProbe.cpp /Fe:obj\DriverCleanupProbe.exe /link @libs
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    & .\obj\DriverCleanupProbe.exe
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    cl.exe @flags tests\GTToolSetupProbe.cpp /Fe:obj\GTToolSetupProbe.exe /link @libs
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    & .\obj\GTToolSetupProbe.exe
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    return
}
if ($Target -eq 'preferences') {
    foreach ($probe in 'LocaleProbe','UpdateProbe') {
        cl.exe @flags "tests\$probe.cpp" "/Fe:obj\$probe.exe" /link @libs
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & ".\obj\$probe.exe"
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
    }
    return
}
if ($Target -eq 'capture') {
    foreach ($probe in 'LoopbackProbe','CaptureHudProbe','MediaWriterProbe','CaptureProbe','CaptureViewProbe') {
        $extra = if ($probe -in 'MediaWriterProbe','CaptureProbe','CaptureViewProbe') { $media } else { 'dxgi.lib','d3d11.lib' }
        cl.exe @flags "tests\$probe.cpp" "/Fe:obj\$probe.exe" /link @libs @extra
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & ".\obj\$probe.exe"
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
    }
    return
}
if ($Target -eq 'motion') {
    cl.exe @flags /DGT_ZONE_MOTION /DGT_ZONE_ACCEPTANCE src\Renderer.cpp src\Displays.cpp tests\MotionProbe.cpp /Fe:obj\MotionProbe.exe /link @libs @media
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    return
}
if ($Target -in 'imu','probes') {
    cl.exe @flags tests\PoseTimingProbe.cpp /Fe:obj\PoseTimingProbe.exe /link @libs
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    cl.exe @flags /DGT_ZONE_IMU_REPLAY tests\ImuProbe.cpp /Fe:obj\ImuProbe.exe /link @libs
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    cl.exe @flags /DGT_ZONE_MAG_REPLAY tests\MagProbe.cpp /Fe:obj\MagProbe.exe /link @libs
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    cl.exe @flags tests\CalibrationProbe.cpp /Fe:obj\CalibrationProbe.exe /link @libs
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    if ($Target -eq 'imu') { return }
}
if ($Target -eq 'probes') {
    foreach ($module in @('Displays')) {
        $probe = $module.TrimEnd('s') + 'Probe'
        cl.exe @flags "src\$module.cpp" "tests\$probe.cpp" "/Fe:obj\$probe.exe" /link @libs
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
    }
    cl.exe @flags tests\WindowProbe.cpp /Fe:obj\WindowProbe.exe /link @libs
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    cl.exe @flags obj\Displays.obj tests\GTOnlyProbe.cpp /Fe:obj\GTOnlyProbe.exe /link @libs
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    return
}
if ($Target -in 'inspect','all') {
    cl.exe @flags tests\Inspect.cpp /Fe:obj\Inspect.exe /link @libs
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
if ($Target -eq 'inspect') { return }
$common = @('src\Renderer.cpp','src\Displays.cpp','src\Imu.cpp')
if ($Target -in 'app','all','release','panel') {
    . .\tools\WinUI.ps1 -Output $Output
    rc.exe /nologo /fo obj\GT-Zone.res src\GT-Zone.rc
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    if ($Target -eq 'panel') {
        cl.exe @flags /DGT_ZONE_WINUI @common tests\WinPanelProbe.cpp obj\GT-Zone.res "/Fe:$Output\WinPanelProbe.exe" /link /SUBSYSTEM:CONSOLE /MANIFEST:NO @libs @media
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & "$Output\WinPanelProbe.exe"
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        return
    }
    cl.exe @flags /DGT_ZONE_WINUI @common src\Main.cpp obj\GT-Zone.res "/Fe:$Output\GT-Zone.exe" /link /SUBSYSTEM:WINDOWS /MANIFEST:NO @libs @media
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    if ($Target -eq 'release') {
        $setup = & "$PSScriptRoot\tools\Build-Installer.ps1" -AppFile (Join-Path $Output 'GT-Zone.exe')
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & "$PSScriptRoot\tools\Publish-Release.ps1" -Installer $setup
    }
}
if ($Target -in 'test','all') {
    if ($Target -eq 'all') { $common = @('src\Renderer.cpp','obj\Displays.obj','obj\Imu.obj') }
    cl.exe @flags /DGT_ZONE_ACCEPTANCE @common tests\Acceptance.cpp /Fe:obj\Acceptance.exe /link @libs @media
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
