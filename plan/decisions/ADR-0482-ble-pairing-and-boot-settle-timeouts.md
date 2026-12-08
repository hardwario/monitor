# ADR-0482 — Timeouts for Bluetooth pairing with the own agent and for the boot settle

- **Status:** Accepted
- **Date:** 2026-12-08
- **Decided by:** Matej Strnad (2026-12-08: "Yes, 60 s", "Yes, 65 s", "Yes, keep it") (plan
  [0069](../features/0069-rc6-test-feedback.md), U7, U8, U9). Adds to ADR-0471 and ADR-0425.

## Context

- **Qt's pair request (ADR-0471):** with the app's own BlueZ agent (ADR-0471), Qt's `requestPairing` sends
  `Device1.Pair` with the default D-Bus timeout of about 25 s. A user who takes longer to type the passkey gets
  "passkey not entered in time", although BlueZ would keep waiting.
- **The link's own deadline:** `NusLink`'s pairing deadline (60 s) starts a few ms before the pair request. With
  both at 60 s, it always fires first, and the user sees `ble.not_paired` instead of the passkey message.
- **Boot settle (ADR-0425):** the settle after an attach (300 ms of RTT quiet, at most 3 s) adds up to 3 s to
  every connect. ADR-0425 did not state what that does to the connect timeout.

## Options considered

1. **Keep Qt's call and its 25 s limit.** Rejected: too short for typing the passkey.
2. **App calls `Device1.Pair` itself with 60 s; link deadline stays 60 s.** Rejected: the link deadline wins the
   race, so the user never sees the passkey message.
3. **App calls `Device1.Pair` with 60 s; link deadline 65 s; connect timeout grows by the 3 s settle.** Chosen.

## Decision

- **U7, pair request:** on Linux, when the own agent is registered, the app calls `org.bluez.Device1.Pair` itself
  on `QDBusConnection::systemBus()`. The call is asynchronous, with `passkeyTimeout` = 60 s, the same constant as
  the passkey-request expiry. Without the agent, and on other platforms, Qt's `requestPairing` is used unchanged.
- **U8, link deadline:** `LinkTiming::pairingDeadline` = `passkeyTimeout` + 5 s = **65 s**, enforced by a
  `static_assert`. The CLI connect wait is 100 s; the CLI `ble pair` wait stays 95 s; the GUI's pair wait stays
  90 s. Each of these is longer than the deadlines it waits for, enforced by `static_assert`.
- **U9, connect timeout:** `connectTimeoutFor` includes the boot settle (`bootSettleMax`, 3 s). The J-Link connect
  timeouts grow from 35.5 s to **38.5 s** and from 80.5 s to **83.5 s**.

## Consequences

- **What users see:** a user who never types the passkey sees "passkey not entered in time" after 60 s.
- **Hardware check H1:** whether BlueZ or the kernel ends pairing earlier than 60 s is open until H1.
- **Slower failures:** a failing J-Link connect takes up to 3 s longer before it reports an error.
- **Keeping the budgets in order:** changing one of these values means updating the `static_assert`s that keep the
  waiting budgets ordered.
