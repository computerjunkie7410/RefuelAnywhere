param(
    [string]$EnginePath = $env:SATISFACTORY_ENGINE_PATH,
    [string]$GamePath = $env:SATISFACTORY_GAME_PATH,
    [string]$SharedToolsPath = $env:SATISFACTORY_SHARED_TOOLS
)
$ErrorActionPreference = 'Stop'
$modRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
if (!$SharedToolsPath) {
    $projectRoot = (Resolve-Path -LiteralPath (Join-Path $modRoot '..\..')).Path
    $SharedToolsPath = Join-Path $projectRoot '.mod-development\Tools'
}
$builder = Join-Path $SharedToolsPath 'Build-CleanMod.ps1'
if (!(Test-Path -LiteralPath $builder -PathType Leaf)) { throw 'Shared clean-build driver is missing; provide -SharedToolsPath' }
& $builder -ModPath $modRoot -PackageVerifier (Join-Path $PSScriptRoot 'Verify-Package.ps1') -EnginePath $EnginePath -GamePath $GamePath -PakRulesPath (Join-Path $PSScriptRoot 'PackageRules.ini')
