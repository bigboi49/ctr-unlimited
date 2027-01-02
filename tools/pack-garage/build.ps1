param([string]$Output, [string]$GameSource, [switch]$Check, [switch]$Hosted, [string]$DefaultLibraryFile)
$ErrorActionPreference = 'Stop'
$parent = Split-Path -Parent $PSScriptRoot
if (-not $GameSource) {
    $GameSource = Split-Path -Parent $parent
    if (-not (Test-Path -LiteralPath (Join-Path $GameSource 'tools\PackInstaller.cs'))) {
        $GameSource = Join-Path $parent 'ctr-funlimited'
        if (-not (Test-Path -LiteralPath (Join-Path $GameSource 'tools\PackInstaller.cs'))) {
            $GameSource = Join-Path $parent 'ctr-unlimited'
        }
    }
}
$GameSource = (Resolve-Path -LiteralPath $GameSource).Path
if ($Hosted -and $Check) { throw 'Select either the check build or the online build.' }
if (-not $Output) {
    if ($Check -or $Hosted) { throw 'Set an output file for the check or online build.' }
    $Output = Join-Path (Get-Location).Path 'Browse Packs.exe'
}
$Output = [System.IO.Path]::GetFullPath($Output)
$fx = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319'
if (-not (Test-Path (Join-Path $fx 'csc.exe'))) { $fx = Join-Path $env:WINDIR 'Microsoft.NET\Framework\v4.0.30319' }
$refs = @('System.Core','System.Drawing','System.IO.Compression','System.IO.Compression.FileSystem','System.Runtime.Serialization','System.Security','System.Windows.Forms','System.Xaml','System.Xml','WPF\WindowsBase','WPF\PresentationCore','WPF\PresentationFramework')
$argsForCsc = @('/nologo','/target:winexe','/optimize+','/debug-','/codepage:65001','/main:Unlimited.Picker',"/out:$Output","/resource:$PSScriptRoot\Library.xaml,Library.xaml")
foreach ($ref in $refs) { $argsForCsc += "/reference:$fx\$ref.dll" }
$argsForCsc += @((Join-Path $GameSource 'tools\PackInstaller.cs'),(Join-Path $GameSource 'tools\CompactRacers.cs'),(Join-Path $PSScriptRoot 'Library.cs'),(Join-Path $PSScriptRoot 'Picker.cs'))
$argsForCsc += @((Join-Path $PSScriptRoot 'Distribution.cs'),(Join-Path $PSScriptRoot 'GoogleDrive.cs'),(Join-Path $PSScriptRoot 'TrackStorage.cs'),
    (Join-Path $GameSource 'tools\CompactTracks.cs'),"/resource:$GameSource\tools\track_stream.py,track_stream.py")
if ($DefaultLibraryFile) {
    if ($Check -or $Hosted) { throw 'Use the default library with the regular browser build only.' }
    $file = (Resolve-Path -LiteralPath $DefaultLibraryFile).Path
    if ([IO.File]::ReadAllText($file).Trim() -cnotmatch '^https://drive\.google\.com/file/d/[A-Za-z0-9_-]{6,200}/view(\?resourcekey=[A-Za-z0-9_-]{1,200})?$') {
        throw 'Provide only the canonical Drive file link to pack-garage.zip in the default library file.'
    }
    $argsForCsc += "/resource:$file,PackGarage.default"
}
if ($Hosted) { $argsForCsc += '/define:HOSTED' }
if ($Check) { $argsForCsc += '/define:TEST_LIBRARY'; $argsForCsc += (Join-Path $PSScriptRoot 'Verify.cs'); $argsForCsc = $argsForCsc -replace '/main:Unlimited.Picker', '/main:Unlimited.Verify' -replace '/target:winexe', '/target:exe' }
& (Join-Path $fx 'csc.exe') @argsForCsc
if ($LASTEXITCODE) { throw 'Pack browser build failed.' }
Get-Item -LiteralPath $Output | Select-Object Name, Length
