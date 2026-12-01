# ADR-0456 — STICKER alarm wizard: `Embedded` step, a launcher argument, and it counts as unsaved changes

- **Status:** Accepted (completes ADR-0411)
- **Date:** 2026-12-01
- **Decided by:** Matej Strnad (2026-12-01, "Embedded step + argument", "Counts as unsaved"; plan [0042](../features/0042-sticker-nfc-gui-core.md), amendment 2026-12-01)

## Context

ADR-0411 made the alarm editor a wizard view and left four points open (plan 0042, "Open points added 2026-11-24"):
how the field-editing steps map onto the ADR-0067 step kinds, how the launcher says "add" or "edit alarm N", what
happens to an open alarm wizard when the form under it is replaced, and whether it counts as unsaved changes.

## Options considered

- Steps: (a) the existing `Embedded` step kind with a named alarm-fields control; (b) a new schema-driven "Form" step kind.
- Form replaced under an open wizard: (a) the wizard counts as unsaved changes and the existing guard asks;
  (b) cancel silently with a notice; (c) keep the wizard and apply it to the new form.

## Decision

- The field-editing steps are `Embedded` steps with named controls in `qml/sticker/config/`. No new step kind.
- `WizardLauncher` gets one generic argument: `start(wizardId, tabIndex, arguments)` with a `QVariantMap`
  (`{"mode": "add"}` / `{"mode": "edit", "index": N}`); wizards without arguments are unchanged.
- An open alarm wizard **counts as unsaved changes**. "Read from device", "Revert to read values", another STICKER
  placed on the reader and closing the tab go through the existing unsaved-changes guard (`ConfirmDialog` Discard /
  Stay); Discard cancels the wizard. A page switch does not ask (the rail stays usable, ADR-0386).
- When the STICKER only leaves the reader (the tab goes read-only and keeps its form, plan 0042), the wizard stays;
  Finish still changes the form only.

## Consequences

- The wizard engine changes by one optional argument; the alarm editing logic lives in the C++ wizard class and the
  config ViewModel, not in QML.
- Plan 0043 reuses the same wizard for a template's alarms through the global wizard instance (ADR-0457).
