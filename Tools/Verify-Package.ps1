param(
    [Parameter(Mandatory)][string]$ArchivePath,
    [Parameter(Mandatory)][string]$EnginePath,
    [Parameter(Mandatory)][string]$SharedToolsPath,
    [string]$GamePath,
    [ValidateSet('Steam', 'Windows', 'WindowsServer', 'Release')][string]$PackageType = 'Steam'
)
$ErrorActionPreference = 'Stop'
$sourceDescriptor = Get-Content (Join-Path $PSScriptRoot '../RefuelAnywhere.uplugin') -Raw | ConvertFrom-Json
if ($sourceDescriptor.SemVersion -notmatch '^(0|[1-9][0-9]*)\.') { throw 'Mod SemVersion must start with a numeric major component' }
if ($sourceDescriptor.Version -ne [int]$Matches[1] -or $sourceDescriptor.VersionName -cne $sourceDescriptor.SemVersion) {
    throw 'SML requires Version to match the SemVersion major component and VersionName to match SemVersion'
}
$privacyChecker = Join-Path $SharedToolsPath 'Test-Privacy.ps1'
$archiveInspector = Join-Path $SharedToolsPath 'release_archive.py'
$containerInspector = Join-Path $SharedToolsPath 'Inspect-CookedContent.ps1'
$installedVerifier = Join-Path $SharedToolsPath 'installed_package.py'
foreach ($tool in @($privacyChecker, $archiveInspector, $containerInspector, $installedVerifier)) {
    if (!(Test-Path -LiteralPath $tool -PathType Leaf)) { throw 'Shared verification tools are missing' }
}
$ArchivePath = (Resolve-Path -LiteralPath $ArchivePath).Path
Add-Type -AssemblyName System.IO.Compression.FileSystem
if ($GamePath -and $PackageType -ne 'Steam') { throw 'Installed verification is supported only for the Steam development package' }
$targets = if ($PackageType -eq 'Release') { @('Windows', 'WindowsServer') }
    elseif ($PackageType -eq 'WindowsServer') { @('WindowsServer') } else { @('Windows') }
$expectedFiles = @()
foreach ($target in $targets) {
    $prefix = if ($PackageType -eq 'Release') { "$target/" } else { '' }
    $containerName = "RefuelAnywhereFactoryGame-$target"
    $targetFiles = @('RefuelAnywhere.uplugin', 'Resources/Icon128.png', 'Resources/LICENSE')
    $binaries = if ($target -eq 'WindowsServer') { @('FactoryServer') }
        elseif ($PackageType -eq 'Steam') { @('FactoryGameSteam') } else { @('FactoryGameSteam', 'FactoryGameEGS') }
    foreach ($binary in $binaries) {
        $targetFiles += "Binaries/Win64/$binary-RefuelAnywhere-Win64-Shipping.dll"
        $targetFiles += "Binaries/Win64/$binary-Win64-Shipping.modules"
    }
    foreach ($extension in @('pak', 'ucas', 'utoc')) { $targetFiles += "Content/Paks/$target/$containerName.$extension" }
    $expectedFiles += @($targetFiles | ForEach-Object { $prefix + $_ })
}
$python = Join-Path $EnginePath 'Engine\Binaries\ThirdParty\Python3\Win64\python.exe'
$inspection = & $python $archiveInspector $ArchivePath
if ($LASTEXITCODE -ne 0) { throw 'Shared archive inspection failed' }
$files = @($inspection | ConvertFrom-Json | ForEach-Object { $_.Replace('\', '/') })
$differences = Compare-Object $expectedFiles $files
if ($differences) { throw "Unexpected or missing archive entries: $($differences | Out-String)" }
$reportPath = Join-Path $PSScriptRoot ("..\Saved\PackageAudit\" + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $reportPath -Force | Out-Null
$reportPath = (Resolve-Path -LiteralPath $reportPath).Path
[System.IO.Compression.ZipFile]::ExtractToDirectory($ArchivePath, $reportPath)
$files | Set-Content -LiteralPath (Join-Path $reportPath 'archive-files.txt')
$extractedFiles = @()
foreach ($target in $targets) {
    $targetRoot = if ($PackageType -eq 'Release') { Join-Path $reportPath $target } else { $reportPath }
    if ((Get-FileHash -LiteralPath (Join-Path $targetRoot 'Resources/LICENSE')).Hash -ne
        (Get-FileHash -LiteralPath (Join-Path $PSScriptRoot '../LICENSE')).Hash) { throw 'Packaged license differs from the repository license' }
    $descriptor = Get-Content (Join-Path $targetRoot 'RefuelAnywhere.uplugin') -Raw | ConvertFrom-Json
    foreach ($field in @('FriendlyName', 'Version', 'VersionName', 'SemVersion', 'GameVersion', 'CanContainContent')) {
        if ($descriptor.$field -ne $sourceDescriptor.$field) { throw "Packaged descriptor mismatch: $field" }
    }
    if (($descriptor.Plugins | ConvertTo-Json -Depth 5 -Compress) -ne ($sourceDescriptor.Plugins | ConvertTo-Json -Depth 5 -Compress)) {
        throw 'Packaged plugin dependencies differ from source'
    }
    if (($descriptor.Modules | ConvertTo-Json -Depth 5 -Compress) -ne ($sourceDescriptor.Modules | ConvertTo-Json -Depth 5 -Compress)) { throw 'Packaged module identity differs' }
    foreach ($manifestFile in Get-ChildItem -LiteralPath (Join-Path $targetRoot 'Binaries/Win64') -Filter '*.modules' -File) {
        $manifest = Get-Content -LiteralPath $manifestFile.FullName -Raw | ConvertFrom-Json
        $expectedBinary = $manifestFile.Name.Replace('-Win64-Shipping.modules', '-RefuelAnywhere-Win64-Shipping.dll')
        if (@($manifest.Modules.PSObject.Properties).Count -ne 1 -or $manifest.Modules.RefuelAnywhere -cne $expectedBinary) {
            throw 'Packaged module manifest points to an unexpected binary'
        }
    }
    if ((Get-FileHash -LiteralPath (Join-Path $targetRoot 'Resources/Icon128.png')).Hash -ne
        (Get-FileHash -LiteralPath (Join-Path $PSScriptRoot '../Resources/Icon128.png')).Hash) { throw 'Packaged icon differs' }
    $containerName = "RefuelAnywhereFactoryGame-$target"
    $pakPath = Join-Path $targetRoot "Content/Paks/$target/$containerName.pak"
    $utocPath = Join-Path $targetRoot "Content/Paks/$target/$containerName.utoc"
    $content = & $containerInspector -PakPath $pakPath -UtocPath $utocPath -EnginePath $EnginePath -ReportPath (Join-Path $reportPath "$target-inspection") -AllowHeaderOnlyIoStore
    if (Compare-Object @('AssetRegistry.bin', 'Config/PluginSettings.ini') $content.PakFiles) { throw 'Unexpected or missing files inside the pak container' }
    if (Compare-Object @('<ContainerHeader>') $content.CookedFiles) { throw 'Unexpected or missing cooked content; review runtime dependencies before updating the expected list' }
    $extractedFiles += $content.ExtractedFiles
}
$packageFiles = @($files | ForEach-Object { Join-Path $reportPath $_ })
& $privacyChecker -Files ($packageFiles + $extractedFiles)
if ($GamePath) {
    $installedRoot = Join-Path $GamePath 'FactoryGame\Mods\RefuelAnywhere'
    & $python $installedVerifier $ArchivePath $installedRoot --report (Join-Path $reportPath 'installed-hashes.json')
    if ($LASTEXITCODE -ne 0) { throw 'Installed-package verification failed' }
}
Write-Output "Package verified: runtime-only files and cooked content; privacy checks passed. Reports: $reportPath"
