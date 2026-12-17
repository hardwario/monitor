# 0081 — HARDWARIO brand manual in the app, CLI and docs

- **Status:** Approved (2026-12-14, Matej Strnad)
- **Milestone:** release 2.1
- **Author:** Claude (interview with Matej Strnad, 2026-12-14)
- **Related ADRs:** ADR-0520 (brand manual adopted, palette), ADR-0521 (Lucide icons), ADR-0522 (fonts),
  ADR-0523 (logo, lockup, gradient, app icon), ADR-0524 (writing style), ADR-0525 (status never colour alone),
  ADR-0526 (motion). Supersedes the palette values of ADR-0047 and the icon set of ADR-0060; amends ADR-0048.
- **Depends on:** nothing technically. It touches every QML file and every `.ts` file, so it is merged **after** plans
  0078, 0079 and 0075 (merge order 0078 → 0079 → 0075 → 0081) and rebased on them.

## Context

HARDWARIO has a new brand manual, **HBG.261028.01 revision 1 (October 28, 2026)**, *HARDWARIO Brand Guidelines*,
74 pages. It is a draft for approval that replaces the 2023 brandbook; dark mode (p25–26), the Blue info status
(p22) and motion (p70) are marked PROPOSAL. The PDF is not stored in the repository; the plan cites it by number
and page.

The app was built without a brand guide (ADR-0047: "no brand guide was provided", open question 16). Today:

- `app/gui/qml/Theme.qml` holds every colour: blue accent `#0B5FCC` (light) / `#79B8FF` (dark), GitHub-style dark
  ground `#1E1F26`, amber/red text for warnings and errors.
- Fonts (ADR-0048): Inter 4.1 Regular / Medium / SemiBold and JetBrains Mono 2.304, bundled.
- UI icons (ADR-0060): about a hundred Google Material Symbols Outlined SVGs in `app/gui/assets/icons/`.
- No HARDWARIO logo anywhere in the GUI; About is text only. The app icon (ADR-0272) is the red/grey symbol filling a
  white square edge to edge.
- Names are already written consistently ("HARDWARIO Monitor", CHESTER, STICKER).

The user asked (2026-12-14) to "reflect the brand manual" and chose, in the interview, to cover colours and themes,
logo and About, UI icons and fonts, and writing style, all in release 2.1.

## Goals / Non-goals

Goals:

1. Light and dark themes use only brand colours (p21–26), including the dark-mode proposal.
2. Inter (Regular 400, SemiBold 600, Bold 700) for the UI, **Roboto Mono** for the console, log and codes (p28).
3. Every UI icon is a **Lucide** icon, outline, one colour (p36).
4. The **HARDWARIO MONITOR lockup** (or, until it exists, the plain HARDWARIO logo) on Settings › About and on the
   first-start Welcome step, with a short gradient rule under it (p9–16, p23).
5. Status is never shown by colour alone (p22, p26).
6. GUI strings, CLI output, docs in five languages and release notes follow the writing rules (p56–58), with names
   never declined in any language.
7. Animations 200–400 ms ease-out, no bounce (p70).
8. All values stay in `Theme.qml` / one icon folder / `i18n/GLOSSARY.md`, so a later revision of the manual changes
   numbers and files, not code.

Non-goals:

- **App icon:** kept as it is (user decision D5, ADR-0523), although the manual shows the symbol with margins.
- **Wizard pictures** (3D renders of plan 0074, device photos): out of scope (D10); a later plan may use isometric
  masters from the artwork library.
- Installer artwork (WiX banners, DMG background): not changed (D6).
- Logo or gradient in working screens (device tabs, console, Flash, Settings other than About).
- The approved "About HARDWARIO" company paragraph (p60): not shown in the app.
- New features; behaviour stays the same apart from what is listed here.

## User experience

### Colours (ADR-0520)

`Theme.qml` tokens get these values. Tints are computed in sRGB over the ground named; every text/ground pair keeps
the ADR-0047 rule (WCAG AA, at least 4.5:1, large text 3:1) and is checked by a test.

| Token | Light | Dark | Source |
|---|---|---|---|
| bg | `#FFFFFF` White | `#16161D` ground | p22, p25 |
| surface | `#F5F5F5` Panel | `#252532` Ink | p22, p25 |
| surfaceRaised | `#FFFFFF` | `#2E2E3A` Mist (dark) | p22, p25 |
| consoleBg | `#FFFFFF` | `#16161D` | p22, p25 |
| border | `#DCDCDC` Hairline | `#3B3B46` | p22, p25 |
| text | `#252532` Ink | `#FFFFFF` | p21, p25 |
| textMuted | `#6B6A6A` Gray | `#D1D5DB` light gray | p21, p25 |
| accent (links, focus, structure) | `#016AD4` Blue | `#009CFA` Sky | p21, p25 |
| accentSoft | 12 % Blue on White | 16 % Sky on ground | p22, p26 |
| accentFill (primary buttons) | `#016AD4` | `#009CFA` | p68, p25 |
| textOnAccentFill | `#FFFFFF` | `#16161D` (ground on Sky, 6.1:1) | p24, p26 |
| success | `#2E7D4F` Green | `#34C47A` | p22, p26 |
| warning | `#C76A00` Amber | `#F59E0B` | p22, p26 |
| error | `#E30427` Red | `#F43F5E` light red | p22, p26 |
| info | `#016AD4` Blue | `#009CFA` Sky | p22, p26 (proposal) |
| statusTint (message grounds) | 12 % of the status colour on White | 16 % on ground | p22, p26 |
| logDebug | `#6B6A6A` | `#D1D5DB` | — |
| selection | 12 % Blue on White | 24 % Sky on ground | manual silent |
| findMatch / findCurrent | 24 % / 48 % Amber on White | 24 % / 48 % Amber on ground | manual silent |
| scrim | Ink at 42 % | black at 50 % | manual silent |

- Red is the failure colour only; it is not used for selection, primary buttons or highlights (p24). Accent stays
  blue.
- Amber is never a text colour or a text ground in the light theme (3.8:1, p22).
- `onAccent`, `errorPanelBg`, `warningPanelBg` become `textOnAccentFill` and `statusTint(...)`; the implementing agent
  may rename tokens, but every component keeps reading colours only from `Theme`.
- `plan/gui/design-system.md` is updated with the table.

### Status (ADR-0525)

- A status message (error panel, warning banner, info banner) = status disc or icon in the status colour + **Ink
  text** (white in dark) on the status tint. No coloured message text.
- Console and log: warning and error lines keep normal text colour and get a **level marker** in front (a coloured
  disc or icon in the gutter, plus the level letter already in the line). Debug lines stay muted.
- Chips and badges carry a word or icon, never colour alone.

### Fonts (ADR-0522)

- UI: Inter Regular 400, SemiBold 600, **Bold 700** (added). Inter Medium 500 is removed (no token uses it).
- Console, log, serial numbers, addresses, hex: **Roboto Mono** Regular and Bold (OFL / Apache-2.0, pinned version and
  SHA-256 in `app/gui/assets/fonts/README.md`, Git LFS). JetBrains Mono is removed. The user's console font size
  setting stays.
- Sizes stay (13 / 12 / 18 px); line height at least 1.4 for text, 1.3 for titles (p30). Capitals only for short labels,
  Bold, tracking 0.07 em (p31). No italics for emphasis.

### Icons (ADR-0521)

- Every icon in `app/gui/assets/icons/` is replaced by its Lucide counterpart (lucide.dev, ISC licence, pinned
  release, 24 px grid, 2 px stroke, outline). The mapping Material name → Lucide name is a table in
  `app/gui/assets/icons/README.md`; the file names used by QML stay (or `Theme.icon()` maps them), so call sites do not
  change.
- Colour: Navy `#06367A` in the light theme, White in the dark theme (p36); `textOnAccentFill` on filled buttons;
  `textMuted` when disabled; a status icon takes its status colour (it is the "disc" of ADR-0525). Never multicolour,
  filled or gradient.
- Sizes 16, 24 or 32 px. Today's 20 px icon size becomes 16 or 24 per place (the agent lists which in the plan).
- An icon with no good Lucide counterpart stops implementation and is asked about (no other set mixed in).

### Logo, lockup, gradient (ADR-0523)

- **Settings › About** and the **Welcome** step of the setup wizard show at the top:
  - the official **HARDWARIO MONITOR lockup** (one-line form) when its SVG files are in
    `app/gui/assets/brand/`; until then the plain **HARDWARIO logo** from the public logo pack
    (www.hardwario.com/downloads/brand/hardwario-logo-pack.zip, p72) with "HARDWARIO Monitor" as an Inter SemiBold
    title below it, outside the clear space. Replacing the plain logo by the lockup later is a file change only.
  - The lockup is never assembled by hand (p13, p16). Google Drive was searched on 2026-12-14: it holds only older
    logo JPGs, no lockup.
  - Version: primary on the light theme, the **dark-mode** version (light red `#F43F5E` / gray `#D1D5DB`) on the dark
    theme, because the dark ground `#16161D` is darker than Ink (p9–10). If the pack has no dark-mode version, the
    reversed version is used and this is reported.
  - At least 120 px wide (horizontal logo, p11); clear space of half the symbol height on all sides.
  - A short gradient rule (Red `#E30427` → Sky `#009CFA`, left to right, 3–4 px high) under the logo block. Nowhere
    else (D9).
- The logo pack is downloaded by the implementing agent after asking the user (filename, source, size). The SVGs are
  text; they go to plain Git if under 100 KB, else LFS (ADR-0112). PNGs go to LFS. The pack's licence/usage note is
  kept next to the files.
- The app icon is not changed (D5).

### Writing style (ADR-0524)

Applies to GUI strings, CLI English output, `docs/{en,cs,de,pl,sk}`, release notes and `i18n/GLOSSARY.md`:

- HARDWARIO always capitals; product families in capitals (CHESTER, STICKER, EMBER, FIBER, GAUGER, TOWER, COOPER,
  WIMBER); variants "CHESTER Clime"; hardware types "CHESTER-M". **Names are never declined, pluralised or made
  possessive in any of the five languages** ("three CHESTER units", "zařízení CHESTER", "Gerät CHESTER",
  "urządzenie CHESTER", "zariadenie CHESTER"). The glossary gets a section with the patterns per language.
- Sentence case for headings, buttons, labels and menu items; no exclamation marks; no em dash (en dash only for
  ranges and empty cells); "approx." not a tilde.
- Non-breaking space between a number and its unit or %, and as the thousands separator; decimal point in English,
  decimal comma in cs/de/pl/sk.
- Absolute dates (English "December 14, 2026", Czech "14. prosince 2026", others by locale long format) and 24-hour
  time. Relative times ("2 minutes ago") are replaced or shown with the absolute time.
- US spelling, no serial comma in English; Czech "vy" in lowercase.
- Literal strings (commands, on-screen labels, what the user types) keep punctuation outside the quotes.
- Docs screenshots are regenerated with the new look.

### Motion (ADR-0526)

- QML transitions 200–400 ms, `Easing.OutCubic` (or similar ease-out); no bounce, elastic, overshoot or 3D.
  Durations are `Theme` tokens.
- Functional busy and progress indicators may keep rotating (D13).

## CLI

No new commands or options. CLI English text follows the writing style (ADR-0524): sentence case, no em dash, non-
breaking space rules where output is meant for people (not in `--json`, not in machine-readable columns). `--json`
output is unchanged byte for byte apart from human-readable message strings.

## Design

- **Theme:** `app/gui/qml/Theme.qml` (values above), new tokens `info`, `statusTint`, motion durations and easing.
  A C++ or QML test computes the contrast of every text/ground pair used in both themes and fails under the limits.
- **Status marker:** console delegate and log view draw the level marker; error/warning panels use the tint. No
  backend change; `hwio::Error` texts are unchanged except for the writing pass.
- **Icons:** `app/gui/assets/icons/` replaced, `Icon.qml` keeps runtime recolouring (Lucide SVGs use
  `stroke="currentColor"`; the recolouring path is checked to work with strokes). `LICENSE-Apache-2.0.txt` for
  Material is removed, Lucide `LICENSE` (ISC) added, `THIRD-PARTY` notices updated.
- **Fonts:** `app/gui/src/fonts.cpp` registers the new set; `app/gui/assets/fonts/README.md` lists versions and
  SHA-256; the about-licences list is updated.
- **Brand assets:** `app/gui/assets/brand/` (logo SVGs, later the lockup), `BrandLogo.qml` component that picks the
  version for the theme and enforces minimum width and clear space.
- **Strings:** the writing pass edits English source strings, then `update_translations`, then every `.ts` file is
  translated so that 0 unfinished entries remain in cs, de, pl and sk (ADR-0208). Docs edited in all five languages.
- **Threads, errors, limits:** no change. No new `hwio::Error` codes. No new dependencies besides two font families
  and the Lucide SVG files, all pinned.

## Decisions requiring user confirmation

| # | Question | Options | Decision (by user, 2026-12-14) | ADR |
|---|---|---|---|---|
| D1 | Scope | colours / logo / icons + fonts / writing style | **All four** | ADR-0520 |
| D2 | Draft manual, dark mode marked PROPOSAL | adopt now / light only / wait | **Adopt now, revisit** (values in one place) | ADR-0520 |
| D3 | UI icons | Lucide / keep Material | **Switch to Lucide** | ADR-0521 |
| D4 | Console font | Roboto Mono / keep JetBrains Mono | **Roboto Mono** | ADR-0522 |
| D5 | App icon | symbol with margins / stacked lockup / keep | **Keep current icon** | ADR-0523 |
| D6 | Logo places | About / Welcome / installers | **About and Welcome** (no installer artwork) | ADR-0523 |
| D7 | Languages for writing rules | all five / en + cs | **All five** | ADR-0524 |
| D8 | Release | split 2.1 / 2.2, all 2.1, all 2.2 | **All in 2.1** | — |
| D9 | Gradient | About + Welcome / also page titles / nowhere | **Only About and Welcome** | ADR-0523 |
| D10 | Wizard pictures | out of scope / include | **Out of scope** | — |
| D11 | Logo files | user provides / download pack | **Download the logo pack** (agent asks before downloading) | ADR-0523 |
| D12 | Logo block on About / Welcome | official lockup / logo + text | **Official HARDWARIO MONITOR lockup**; source: "check Google Drive" → not found there on 2026-12-14, so the plain logo + title is used until the lockup SVG is added | ADR-0523 |
| D13 | Warning / error text | Ink text + marker / amber text | **Ink text + amber or red marker** | ADR-0525 |
| D14 | Writing pass reach | app, CLI and docs / app only | **App, CLI and docs** (release notes, glossary, screenshots) | ADR-0524 |
| D15 | Motion | keep busy spinners / no spinners | **Keep busy spinners**, otherwise 200–400 ms ease-out | ADR-0526 |

## Implementation steps

- [ ] 1. ADRs, `plan/gui/design-system.md`, open question 16 closed with a pointer to ADR-0520.
- [ ] 2. Theme: new values and tokens, contrast test for both themes, motion tokens; fix components that hard-code
  or misuse colours (red as highlight, amber text).
- [ ] 3. Status: tints for panels and banners, level markers in console and log; Qt Quick tests.
- [ ] 4. Fonts: Roboto Mono and Inter Bold in, JetBrains Mono and Inter Medium out; README with SHA-256; LFS; licences.
- [ ] 5. Icons: Lucide pinned, mapping table, all SVGs replaced, `Icon.qml` stroke recolouring, sizes 16 / 24 / 32;
  licences and third-party notices. Stop and ask for any icon without a counterpart.
- [ ] 6. Logo: ask the user, download the pack, add SVGs to `app/gui/assets/brand/`, `BrandLogo.qml`, About and Welcome
  with the gradient rule; layout test at 960 × 600 in all five languages (Welcome already carries the 0078 question).
- [ ] 7. Motion: durations and easing from `Theme`, no bounce.
- [ ] 8. Writing pass, English: GUI strings, CLI text, `hwio::Error` texts, docs/en, release notes; glossary section on
  names and typography.
- [ ] 9. Translations: `update_translations`, cs / de / pl / sk with names never declined, docs in cs / de / pl / sk;
  `check_translations` 0 unfinished.
- [ ] 10. Screenshots in docs regenerated (light and dark).
- [ ] 11. Verification (below), plan status updated.

## Tests and verification

- linux-debug ctest, ASan + UBSan, TSan, clang-tidy (zero findings), clang-format, `all_qmllint`, `check_translations`,
  `tools/check-lfs.sh`, `tools/check-includes.sh`; CI on Windows and macOS.
- New: contrast test over every used text/ground pair in both themes; a test that no QML file outside `Theme.qml`
  contains a colour literal; a test that every icon file referenced by QML exists and is a Lucide icon from the
  mapping table; About and Welcome layout tests in five languages at 960 × 600 with both themes.
- A string check (script or test) over the English source and the `.ts` files: no em dash, no "!" at the end of UI
  strings, no "Hardwario", no declined product names from a per-language list of forms (e.g. "CHESTERu",
  "CHESTERa", "CHESTERem", "CHESTERs").
- Manual: screenshot review of every page in light and dark against the manual (p21–26, p36), on Linux, Windows and
  macOS; the logo at 100 % and 200 % scaling; high-contrast mode of each OS still readable.

## Risks and open points

- **The manual is a draft.** Dark mode, info status and motion may change; values are kept in one place to make that
  cheap (D2).
- **Lockup not available.** Not on Google Drive; the artwork library is "on request" (ask@hardwario.com). Until the
  SVG arrives About and Welcome show the plain logo + title. Open: who requests it.
- **App icon deviates** from p12 (no margins) by user decision D5; the macOS grey-squircle issue of plan 0033 stays.
- **Size of the change:** every QML file, ~100 icons, every `.ts` file and all docs. It conflicts with any branch
  touching QML or translations; it is merged last in 2.1 and rebased on 0078, 0079 and 0075. Running plans 0076, 0077
  and 0080 must follow the new rules once this lands.
- **Translation quality:** never declining names makes cs / sk / pl sentences longer; the translators rephrase
  ("zařízení CHESTER") rather than leave grammatical errors.
- **Icon recolouring** with strokes instead of fills may need a change in `Icon.qml`.
- The manual is silent on hover / pressed / focus / disabled states, console colours and high contrast; the values
  chosen for those are listed in `plan/gui/design-system.md` and marked "not from the manual".
