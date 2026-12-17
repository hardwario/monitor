# ADR-0446 — A portable copy is the MSI's binaries plus a marker file; its package kind is `zip`

- **Status:** Accepted
- **Date:** 2026-11-30
- **Decided by:** Matej Strnad (2026-11-30, "Approve as recommended", plan 0065 D2, D2a)

## Context

The package kind is compiled in (`HWIO_PACKAGE_KIND`) and decides what About, `hwio --version --json` and the
diagnostic report say, whether the update check runs, where the licence files are and whether About claims that
`hwio` is on the `PATH`. A portable copy must not report `msi`.

## Options considered

1. **The same signed binaries as the MSI; a marker file switches the reported kind at run time (chosen).**
2. A compiled kind: a second link of both executables, a second pair of signatures and of `.pdb` files, and an MSI
   and a ZIP with different executables (the Linux deb / AppImage precedent of ADR-0121 has no signing and no
   per-package symbols).
3. No distinction (it would report `msi` and claim `hwio` is on the `PATH`).

Name of the kind: `zip` (chosen; kinds are named after the format), `portable`, `windows-zip`.

## Decision

- The ZIP contains an empty file **`portable`** next to the executables.
- `hwio::packageKind()` in `libs/core` returns the compiled kind, except on Windows when `portable` is next to the
  executable: then **`zip`**. It is resolved once, finds the executable's folder through the OS (works before a
  `QCoreApplication` exists), and its rule is a pure function with unit tests. Every reader of the compiled kind
  uses it.
- For `zip`: licences in `licenses` next to the executable, About shows the full path of `hwio.exe`, `hwio` is not
  reported as on the `PATH`, the automatic update check runs (it is not `dev`).
- No build is configured as `zip`; `HWIO_PACKAGE_KINDS` is unchanged.

## Consequences

- One build, one signing, one set of symbols; the executables in the MSI and the ZIP are byte-identical.
- The package kind is no longer a compile-time constant for its readers.
- A user who deletes `portable` gets a copy that calls itself `msi`; cosmetic, and `README.txt` says not to remove it.
