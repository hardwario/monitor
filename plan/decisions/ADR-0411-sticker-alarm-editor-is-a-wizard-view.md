# ADR-0411 — The STICKER alarm editor is a wizard view of the device tab

- **Status:** Accepted
- **Date:** 2026-11-24
- **Decided by:** Matej Strnad, 2026-11-23 ("Wizard view"; plan [0042](../features/0042-sticker-nfc-gui-core.md),
  amendment 2026-11-24)

## Context

Plan 0042 (approved 2026-11-06) described adding and editing an alarm on the STICKER Configuration page as an
"add/edit/delete dialog with the Manager alarm-wizard steps" (`AlarmDialog.qml`). Plan 0052 (ADR-0386, ADR-0387)
later replaced modal wizard and content dialogs by views in the page area of the tab; only small confirmations
(`ConfirmDialog`) stay modal. The alarm editor had to be placed in that model. The HARDWARIO Manager app edits an alarm
in several steps (its alarm wizard; `~/src/manager`, referenced from `widgets/config_sections.dart`).

## Options considered

1. **A wizard view** (ADR-0386): the tab's `WizardViewModel`, a wizard class with the Manager's alarm-wizard steps,
   shown by `WizardView.qml` in the tab's page area (chosen).
2. A single content view (ADR-0387) with the whole alarm form on one screen.
3. A modal dialog, as plan 0042 first said (contradicts ADR-0387).

## Decision

- Adding or editing an alarm opens a **wizard view** of the STICKER device tab: the tab's `WizardViewModel`
  (ADR-0386), a C++ wizard class (ADR-0067 step machine) whose steps follow the Manager's alarm wizard, rendered by
  `components/WizardView.qml`. No `AlarmDialog.qml`.
- The ADR-0386 rules apply unchanged: one wizard per device tab (opening the alarm editor while another wizard of the
  tab runs is refused and the running one is shown), the rail stays usable, Esc = Cancel, Enter = default button.
- Finishing the wizard changes the **form** of the Configuration page (the alarm list model, highlighted as changed);
  nothing is sent to the STICKER until "Save to device". Cancel leaves the form as it was.
- Deleting an alarm and the unsaved-changes guard stay `ConfirmDialog` confirmations (ADR-0387).

## Consequences

- The alarm editor gets the full page area and the ADR-0384 scroll hints; the Configuration form stays reachable
  through the rail while the wizard is open.
- One more wizard class with ViewModel unit tests (step transitions, validation per step) and a Qt Quick test.
- The alarm steps must fit the ADR-0067 step kinds. How the field-editing steps map onto them (an `Embedded` step
  with a named alarm-fields control, or a new step kind), how the launcher passes "add" / "edit alarm N", and what
  happens to an open alarm wizard on "Read from device", "Revert" or a tag change are open points of plan 0042, to be
  settled with the user before that step is implemented.
