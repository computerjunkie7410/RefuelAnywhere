param(
    [string]$EnginePath = $env:SATISFACTORY_ENGINE_PATH,
    [string]$SharedToolsPath = $env:SATISFACTORY_SHARED_TOOLS
)
$ErrorActionPreference = 'Stop'
$modRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
if (!$SharedToolsPath) { $SharedToolsPath = Join-Path (Split-Path (Split-Path $modRoot)) '.mod-development/Tools' }
$builder = Join-Path $SharedToolsPath 'Build-CleanRelease.ps1'
if (!(Test-Path -LiteralPath $builder -PathType Leaf)) { throw 'Shared release driver is missing; provide -SharedToolsPath' }
& $builder -ModPath $modRoot -PackageVerifier (Join-Path $PSScriptRoot 'Verify-Package.ps1') -EnginePath $EnginePath -PakRulesPath (Join-Path $PSScriptRoot 'PackageRules.ini')
