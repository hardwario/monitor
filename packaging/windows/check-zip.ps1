# Checks a Windows portable ZIP against the installed tree it was built from (plan/features/0065,
# ADR-0444).
#
#   packaging/windows/check-zip.ps1 -Zip <hwio-monitor-<v>-windows-x64-portable.zip> -Tree <installed tree>
#
# Extracts the ZIP into a temporary folder and checks:
#   - exactly one top folder, named as the ZIP without "-portable.zip";
#   - in it the files of the tree (same relative paths), plus the empty marker "portable" and README.txt;
#   - hwio-monitor.exe and hwio.exe have the same SHA-256 as in the tree (in the release: the signed
#     and verified ones, so the ZIP carries the signed executables).
# Only PowerShell runs here (ADR-0224). PR CI (package-windows) runs it on the unsigned tree, the
# release workflow (sign-windows) on the signed one. Prints "OK" and the two hashes.
param(
    [Parameter(Mandatory = $true)][string]$Zip,
    [Parameter(Mandatory = $true)][string]$Tree
)
$ErrorActionPreference = 'Stop'

if (-not (Test-Path -LiteralPath $Zip -PathType Leaf)) { throw "Not found: $Zip" }
if (-not (Test-Path -LiteralPath $Tree -PathType Container)) { throw "Not found: $Tree" }
$zipFile = Get-Item -LiteralPath $Zip
if ($zipFile.Name -notmatch '^(hwio-monitor-.+-windows-x64)-portable\.zip$') { throw "Not a portable ZIP name: $($zipFile.Name)" }
$top = $Matches[1]
$treeDir = (Resolve-Path -LiteralPath $Tree).Path

# Relative paths of every file below $dir, '\' as separator, sorted.
function Get-RelativeFiles([string]$dir) {
    $root = (Resolve-Path -LiteralPath $dir).Path.TrimEnd('\', '/')
    @(Get-ChildItem -LiteralPath $root -Recurse -File -Force |
        ForEach-Object { $_.FullName.Substring($root.Length + 1) } | Sort-Object)
}

$temp = Join-Path ([System.IO.Path]::GetTempPath()) ("hwio-check-zip-" + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $temp | Out-Null
try {
    Expand-Archive -LiteralPath $zipFile.FullName -DestinationPath $temp

    $entries = @(Get-ChildItem -LiteralPath $temp -Force)
    if ($entries.Count -ne 1 -or -not $entries[0].PSIsContainer -or $entries[0].Name -ne $top) {
        throw "Expected one top folder '$top' in the ZIP, found: $(($entries | ForEach-Object Name) -join ', ')"
    }
    $folder = $entries[0].FullName

    $marker = Join-Path $folder 'portable'
    if (-not (Test-Path -LiteralPath $marker -PathType Leaf)) { throw "The marker file 'portable' is missing" }
    if ((Get-Item -LiteralPath $marker).Length -ne 0) { throw "The marker file 'portable' is not empty" }
    if (-not (Test-Path -LiteralPath (Join-Path $folder 'README.txt') -PathType Leaf)) { throw "README.txt is missing" }

    $expected = @(Get-RelativeFiles $treeDir) + @('portable', 'README.txt') | Sort-Object
    $actual = Get-RelativeFiles $folder
    $difference = @(Compare-Object -ReferenceObject $expected -DifferenceObject $actual)
    if ($difference.Count -ne 0) {
        $lines = $difference | ForEach-Object {
            if ($_.SideIndicator -eq '<=') { "  missing in the ZIP: $($_.InputObject)" } else { "  only in the ZIP: $($_.InputObject)" }
        }
        throw "The ZIP's files differ from the installed tree:`n$($lines -join "`n")"
    }

    foreach ($exe in 'hwio-monitor.exe', 'hwio.exe') {
        $inTree = (Get-FileHash -LiteralPath (Join-Path $treeDir $exe) -Algorithm SHA256).Hash
        $inZip = (Get-FileHash -LiteralPath (Join-Path $folder $exe) -Algorithm SHA256).Hash
        if ($inTree -ne $inZip) { throw "${exe}: SHA-256 in the ZIP ($inZip) differs from the tree ($inTree)" }
        "${exe}: $inZip"
    }
} finally {
    Remove-Item -LiteralPath $temp -Recurse -Force -ErrorAction SilentlyContinue
}
"OK: $($zipFile.FullName)"
