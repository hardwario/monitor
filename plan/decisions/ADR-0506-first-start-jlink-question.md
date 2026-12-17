# ADR-0506 — First start asks "Will you use a J-Link?" unless J-Link Software is found

- **Status:** Accepted
- **Date:** 2026-12-11
- **Decided by:** Matej Strnad (interview and decisions of 2026-12-11, plan
  [0078](../features/0078-first-start-jlink-question.md) U1–U5, D1–D7, D10, D12). Amends ADR-0392 (0056 D-5 "Welcome
  at once, no J-Link check") and ADR-0071 (when the setup wizard opens).

## Context

Many users connect CHESTER over Bluetooth only, yet the setup wizard and every start ask for J-Link Software. The user
asked (2026-12-11): "at first run, ask if the app will be used with jlink, or not", "but also skip it, if jlink SW is
already installed".

## Options considered

1. A yes / no question on Welcome, skipped when J-Link Software is found. Chosen.
2. A multi-choice "which hardware do you have" question. Not chosen by the user.
3. How "installed" is known before Welcome: (A) a file-system lookup (`locateLibrary`, no library load); (B) wait
   for the full `jlink-software` check (up to 5 s); (C) show the question and hide it when the check arrives. (A) chosen.

## Decision

- Before Welcome, `StartupCheck` runs the quick lookup `locateLibrary(locatorOptions())`: file system only, never
  loads the library. Any version found counts as installed; an override that is set but missing counts as not
  installed (D2). 0056 D-5 still holds for the full check: Welcome does not wait for it.
- Found → `ui/useJLink = on`, no question. Not found → Welcome shows a block "Will you use a J-Link?" below the mode
  cards (D3), **Yes** preselected, stored on any exit from Welcome (D4).
- **No** → setup steps Welcome · Done (D5); later starts run no J-Link check and never show "J-Link Software is
  needed".
- Upgrading users (D7): the skip rule wins. With J-Link Software found they are not asked (`on` is stored). Without it
  they are asked once, even after a completed setup: Welcome opens without the mode block and with the J-Link question,
  in place of the "J-Link Software is needed" variant for that start, also when "Don't show at start" is set.
- Settings keys `ui/useJLink` (`on` / `off`, missing = not asked) and `ui/offerJLink` (bool) (D6).
- The "J-Link Software is needed" variant gets "I don't use a J-Link", which turns J-Link off (D10).
  Help › Setup wizard… always shows the question, prefilled (D12).

## Consequences

- A Bluetooth-only user meets no J-Link step and no J-Link warning.
- The lookup runs on the GUI thread before Welcome (as the constructor lookup in `app_view_model.cpp:276` already
  does); its result is reused.
- Welcome carries two questions and must still fit the minimum window size in every language.
