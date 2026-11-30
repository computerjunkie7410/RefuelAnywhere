param(
    [Parameter(Mandatory)][string]$ArchivePath,
    [Parameter(Mandatory)][string]$EnginePath,
    [Parameter(Mandatory)][string]$SharedToolsPath,
    [string]$GamePath
)
$ErrorActionPreference = 'Stop'
$modRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$python = Join-Path $EnginePath 'Engine\Binaries\ThirdParty\Python3\Win64\python.exe'
$members = & $python (Join-Path $SharedToolsPath 'release_archive.py') $ArchivePath
if ($LASTEXITCODE -ne 0) { throw 'Archive structural inspection failed' }
$files = @($members | ConvertFrom-Json)
$required = @('RefuelAnywhere.uplugin', 'Resources/Icon128.png',
    'Binaries/Win64/FactoryGameSteam-RefuelAnywhere-Win64-Shipping.dll',
    'Binaries/Win64/FactoryGameSteam-Win64-Shipping.modules')
$containers = @('Content/Paks/Windows/RefuelAnywhereFactoryGame-Windows.pak',
    'Content/Paks/Windows/RefuelAnywhereFactoryGame-Windows.utoc',
    'Content/Paks/Windows/RefuelAnywhereFactoryGame-Windows.ucas')
foreach ($name in $required) { if ($name -notin $files) { throw "Missing runtime file: $name" } }
foreach ($name in $files) { if ($name -notin ($required + $containers)) { throw "Unexpected packaged file: $name" } }
if (@($files | Where-Object { $_ -in $containers }).Count -notin @(0, 3)) { throw 'Incomplete container set' }
$reportRoot = Join-Path $modRoot ('Saved\PackageAudit\' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $reportRoot -Force | Out-Null
Add-Type -AssemblyName System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::ExtractToDirectory((Resolve-Path -LiteralPath $ArchivePath).Path, $reportRoot)
$source = Get-Content -LiteralPath (Join-Path $modRoot 'RefuelAnywhere.uplugin') -Raw | ConvertFrom-Json
$packaged = Get-Content -LiteralPath (Join-Path $reportRoot 'RefuelAnywhere.uplugin') -Raw | ConvertFrom-Json
if ($source.SemVersion -ne $source.VersionName -or $source.Version -ne [int]($source.SemVersion.Split('.')[0])) { throw 'Invalid source descriptor version relationship' }
foreach ($field in @('FriendlyName', 'Version', 'VersionName', 'SemVersion', 'GameVersion', 'CanContainContent')) {
    if ($source.$field -ne $packaged.$field) { throw "Packaged descriptor mismatch: $field" }
}
if (($source.Plugins | ConvertTo-Json -Compress) -ne ($packaged.Plugins | ConvertTo-Json -Compress)) { throw 'Packaged dependencies differ' }
if (($source.Modules | ConvertTo-Json -Compress) -ne ($packaged.Modules | ConvertTo-Json -Compress)) { throw 'Packaged module identity differs' }
if ((Get-FileHash -LiteralPath (Join-Path $modRoot 'Resources/Icon128.png')).Hash -ne
    (Get-FileHash -LiteralPath (Join-Path $reportRoot 'Resources/Icon128.png')).Hash) { throw 'Packaged icon differs' }
$auditFiles = @($files | ForEach-Object { Join-Path $reportRoot $_ })
if ($containers[0] -in $files) {
    $content = & (Join-Path $SharedToolsPath 'Inspect-CookedContent.ps1') -EnginePath $EnginePath `
        -PakPath (Join-Path $reportRoot $containers[0]) -UtocPath (Join-Path $reportRoot $containers[1]) `
        -ReportPath (Join-Path $reportRoot 'containers') -AllowHeaderOnlyIoStore
    # This mod has no authored Unreal assets; only staging metadata/config is permitted.
    foreach ($name in $content.PakFiles) {
        if ($name -notin @('AssetRegistry.bin', 'Config/PluginSettings.ini')) { throw "Unexpected pak entry: $name" }
    }
    foreach ($name in $content.CookedFiles) {
        if ($name -ne '<ContainerHeader>') { throw "Unexpected cooked asset: $name" }
    }
    $content | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $reportRoot 'containers.json')
    $auditFiles += $content.ExtractedFiles
}
& (Join-Path $SharedToolsPath 'Test-Privacy.ps1') -Files $auditFiles
if ($GamePath) {
    & $python (Join-Path $SharedToolsPath 'installed_package.py') $ArchivePath `
        (Join-Path $GamePath 'FactoryGame\Mods\RefuelAnywhere') --report (Join-Path $reportRoot 'installed-hashes.json')
    if ($LASTEXITCODE -ne 0) { throw 'Installed file/hash comparison failed' }
}
Write-Output "Refuel Anywhere package verified. Reports: $reportRoot"
