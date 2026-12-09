# Builds the libcrypto that the Windows packages ship, from the official OpenSSL source tarball
# (plan 0041 step 15, ADR-0342, ADR-0504). macOS: build-libcrypto.sh next to this script.
#
#   packaging/openssl/build-libcrypto.ps1 -OutDir <dir>
#
# Writes <OutDir>/libcrypto-3-x64.dll (x64, MSVC ABI, /MD: needs the MSVC runtime the MSI and the
# portable ZIP carry). Version and SHA-256 of the tarball, and of NASM, come from
# packaging/openssl/openssl.env; both downloads are checked before anything in them runs. Only the
# shared libcrypto is built: no libssl, no apps, no tests, no docs, nothing installed; the same
# options as build-libcrypto.sh (no loadable modules or engines, no legacy provider, no automatic
# openssl.cnf).
#
# Toolchain: OpenSSL's supported Windows x64 configuration VC-WIN64A, i.e. the MSVC compiler (cl),
# MSVC link and nmake, with NASM for the assembler parts. OpenSSL has no x64 clang-cl configuration
# (only Windows on Arm ones), so this vendor build uses cl although Monitor itself builds with
# clang-cl only (CLAUDE.md); the result is a plain C DLL with the MSVC ABI that Monitor loads at
# runtime (libs/crypto). Run it from an MSVC x64 developer environment (ilammy/msvc-dev-cmd in CI)
# with Strawberry Perl (C:\Strawberry, on the GitHub Windows runners; or $env:HWIO_PERL): OpenSSL
# rejects the MSYS perl of Git Bash for the VC-* targets.
#
# Prints the output path and its SHA-256 (the value for -DHWIO_LIBCRYPTO_SHA256).
param(
    [Parameter(Mandatory = $true)][string]$OutDir
)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'

$envFile = Join-Path $PSScriptRoot 'openssl.env'
function Get-EnvValue([string]$Key) {
    $line = Get-Content -LiteralPath $envFile | Where-Object { $_ -match "^$Key=" } | Select-Object -First 1
    if (-not $line) { throw "$envFile has no $Key" }
    return ($line -replace "^$Key=", '').Trim()
}
function Get-Sha256([string]$Path) {
    return (Get-FileHash -Algorithm SHA256 -LiteralPath $Path).Hash.ToLowerInvariant()
}
function Invoke-Checked([string]$What, [scriptblock]$Command) {
    & $Command
    if ($LASTEXITCODE -ne 0) { throw "$What failed with exit code $LASTEXITCODE" }
}

$version = Get-EnvValue 'OPENSSL_VERSION'
$expectedSha256 = Get-EnvValue 'OPENSSL_SHA256'
$nasmVersion = Get-EnvValue 'NASM_VERSION'
$nasmSha256 = Get-EnvValue 'NASM_SHA256'
if ($version -notmatch '^3\.5\.[0-9]+$') { throw "OPENSSL_VERSION $version is not an OpenSSL 3.5 LTS release (ADR-0504)" }
foreach ($hash in $expectedSha256, $nasmSha256) {
    if ($hash -notmatch '^[0-9a-f]{64}$') { throw "Not a SHA-256 in ${envFile}: $hash" }
}

# The toolchain: Strawberry Perl, MSVC cl / link / nmake for x64.
$perl = if ($env:HWIO_PERL) { $env:HWIO_PERL } else { 'C:\Strawberry\perl\bin\perl.exe' }
if (-not (Test-Path -LiteralPath $perl -PathType Leaf)) { throw "Strawberry Perl not found: $perl (set HWIO_PERL)" }
foreach ($tool in 'cl', 'link', 'nmake') {
    $found = Get-Command $tool -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $found) { throw "$tool not found: run from an MSVC x64 developer environment" }
    "${tool}: $($found.Source)"
}
# Git's usr\bin has a GNU link.exe; the MSVC one has to come first.
$link = (Get-Command link -CommandType Application | Select-Object -First 1).Source
if ($link -notmatch '\\MSVC\\') { throw "link.exe is not the MSVC linker: $link" }
if ($env:VSCMD_ARG_TGT_ARCH -and $env:VSCMD_ARG_TGT_ARCH -ne 'x64') { throw "MSVC environment for $env:VSCMD_ARG_TGT_ARCH, not x64" }

New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$outDir = (Resolve-Path -LiteralPath $OutDir).Path
$work = Join-Path ([System.IO.Path]::GetTempPath()) "hwio-openssl-$([System.Guid]::NewGuid().ToString('N'))"
New-Item -ItemType Directory -Path $work | Out-Null
$tar = Join-Path $env:SystemRoot 'System32\tar.exe'
try {
    # NASM (pinned, checked), first on PATH for this process only.
    $nasmZip = Join-Path $work "nasm-$nasmVersion-win64.zip"
    Invoke-WebRequest -Uri "https://www.nasm.us/pub/nasm/releasebuilds/$nasmVersion/win64/nasm-$nasmVersion-win64.zip" -OutFile $nasmZip
    $hash = Get-Sha256 $nasmZip
    if ($hash -ne $nasmSha256) { throw "nasm-$nasmVersion-win64.zip: SHA-256 $hash, expected $nasmSha256" }
    Expand-Archive -LiteralPath $nasmZip -DestinationPath $work
    $env:PATH = "$(Join-Path $work "nasm-$nasmVersion");$env:PATH"
    Invoke-Checked 'nasm -v' { nasm -v }

    # The official download (openssl.org redirects to the release asset on GitHub).
    $tarball = Join-Path $work "openssl-$version.tar.gz"
    Invoke-WebRequest -Uri "https://www.openssl.org/source/openssl-$version.tar.gz" -OutFile $tarball
    $hash = Get-Sha256 $tarball
    if ($hash -ne $expectedSha256) { throw "openssl-$version.tar.gz: SHA-256 $hash, expected $expectedSha256" }
    "openssl-$version.tar.gz: SHA-256 verified"
    Invoke-Checked 'tar' { & $tar -xzf $tarball -C $work }

    # In the source tree: the DLL rule copies the DLL into apps\, test\ and fuzz\, which exist only
    # there. build_generated first (no-makedepend), then only the libcrypto DLL.
    $src = Join-Path $work "openssl-$version"
    Push-Location -LiteralPath $src
    try {
        Invoke-Checked 'Configure' {
            & $perl Configure VC-WIN64A shared no-apps no-tests no-docs no-module no-engine no-legacy no-autoload-config no-makedepend
        }
        Invoke-Checked 'nmake build_generated' { nmake /nologo build_generated }
        Invoke-Checked 'nmake libcrypto-3-x64.dll' { nmake /nologo libcrypto-3-x64.dll }
    } finally {
        Pop-Location
    }
    $dll = Join-Path $src 'libcrypto-3-x64.dll'
    if (-not (Test-Path -LiteralPath $dll -PathType Leaf)) { throw "Not built: $dll" }
    $headers = & dumpbin /nologo /headers $dll
    if (-not ($headers -match 'machine \(x64\)')) { throw "libcrypto-3-x64.dll is not an x64 DLL" }
    & dumpbin /nologo /dependents $dll
    Copy-Item -LiteralPath $dll -Destination $outDir -Force
} finally {
    Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue
}

$out = Join-Path $outDir 'libcrypto-3-x64.dll'
"OpenSSL $version libcrypto: $out"
"SHA-256: $(Get-Sha256 $out)"
