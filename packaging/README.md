# Packaging (plan/features/0015, plan/features/0031, plan/features/0065, ADR-0115 … ADR-0126, ADR-0177, ADR-0224, ADR-0444, ADR-0446)

How HARDWARIO Monitor v2 is installed, packaged and signed. The release procedure is in
[RELEASE.md](RELEASE.md).

| Package | OS | Built by | Signed |
|---|---|---|---|
| `hwio-monitor-<v>-x86_64.AppImage` | Ubuntu 22.04+ and other glibc ≥ 2.35 distributions | `packaging/linux/build-packages.sh` (container) | no (SHA256SUMS + provenance) |
| `hardwario-monitor_<v>_amd64.deb` | Ubuntu 24.04+ / Debian 13+ | same build tree, CPack DEB | no (SHA256SUMS + provenance) |
| `hwio-monitor-<v>-macos-universal.dmg` | macOS 13.3+ (arm64 + x86_64) | `macos-package` preset, `packaging/macos/sign-and-notarize.sh` | Developer ID, notarized, stapled |
| `hwio-monitor-<v>-windows-x64.msi` | Windows 10 22H2+ x64 | `windows-package` preset, installed tree, `packaging/windows/build-msi.ps1` (CPack WIX, WiX ≥ 4) | Azure Artifact Signing (executables and MSI) |
| `hwio-monitor-<v>-windows-x64-portable.zip` | Windows 10 22H2+ x64, without installing | the same installed tree, `packaging/windows/build-zip.ps1` (`cmake -E tar --format=zip`) | the same signed executables as in the MSI; the ZIP itself: SHA256SUMS + provenance |

`<v>` is the version from the git tag (`cmake/HWioVersion.cmake`; build metadata `+` is written as `.` in file
names). No package contains SEGGER J-Link Software, its USB driver or nRF Util (ADR-0006, ADR-0016).

## Layout

```
cmake/HWioPackaging.cmake      install rules per OS, HWIO_PACKAGE_KIND, CPack, installed-tree CTest
cmake/HWioDeploy.cmake.in      Qt deployment at install time (Linux: explicit plugin / QML module lists;
                              macOS: macdeployqt; Windows: windeployqt), Qt catalogs of cs/de/pl/sk
cmake/HWioInstalledTreeTest.cmake  CTest Packaging.InstalledTreeSelfTest
packaging/common/icons/       app icon: master hwio-monitor-source.png -> .icns / .ico / hicolor PNGs (extract.sh, ADR-0272)
packaging/common/licenses/    third-party licence texts; licenses.cmake installs them + generated notices
packaging/linux/              Containerfile, build-packages.sh, build-appimage.sh, check-packages.sh,
                              smoke-clean.sh, desktop file, AppStream metainfo, udev rule, deb/, appimage/AppRun
packaging/macos/              entitlements.plist, sign-and-notarize.sh, dmg/background.png
packaging/windows/            version.rc.in (icon + VERSIONINFO), wix/ (CPack config, template, features), build-msi.ps1,
                              sign.ps1, build-zip.ps1 and check-zip.ps1 (portable ZIP), portable/README.txt
```

`HWIO_PACKAGE_KIND` (`dev` | `appimage` | `deb` | `macos-bundle` | `msi`) is compiled into the binaries
(`hwio --version --json` → `"package"`, Settings › About, the diagnostic report). Normal builds are `dev`; the
`*-package` presets set the kind (Release, no tests, debug info for the symbol archives). What a copy reports is
`hwio::packageKind()`: the compiled kind, except on Windows when an empty file `portable` is next to the
executable, then `zip` (the portable ZIP, ADR-0446). No build is configured as `zip`; the MSI and the ZIP contain
the same executables.

## Installed tree and self-test

`cmake --install <build> --prefix <dir>` gives a self-contained tree on every OS (Qt shared and replaceable,
ADR-0119). The CTest `Packaging.InstalledTreeSelfTest` (all presets with tests) installs into
`<build>/installed-tree`, then runs `hwio --version --json` and `hwio-monitor --self-test` (hidden option: loads
the main QML and exits 0) with `QT_QPA_PLATFORM=offscreen` and the Qt search paths cleared. On Windows presets
`Packaging.PortableTreeSelfTest` then copies that tree to `<build>/portable tree`, adds the marker file `portable`
and expects `"package":"zip"` and a passing `--self-test` there.

## Linux (ADR-0118, ADR-0121)

The packages are built in an Ubuntu 22.04 container (glibc 2.35, LLVM 21, **g++-13 / libstdc++ 13** — the
regression check of ADR-0177, Qt 6.8.3 from aqtinstall, CMake from Kitware, linuxdeploy / appimagetool / type-2
runtime with SHA-256 checks). Locally (Docker or Podman):

```sh
docker build -t hwio-monitor-build:22.04 -f packaging/linux/Containerfile packaging/linux
docker run --rm -u "$(id -u):$(id -g)" -v "$PWD:$PWD" -w "$PWD" hwio-monitor-build:22.04 \
    packaging/linux/build-packages.sh build/packages        # .deb, then AppImage (same build tree)
docker run --rm -u "$(id -u):$(id -g)" -v "$PWD:$PWD" -w "$PWD" hwio-monitor-build:22.04 \
    packaging/linux/check-packages.sh build/packages        # glibc ceiling, lintian, desktop, AppStream
packaging/linux/smoke-clean.sh build/packages               # clean ubuntu:22.04 / 24.04 containers
```

In a git worktree the main repository's `.git` directory must be mounted too (the version comes from
`git describe`). The full test suite in the container: `cmake --preset linux-debug -B build/c2204-debug &&
cmake --build build/c2204-debug && ctest --test-dir build/c2204-debug` (with `QT_QPA_PLATFORM=offscreen`).

- **.deb:** `/opt/hardwario-monitor/{bin,lib,plugins,qml,translations,licenses}` (private Qt, `$ORIGIN/../lib`),
  links `/usr/bin/hwio-monitor` and `/usr/bin/hwio`, desktop file, metainfo, hicolor icons, man pages, the J-Link
  udev rule `/usr/lib/udev/rules.d/60-hardwario-jlink.rules` (postinst/postrm reload udev; errors are ignored in
  containers). Dependencies from `dpkg-shlibdeps` (incl. `libstdc++6 (>= 13.1)`, `libxcb-cursor0`) plus `bluez`.
  lintian must be clean; overrides only for `/opt` and the private Qt (`deb/lintian-overrides`).
- **AppImage:** AppDir from the install tree, linuxdeploy without its Qt plugin for the remaining libraries
  (`libdbus-1` stays bundled), libstdc++ / libgcc_s in `usr/optional` with the checkrt in `AppRun` (used only when
  newer than the system's), static type-2 runtime, no update information (ADR-0116). `AppRun` starts `hwio` when
  called through a link named `hwio` or with `hwio` as the first argument, otherwise the GUI. Without FUSE:
  `--appimage-extract-and-run` or `APPIMAGE_EXTRACT_AND_RUN=1`.

## macOS (ADR-0120, ADR-0126)

```sh
cmake --preset macos-package && cmake --build --preset macos-package
cmake --install build/macos-package --prefix "$PWD/build/macos-install"   # macdeployqt (absolute prefix)
packaging/macos/sign-and-notarize.sh sign "build/macos-install/HARDWARIO Monitor.app" -    # ad hoc
packaging/macos/sign-and-notarize.sh dmg  "build/macos-install/HARDWARIO Monitor.app" out.dmg -
```

Signing is inside-out (frameworks, plugins and QML plugins, then `Contents/MacOS/hwio`, then the bundle), with the
hardened runtime, `--timestamp` (not ad hoc) and `entitlements.plist` (only
`com.apple.security.cs.disable-library-validation`, so that SEGGER's JLinkARM library and its copies load). The
`verify` step checks the strict signature, the hardened runtime and the entitlements of both binaries and that
the Bluetooth usage descriptions survived (ADR-0086). The DMG is made with create-dmg (pinned release archive,
SHA-256 checked).

The release (job `sign-macos`, ADR-0224) signs with the Developer ID, then `notarize-app` zips the bundle with
`ditto`, notarizes it with `xcrun notarytool` (App Store Connect API key) and staples the ticket to the app, so the
copy in `/Applications` carries it too. The DMG is built from the stapled app, signed, notarized and stapled
(`notarize`), and `verify-dmg` mounts it and checks the DMG and the app inside it (`codesign --verify --strict`,
`stapler validate`, `spctl`). A rejected submission prints Apple's `notarytool log`.

## Windows (ADR-0117, ADR-0120)

From a VS developer prompt (the MSVC runtime DLLs are copied app-local from `VCToolsRedistDir`), with CMake ≥ 3.30
and WiX ≥ 4 (`dotnet tool install --global wix --version 5.0.2` and
`wix extension add -g WixToolset.UI.wixext/5.0.2`):

```powershell
cmake --preset windows-package; cmake --build --preset windows-package
cmake --install build/windows-package --prefix "$PWD/build/windows-install"        # windeployqt (absolute prefix)
packaging/windows/sign.ps1 -DryRun -Files build/windows-install/hwio-monitor.exe,build/windows-install/hwio.exe
packaging/windows/build-msi.ps1 -BuildDir build/windows-package -Tree build/windows-install -OutDir build/packages
wix msi validate build/packages/hwio-monitor-<v>-windows-x64.msi
packaging/windows/build-zip.ps1 -Tree build/windows-install -Version <v> -OutDir build/packages
packaging/windows/check-zip.ps1 -Zip build/packages/hwio-monitor-<v>-windows-x64-portable.zip -Tree build/windows-install
```

`build-msi.ps1` runs CPack WIX with the build tree's `CPackConfig.cmake` but packages the installed tree as it is
(`CPACK_INSTALL_CMAKE_PROJECTS` empty, `CPACK_INSTALLED_DIRECTORIES`): no compiler, no windeployqt and no
dependency's CMake code runs. That is how the release signs the executables first and then builds the MSI from
the signed files in the sign job (ADR-0224); PR CI uses the same script on the unsigned tree.
`CPackConfig.cmake` holds absolute paths of the configure run, so the script runs in the same workspace path.

The MSI is per-machine (`%ProgramFiles%\HARDWARIO\Monitor`), with a fixed UpgradeCode (major upgrades; a
downgrade shows "A newer version of HARDWARIO Monitor is already installed."), the features "Add hwio to PATH"
(on) and "Desktop shortcut" (off; `msiexec /i <msi> /qn ADDDESKTOPSHORTCUT=1`) and a Start-menu shortcut with the
AppUserModelID `com.hardwario.monitor`. The release (job `sign-windows`) signs `hwio-monitor.exe` and `hwio.exe` in
the installed tree, builds the MSI from it, signs the MSI, extracts it (`msiexec /a`) and checks that all four
executables and the MSI have a valid HARDWARIO a.s. signature with a timestamp. Qt DLLs and the MSVC runtime keep
their vendors' signatures.

**Portable ZIP (plan 0065, ADR-0444, ADR-0446).** `build-zip.ps1` copies the installed tree into one top folder
`hwio-monitor-<v>-windows-x64/`, adds the empty marker file `portable` (the copy then reports the package kind
`zip`: About shows the full path of `hwio.exe` and no "on the PATH", licences in `licenses/`) and `README.txt`
(`portable/README.txt`, CRLF), and packs it with `cmake -E tar --format=zip`; no compiler or install script runs.
`check-zip.ps1` extracts the ZIP and checks the top folder, that its files are the tree's plus the marker and
`README.txt`, and that `hwio-monitor.exe` and `hwio.exe` have the same SHA-256 as in the tree. The portable copy has
no Start-menu entry, shortcut, uninstall entry or `PATH` change and writes nothing into the registry; its data is in
the same per-user folders as the installed app's (ADR-0445), and one GUI runs per user across copies (ADR-0447).
In the release, `sign-windows` builds the ZIP from the signed tree right after the MSI ("Portable ZIP from the
signed tree"), runs `check-zip.ps1` against that tree after the signature verification step ("The portable ZIP
holds the signed executables"), and uploads the ZIP next to the MSI in the artifact `release-windows`; the ZIP
itself carries no signature (SHA256SUMS and the provenance attestation cover it).

## OpenSSL libcrypto (Windows, macOS; plan 0041, ADR-0342)

STICKER over NFC encrypts with AES-128-CCM from OpenSSL 3's libcrypto, loaded at runtime
(`libs/crypto`). Linux packages use the system library (deb `Depends: libssl3 | libssl3t64`, AppImage: the
system's `libcrypto.so.3`). The Windows and macOS packages ship it:

| Package | File | Where |
|---|---|---|
| MSI | `libcrypto-3-x64.dll` | next to `hwio-monitor.exe` / `hwio.exe` |
| DMG | `libcrypto.3.dylib` | `HARDWARIO Monitor.app/Contents/Frameworks` (signed with the app) |

Configure the packaging build with `-DHWIO_LIBCRYPTO=<file> -DHWIO_LIBCRYPTO_SHA256=<sha256>
-DHWIO_OPENSSL_VERSION=<x.y.z>`; the SHA-256 is checked at configure time, the version goes into the third-party
notices (licence: Apache-2.0, `OpenSSL-Apache-2.0.txt`). Without `HWIO_LIBCRYPTO` the package builds with a warning
and the encrypted STICKER commands report `dependency.crypto_not_found`. The binary is never committed (CLAUDE.md).

### Source build (ADR-0504)

The shipped libcrypto is built in CI from the official source tarball of a pinned **OpenSSL 3.5 LTS** patch release
(supported until April 2030); nothing is committed. Currently **OpenSSL 3.5.10**, tarball SHA-256
`809c73022dfbda5dc7c6c6908cb838d59cbbace61c02f4e6b5cbf0b3c456ca03` (the official `openssl-3.5.10.tar.gz.sha256`).

| File | Role |
|---|---|
| `openssl/openssl.env` | the one place for the OpenSSL version + tarball SHA-256 (and NASM's, Windows) |
| `openssl/build-libcrypto.sh` | macOS: universal `libcrypto.3.dylib` (arm64 + x86_64, `lipo`), minimum macOS from `CMakePresets.json`, install name `@rpath/libcrypto.3.dylib`, ad-hoc signed; on Linux it builds `libcrypto.so.3` only to check the script |
| `openssl/build-libcrypto.ps1` | Windows: `libcrypto-3-x64.dll`, OpenSSL's `VC-WIN64A` configuration: MSVC `cl` + `nmake` + NASM (pinned, SHA-256 checked) and Strawberry Perl; OpenSSL has no x64 clang-cl configuration |

Both scripts download the tarball from openssl.org, check its SHA-256 before anything in it runs, and build only the
shared libcrypto: `no-apps no-tests no-docs no-module no-engine no-legacy no-autoload-config` (no libssl, nothing
installed, no `openssl.cnf` read automatically from the compiled-in OPENSSLDIR). They print the output path and its
SHA-256. Locally: `packaging/openssl/build-libcrypto.sh <out-dir>` (macOS) or
`packaging/openssl/build-libcrypto.ps1 -OutDir <dir>` from an x64 MSVC developer PowerShell.

CI (`ci.yml`): the jobs `libcrypto-macos` and `libcrypto-windows` build it on a cache miss (key: hash of
`packaging/openssl/`, macOS also `CMakePresets.json`) and hand it on as an artifact. The macOS and Windows test jobs
configure with `-DHWIO_TEST_LIBCRYPTO=<file>`: the build copies it next to every executable of the build tree (test
executables, `hwio`, `hwio-monitor`), where `CryptoLibrary` finds it in every build type, so the encrypted STICKER
tests run there too. `package-macos` / `package-windows` ship it (`HWIO_LIBCRYPTO`, checked: SHA-256, universal,
only in `Contents/Frameworks`, in the portable ZIP). `release.yml` builds its own copy in the `macos` and `windows`
jobs, never from the Actions cache (review L-5, as Qt); `sign-macos` signs it with the app (every Mach-O in
`Contents/Frameworks`); the Windows DLL is not Authenticode-signed (third-party file, like the Qt DLLs).

**Bump** (an OpenSSL 3.5 security release, ADR-0342: a Monitor release on Windows and macOS follows): take the new
version from <https://openssl-library.org/source/>, its SHA-256 from
`https://www.openssl.org/source/openssl-<version>.tar.gz.sha256`, put both into `packaging/openssl/openssl.env`
(the CI cache key changes with it) and check the version in this section. A new NASM: its `win64` ZIP from
<https://www.nasm.us/pub/nasm/releasebuilds/> and the SHA-256 of the download (nasm.us publishes none).

## CI (ADR-0125)

- `ci.yml` (pull requests, `main`): `package-linux`, `package-macos`, `package-windows` build unsigned packages
  after the normal jobs, run the checks above and upload them as artifacts for 7 days. `package-windows` also builds
  the portable ZIP from the MSI's installed tree, runs `check-zip.ps1`, extracts it into a path with a space and a
  diacritic and runs `hwio.exe --version --json` (`"package":"zip"`) and `hwio-monitor.exe --self-test` there, and
  checks that the MSI's tree still reports `msi`.
- `release.yml` (tags `v2.*.*`): gate (version = tag, `packaging/release-notes/<tag>.md` present, 0 unfinished
  translations in every language, `HWIO_TEST_OVERRIDES=OFF`,
  the whole `ci.yml` through `workflow_call`); build jobs `linux`, `macos`, `windows` (unsigned bundle and
  installed tree as `unsigned-*` artifacts, symbol archives); sign jobs `sign-macos`, `sign-windows` (`sign-windows`
  also builds and checks the portable ZIP from the signed tree, plan 0065); `publish` (every package present, the
  portable ZIP included, `SHA256SUMS`, build provenance attestations, **draft** release with the notes file). See
  [RELEASE.md](RELEASE.md).
- Only the sign jobs run in the environment `signing` and see its secrets or an OIDC token. They run this
  repository's packaging scripts and the packaging tools (create-dmg, CPack, WiX, `cmake -E tar`), never a compiler
  or a dependency's build code (ADR-0224, ADR-0444).

## Signing (environment `signing`, ADR-0120, ADR-0224)

The GitHub environment **`signing`** admits deployments only from tags matching `v*`; only the jobs `sign-macos` and
`sign-windows` use it. The same setup (names, Azure app, Apple certificate) is used by every HARDWARIO repository
that signs in GitHub Actions.

| Name | Kind | Use |
|---|---|---|
| `AZURE_CLIENT_ID` | variable | client id of the Entra app `github-codesign` (OIDC federated credentials, no client secret) |
| `AZURE_TENANT_ID` | variable | HARDWARIO's Azure tenant |
| `AZURE_SUBSCRIPTION_ID` | variable | subscription of the Artifact Signing account |
| `APPLE_API_KEY` | variable | key id of the App Store Connect API key used by notarytool |
| `APPLE_API_ISSUER` | variable | issuer id of the Apple team `C32QFQ68V9` |
| `APPLE_CERTIFICATE` | secret | "Developer ID Application: HARDWARIO a.s. (C32QFQ68V9)" with its private key, `.p12`, base64 |
| `APPLE_CERTIFICATE_PASSWORD` | secret | password of the `.p12` |
| `APPLE_API_KEY_P8` | secret | content of the API key's `.p8` file |

The values are set in the environment (repository settings); ask Pavel Hübner for them and for the key files.

**Windows (Azure Artifact Signing):** account `hardwario`, endpoint `https://weu.codesigning.azure.net/`,
certificate profile `hardwario` (Public Trust, `CN=HARDWARIO a.s., O=HARDWARIO a.s., L=Liberec, S=Liberecký, C=CZ`).
These names are fixed in `release.yml` and are the defaults of `sign.ps1`. Microsoft issues certificates valid for about three days and rotates them itself, so every signature carries an
RFC 3161 timestamp (`http://timestamp.acs.microsoft.com`); nothing to renew. The job logs in with GitHub OIDC
through the federated credential `github-monitor-signing` of the app `github-codesign`, subject
`repo:hardwario@28539912/monitor@1444229107:environment:signing` (the repository sends the immutable subject with
owner and repository ids; a rename keeps it, a new repository or environment needs a new credential, otherwise
the login fails with `AADSTS700213`). The app's only role is "Artifact Signing Certificate Profile Signer" on the
profile `hardwario`.

**macOS:** the Developer ID Application certificate expires on **2027-11-18**. Renewal: the team's Account Holder
creates a new certificate from a certificate signing request in developer.apple.com (the App Store Connect API
cannot create Developer ID certificates), then the new `.p12` goes into `APPLE_CERTIFICATE` and
`APPLE_CERTIFICATE_PASSWORD` of every repository that signs. The `.p12` must be readable by `security import`
(LibreSSL `/usr/bin/openssl`, or OpenSSL 3 with `-legacy`) and include the intermediate "Developer ID
Certification Authority" (G2). The API key also serves other build systems: never revoke it as part of a rotation
here. There is no Developer ID Installer certificate, so no `.pkg`.

Whoever has the `.p12`, its password and the `.p8` as files sets the secrets without the values passing through a
terminal log, then deletes the files:

```sh
base64 -i <path>/HARDWARIO-Developer-ID-Application.p12 | gh secret set APPLE_CERTIFICATE --env signing --repo hardwario/monitor
gh secret set APPLE_CERTIFICATE_PASSWORD --env signing --repo hardwario/monitor < <path>/password.txt
gh secret set APPLE_API_KEY_P8 --env signing --repo hardwario/monitor < <path>/AuthKey_<key id>.p8
gh secret list --env signing --repo hardwario/monitor
```

PR builds never see these values and are never signed.

## Troubleshooting

- **Container build fails at apt.llvm.org / the PPA:** the LLVM 21 and g++-13 packages must stay available for
  jammy (risk in plan 0015); pin a mirror or rebuild the cached image when they move.
- **`hwio-monitor --self-test` fails in the installed tree:** run it with `QT_DEBUG_PLUGINS=1` and check
  `qml/` against `HWIO_LINUX_QML_MODULES` / `HWIO_LINUX_QT_PLUGINS` (cmake/HWioPackaging.cmake).
- **AppImage does not start without FUSE:** `--appimage-extract-and-run`.
- **notarytool: Invalid:** the sign job prints `xcrun notarytool log <submission id>`; it names the file and the
  problem (usually an unsigned Mach-O, a missing hardened runtime or a missing secure timestamp).
- **`security import` fails with a MAC error:** the `.p12` uses OpenSSL 3 defaults; rebuild it with LibreSSL or
  `-legacy`.
- **`AADSTS700213 … presented assertion subject 'repo:…'`:** the federated credential does not match the subject
  GitHub sends; compare the subject in the error with the one above and with the federated credentials of
  `github-codesign` (`az ad app federated-credential list`).
- **SmartScreen still warns ("More info", "Run anyway"):** a new certificate has no reputation yet; not a signing
  failure.
- **A failed sign job:** fix the cause and rerun only the failed jobs (`gh run rerun <run id> --failed`); the
  release stays a draft until a maintainer publishes it.
- **WiX errors about extensions:** the WiX extension version must match the WiX tool version (`WIX_VERSION`).
