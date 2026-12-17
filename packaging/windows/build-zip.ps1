# Builds the Windows portable ZIP from an installed tree (plan/features/0065, ADR-0444, ADR-0446).
#
#   packaging/windows/build-zip.ps1 -Tree <installed tree> -Version <v> -OutDir <dir>
#
# Writes <OutDir>/hwio-monitor-<v>-windows-x64-portable.zip with one top folder
# hwio-monitor-<v>-windows-x64/: the installed tree as it is (the MSI's content), the empty marker
# file "portable" (the app then reports the package kind "zip", ADR-0446) and README.txt
# (packaging/windows/portable/, written with CRLF line ends). <v> is the version as in the MSI name
# (ADR-0125: build metadata with '.').
#
# Only PowerShell and `cmake -E tar --format=zip` run here: no compiler, no install script, no new
# tool (ADR-0224, ADR-0444). The release workflow signs hwio-monitor.exe and hwio.exe in the tree
# first, so the ZIP contains the signed files; PR CI (package-windows) runs the same script on the
# unsigned tree. packaging/windows/check-zip.ps1 checks the result. Prints the ZIP path.
param(
    [Parameter(Mandatory = $true)][string]$Tree,
    [Parameter(Mandatory = $true)][string]$Version,
    [Parameter(Mandatory = $true)][string]$OutDir
)
$ErrorActionPreference = 'Stop'

if ($Version -notmatch '^[0-9]+\.[0-9]+\.[0-9]+[0-9A-Za-z.\-]*$') { throw "Not a file-name version (X.Y.Z[-pre][.build]): $Version" }
if (-not (Test-Path -LiteralPath $Tree -PathType Container)) { throw "Not found: $Tree" }
foreach ($exe in 'hwio-monitor.exe', 'hwio.exe') {
    if (-not (Test-Path -LiteralPath (Join-Path $Tree $exe) -PathType Leaf)) { throw "Not an installed tree (no $exe): $Tree" }
}
# The marker belongs to the ZIP only: an installed tree with it would make the MSI report "zip".
if (Test-Path -LiteralPath (Join-Path $Tree 'portable')) { throw "The installed tree already has a 'portable' file: $Tree" }
$readme = Join-Path $PSScriptRoot 'portable/README.txt'
if (-not (Test-Path -LiteralPath $readme -PathType Leaf)) { throw "Not found: $readme" }

$treeDir = (Resolve-Path -LiteralPath $Tree).Path
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$outDir = (Resolve-Path -LiteralPath $OutDir).Path

$top = "hwio-monitor-$Version-windows-x64"
$zip = Join-Path $outDir "$top-portable.zip"
$staging = Join-Path $outDir 'portable-staging'
$folder = Join-Path $staging $top

if (Test-Path -LiteralPath $staging) { Remove-Item -LiteralPath $staging -Recurse -Force }
if (Test-Path -LiteralPath $zip) { Remove-Item -LiteralPath $zip -Force }
New-Item -ItemType Directory -Force -Path $folder | Out-Null
try {
    # The tree's content (not the tree folder itself) into the top folder.
    Get-ChildItem -LiteralPath $treeDir -Force | Copy-Item -Destination $folder -Recurse -Force
    [System.IO.File]::WriteAllBytes((Join-Path $folder 'portable'), [byte[]]@())
    $text = (Get-Content -LiteralPath $readme -Raw) -replace "`r?`n", "`r`n"
    [System.IO.File]::WriteAllText((Join-Path $folder 'README.txt'), $text)

    # Relative entry names: run from the staging folder so that the ZIP has the one top folder.
    Push-Location -LiteralPath $staging
    try {
        & cmake -E tar cf $zip --format=zip $top | Out-Host
        if ($LASTEXITCODE -ne 0) { throw "cmake -E tar failed with exit code $LASTEXITCODE" }
    } finally {
        Pop-Location
    }
} finally {
    Remove-Item -LiteralPath $staging -Recurse -Force -ErrorAction SilentlyContinue
}

if (-not (Test-Path -LiteralPath $zip -PathType Leaf)) { throw "The ZIP was not written: $zip" }
$zip
