[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Beta,
    [Parameter(Mandatory)][string]$Steam,
    [Parameter(Mandatory)][string]$Gog,
    [Parameter(Mandatory)][string]$Ae,
    [Parameter(Mandatory)][string]$Se,
    [Parameter(Mandatory)][string]$AddressLibrary,
    [string]$BuildDir = (Join-Path $PSScriptRoot '../build/rel')
)

$ErrorActionPreference = 'Stop'
$build = (Resolve-Path -LiteralPath $BuildDir).Path
$plugin = (Resolve-Path -LiteralPath (Join-Path $build 'SkeeHeadPartLookupFix.dll')).Path

function Test-Image([string]$Version, [string]$Case, [string]$Image, [string]$Bin) {
    $exe = Join-Path $build "tests/$Version/SkyrimSE.exe"
    $arguments = @($plugin, (Resolve-Path -LiteralPath $Image).Path, $Case)
    if ($Bin) {
        $arguments += (Resolve-Path -LiteralPath (Join-Path $AddressLibrary $Bin)).Path
    }
    & $exe @arguments
    if ($LASTEXITCODE -ne 0) {
        throw "$Case on $Version failed with exit code $LASTEXITCODE"
    }
}

$steamBin = 'versionlib-1-6-1170-0.bin'
Test-Image '1.7.104.0'  'beta'     $Beta
Test-Image '1.6.1170.0' 'beta'     $Beta $steamBin
Test-Image '1.6.1170.0' 'steam'    $Steam $steamBin
Test-Image '1.6.1179.0' 'gog'      $Gog 'versionlib-1-6-1179-0.bin'
Test-Image '1.6.1170.0' 'ae'       $Ae $steamBin
Test-Image '1.5.97.0'   'se'       $Se 'version-1-5-97-0.bin'
Test-Image '1.7.104.0'  'tampered' $Beta
Test-Image '1.7.104.0'  'unknown'  $Beta
Test-Image '1.6.1170.0' 'tampered' $Beta $steamBin
Test-Image '1.6.1170.0' 'unknown'  $Beta $steamBin
Test-Image '1.7.104.0'  'legacy-runtime' $Steam
