# ADR-0457 — STICKER tools: pages of Tools, a global templates page, wizards for apply and vendor changes

- **Status:** Accepted
- **Date:** 2026-12-01
- **Decided by:** Matej Strnad (2026-12-01; plan [0043](../features/0043-sticker-nfc-gui-tools.md), amendment 2026-12-01, open points 1–5)

## Context

Plan 0043's amendment of 2026-11-24 applied "views, not dialogs" (plan 0052, ADR-0386, ADR-0387) and left five UX
points open: long operations against the one-content-view rule, the template apply review, short text prompts and the
vendor-change progress, the place of the global templates area, and the alarm wizard in the template editor.

## Decision

1. **Tools are pages.** Batch, history, 1-Wire slots, LoRaWAN keys, vendor changes and the debug tools are sub-pages of
   the STICKER tab's **Tools** page (a list of tools; each tool page has Back). They keep their state per tab, survive
   a tab switch, and a running batch scan or history download continues. None is an ADR-0387 content view.
2. **Apply template is a wizard view of the STICKER tab** ("Apply template"): choose template → read the device →
   review the differences → write → result, with progress and Cancel (ADR-0386, one wizard per tab).
3. **Change secret key and Vendor reset are wizard views** of the tab, one wizard each: explain → confirm → progress
   (up to the restart window) → result naming the key that is valid now. The key file is written before anything is
   sent (ADR-0344). The confirm step replaces the `ConfirmDialog` plan 0043 named for them.
4. **Short text inputs are inline fields** in the page (rename in the template list row; "new from hex" and the claim
   code token as a field with a button). No popup, no content view.
5. **STICKER templates are a global page** (like Settings), reachable without a device. Editing a template's alarms
   there uses the one **global wizard instance** (ADR-0386) with the alarm wizard of ADR-0411 / ADR-0456.

## Consequences

- Three more wizard classes (apply template, change secret key, vendor reset) with ViewModel unit tests.
- No tool screen needs the "runs an operation" exception of ADR-0387.
- While the global wizard runs (a template's alarm), other global wizards are refused as ADR-0386 says.
