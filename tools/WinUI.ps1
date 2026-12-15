# Dot-source after build.ps1 has selected the Windows SDK. WinUI is linked only
# into the desktop console, not the renderer, IMU utilities or display probes.
param([Parameter(Mandatory)][string]$Output)
$winuiCache = Join-Path $PSScriptRoot '..\obj\winui'
New-Item -ItemType Directory -Force -Path $winuiCache,$Output | Out-Null
$winuiCache = (Resolve-Path -LiteralPath $winuiCache).Path

function Get-GTZoneSdkComponent([string]$Package,[string]$Version) {
    $id = $Package.ToLowerInvariant()
    $folder = Join-Path $winuiCache $id
    $stamp = Join-Path $folder "$Version.ready"
    if (Test-Path -LiteralPath $stamp) { return $folder }
    $archive = Join-Path $winuiCache "$id.$Version.nupkg"
    if (!(Test-Path -LiteralPath $archive)) {
        $source = "https://api.nuget.org/v3-flatcontainer/$id/$Version/$id.$Version.nupkg"
        $cache = if ($env:NUGET_PACKAGES) { $env:NUGET_PACKAGES } else { "$HOME\.nuget\packages" }
        $local = Join-Path $cache "$id\$Version\$id.$Version.nupkg"
        if (Test-Path -LiteralPath $local) {
            Copy-Item -LiteralPath $local -Destination $archive
        } else {
            Write-Host "NuGet $Package $Version"
            $part = "$archive.part"
            for ($attempt=0; $attempt -lt 5; $attempt++) {
                try {
                    Invoke-WebRequest -Uri $source -OutFile $part -Resume -ErrorAction Stop
                    Move-Item -LiteralPath $part -Destination $archive
                    break
                } catch {
                    if ($attempt -eq 4) { throw }
                    Start-Sleep -Seconds 2
                }
            }
        }
    }
    # Extract the SDK metadata and native development files only. The installed
    # Windows App Runtime supplies the WinUI framework at run time.
    $zip = [IO.Compression.ZipFile]::OpenRead($archive)
    try {
        foreach ($item in $zip.Entries) {
            if ($item.FullName -notmatch '^(metadata/.*\.winmd|include/.*\.h|lib/Microsoft.Web.WebView2.Core.winmd|lib/native/x64/Microsoft.WindowsAppRuntime.Bootstrap.lib|runtimes/win-x64/native/Microsoft.WindowsAppRuntime.Bootstrap.dll|license.txt)$') { continue }
            $file = [IO.Path]::GetFullPath((Join-Path $folder $item.FullName))
            if (!$file.StartsWith("$folder\", [StringComparison]::OrdinalIgnoreCase)) { throw 'NuGet文件路径无效。' }
            [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($file)) | Out-Null
            [IO.Compression.ZipFileExtensions]::ExtractToFile($item,$file,$true)
        }
    } finally { $zip.Dispose() }
    New-Item -ItemType File -Path $stamp -Force | Out-Null
    return $folder
}

# Microsoft.WindowsAppSDK 1.8.260209005. WebView2 is a WinMD reference for
# WinUI's control surface; the console does not host a browser.
$winuiFoundation = Get-GTZoneSdkComponent 'Microsoft.WindowsAppSDK.Foundation' '1.8.260203002'
$winuiUI = Get-GTZoneSdkComponent 'Microsoft.WindowsAppSDK.InteractiveExperiences' '1.8.260125001'
$winuiXaml = Get-GTZoneSdkComponent 'Microsoft.WindowsAppSDK.WinUI' '1.8.260204000'
$winuiWeb = Get-GTZoneSdkComponent 'Microsoft.Web.WebView2' '1.0.3179.45'
$winuiHeaders = "$winuiCache\generated"
$winuiStamp = "$winuiHeaders\1.8.260209005-$sdk.ready"
if (!(Test-Path -LiteralPath $winuiStamp)) {
    $winuiMetadata = @("$winuiUI\metadata\10.0.18362.0","$winuiXaml\metadata",
        "$winuiFoundation\metadata\Microsoft.Windows.System.winmd",
        "$winuiFoundation\metadata\Microsoft.Windows.Foundation.winmd",
        "$winuiFoundation\metadata\Microsoft.Windows.ApplicationModel.Resources.winmd",
        "$winuiWeb\lib\Microsoft.Web.WebView2.Core.winmd")
    cppwinrt.exe -input $winuiMetadata -reference "$kit\UnionMetadata\$sdk\Windows.winmd" -output $winuiHeaders
    if ($LASTEXITCODE) { throw "WinUI C++/WinRT投影生成失败，退出码$LASTEXITCODE。" }
    New-Item -ItemType File -Path $winuiStamp -Force | Out-Null
}
$flags += @('/bigobj',"/I$winuiHeaders","/I$winuiUI\include","/I$winuiFoundation\include")
$libs += "$winuiFoundation\lib\native\x64\Microsoft.WindowsAppRuntime.Bootstrap.lib"
Copy-Item -LiteralPath "$winuiFoundation\runtimes\win-x64\native\Microsoft.WindowsAppRuntime.Bootstrap.dll" -Destination $Output -Force
