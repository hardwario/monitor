# ADR-0444 — A portable ZIP is the second Windows package

- **Status:** Accepted
- **Date:** 2026-11-30
- **Decided by:** Matej Strnad (2026-11-30, "Approve as recommended", plan 0065 D3, D4, D6, D7)

## Context

The only Windows package is the per-machine MSI (ADR-0117); it needs administrator rights, and ADR-0117 records
that users without them cannot install version 2. The installed tree the MSI is built from is already
self-contained and relocatable (Qt DLLs, plugins, QML, translations, licences, the MSVC runtime app-local), and the
app writes nothing into the registry.

## Options considered

1. **A ZIP of the signed installed tree as a release asset from 2.0.0-rc.6 on (chosen).**
2. Only the unsigned CI artifact of `package-windows` at first; a release asset after a later decision.
3. A release asset from 2.0.0 final on.
4. A per-user MSI or MSIX (ADR-0117 rejected MSIX; a per-user MSI still installs).

Signing: the same signed executables as in the MSI (chosen), or an unsigned ZIP.
Layout: `-portable.zip` with one top folder and a `README.txt` (chosen); no suffix; files at the top level.

## Decision

- **Asset:** `hwio-monitor-<v>-windows-x64-portable.zip`, from **2.0.0-rc.6** on (or the first release after plan 0065
  is merged), called "new, please test" in that release's notes. It stays for 2.0.0 only if the manual matrix of
  plan 0065 passes.
- **Contents:** one top folder `hwio-monitor-<v>-windows-x64/` with the installed tree as in the MSI, the marker
  file of ADR-0446 and a short English `README.txt`. Qt stays dynamic and replaceable (ADR-0002, ADR-0119). No SEGGER
  software, no nRF Util (ADR-0006, ADR-0016).
- **Signing:** the ZIP is built in the job `sign-windows` after the executables are signed, from the same tree as
  the MSI: `hwio-monitor.exe` and `hwio.exe` in the ZIP are byte-identical to the signed ones in the MSI (checked by
  SHA-256). The ZIP itself carries no signature; `SHA256SUMS` and the build provenance attestation cover it.
- **Tools in the sign job:** `packaging/windows/build-zip.ps1` and `check-zip.ps1` of this repository and
  `cmake -E tar --format=zip`. No compiler, no install script, no new secret, no additional signing request
  (amends the tool list of ADR-0224).
- **What a portable copy does not have:** Start-menu and desktop shortcuts, an uninstall entry, `hwio` on the
  `PATH` (amends ADR-0122 for this package: About shows the full path, as on macOS).
- **J-Link:** SEGGER J-Link Software and its USB driver stay a separate install that needs an administrator once.
  The docs say so plainly; a portable copy without it works over Bluetooth and in remote support only. No
  investigation of an administrator-free J-Link setup in plan 0065.
- A release has five packages plus `SHA256SUMS` (amends the asset list of ADR-0125, after ADR-0443).

## Consequences

- Users without administrator rights can run version 2; a release candidate can be tried next to an installed
  version.
- Two Windows packages are verified per release (the matrix and `packaging/RELEASE.md` grow).
- The ZIP steps of `sign-windows` first run on a real tag; a bug there needs a new commit and a new tag and holds
  back the MSI too. Everything except the upload is therefore exercised by `package-windows` on every pull request.
- Extracting a new version over an old folder can leave stale files; the versioned top folder and the docs steer
  away from it.
- ADR-0224 was decided by Pavel Hübner; he sees this ADR before the first tag that uses it.
