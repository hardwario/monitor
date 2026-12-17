# 0080 — Mobile hand of Monitor through the Manager app (exploratory)

- **Status:** Draft
- **Milestone:** not set (the user orders the new plans at approval, 2026-12-11)
- **Author:** Claude, for Matej Strnad, 2026-12-11 (interview of 2026-12-11)
- **Related ADRs:** builds on ADR-0010 (dependencies), ADR-0004 (backend Qt modules), ADR-0087 / ADR-0127 (`IBleApi`
  seam and test overrides), ADR-0102 (MCP HTTP binds 127.0.0.1 only), ADR-0321 (own Socket.IO client), ADR-0329
  (TLS to the relay, no end-to-end encryption), ADR-0334 (unchanged relay, 6-digit code), ADR-0335 (host approves
  every join), ADR-0336 (operations tunnelled in `at` / `write`), ADR-0342 (AES through runtime-loaded OpenSSL),
  ADR-0420 (STICKER over NFC not remote; the key never leaves the host), ADR-0431 (Manager app is already a host;
  one BLE notification per piece), ADR-0432 (secrets both directions), ADR-0436 (support's permission for AI
  clients), ADR-0414 (capabilities in the hello). New ADRs at approval.
- **Depends on:** plan 0044 (remote session, `libs/remote`, on this branch); plans 0059 / 0061 / 0062 (remote
  capabilities, stream mode, MCP on a remote tab); plans 0041–0043 and 0068 for NFC (branch
  `strnad/impl-0068-stickerdb`, not on this branch); plan 0079 (NFC reader capability check, Draft, written in
  parallel). The HARDWARIO Manager app (`~/src/manager`, Flutter, separate repository) — read only here.

## Context

The user, 2026-12-11: *"support mobile for NFC and bluetooth, as extended "hand" of Monitor"*.

Interview answers (2026-12-11), recorded as decisions U1–U3 below:

- **Which app:** extend the existing HARDWARIO Manager mobile app with a **"Connect to Monitor"** mode that relays the
  phone's Bluetooth and NFC to Monitor on the PC. No new mobile app, and not Monitor on a phone.
- **Link:** both — **direct on the local network** (same Wi-Fi, paired with a QR code) when available, **the existing
  remote relay** otherwise.
- **Scope of this plan:** exploratory first. This plan gives findings, options, a recommendation and the list of
  decisions, and proposes the follow-up plans (Monitor side here; the Manager side as a plan in the Manager
  repository). No implementation beyond research and spike tasks.

Why it helps: a PC often has no usable Bluetooth (desktops, VMs, Windows pairing trouble) and no NFC reader at all,
but the user has a phone that has both. STICKER is configured over NFC only (release firmware has no shell); a PC/SC
reader (ACR1552, plan 0041) is a purchase many users will not make.

### What exists today — verified facts

Monitor code: this branch unless a branch is named. Manager code: `~/src/manager` at `13950d4f`.

| # | Fact | Where |
|---|---|---|
| F1 | **A phone-hosted console already reaches Monitor.** Manager's Terminal has "Share this session": it hosts the CHESTER BLE console on the HARDWARIO Terminal relay (Socket.IO, namespace `/<id>`, `at` / `sync` / `write` / `newClient`), and Monitor joins it as a remote tab; ADR-0431 made Monitor read Manager's stream pieces | `lib/features/chester/data/session/chester_session_relay_socketio.dart:1-93`; `docs/app-features-en.md:301-305`; ADR-0431 |
| F2 | Manager as a host **runs every `write` without asking** and sends a `sync` snapshot on **every** `newClient`; there is no join approval as Monitor's ADR-0335 has | `lib/features/chester/application/session/chester_session_controller.dart:120-133, 141-163` |
| F3 | Manager's session id is `Random.secure().nextInt(1000000)`; its own comment says a guessed id still gives shell access and that the fix belongs to the relay | `lib/features/chester/domain/session/chester_session_config.dart:24-41` |
| F4 | The relay forwards only `at`, `sync`, `write`, broadcasts to every other socket of the namespace, cannot authenticate a sender and cannot remove one participant | plan 0044 §"The existing relay"; ADR-0334, ADR-0335 |
| F5 | Monitor tunnels its own messages inside the relay events: host → others as `at` `{event: "hwio", data: {v: 1, type, …}}`, joiner → others as `write` `{hwio: {v: 1, type, …}}` | plan 0044 §Wire protocol (lines 186-200); ADR-0336 |
| F6 | Monitor's BLE stack talks to hardware only through `IBleApi` (scan, connect, write chunk, data, pairing, passkey); `BleHost` takes an `ApiFactory`, default `createBleApi`. The GUI has **one** `BleHost` in `BleService`; `BleSession::open` takes a `BleHost&` | `libs/hw/ble/include/hwio/hw/ble/ble_api.h:63-91`; `ble_host.h:175, 182`; `app/gui/src/workers/ble_service.cpp:53`; `libs/device/src/ble_session.cpp:490` |
| F7 | `BleDeviceId` is a string. iOS hides the peripheral MAC from apps, so a phone on iOS sees an OS-given id, not the id the PC sees (macOS behaviour of the PC side: to verify in S3) | `libs/hw/ble/include/hwio/hw/ble/types.h:20`; Manager `docs/ble-connectivity.md:278` |
| F8 | Monitor's NFC stack: `ITagLink::transceive()` is **one raw ISO 15693 frame** per call; `ITagLinkProvider::acquire()` gives a link | `strnad/impl-0068-stickerdb:libs/hw/pcsc/include/hwio/hw/pcsc/tag_link.h:30, 56` |
| F9 | `St25dvMailbox` (concrete class, not an interface) does one exchange as many frames: enable, write message, then **polls HOST_PUT every 10 ms** until the reply; `MailboxSession` takes an `ITagLinkProvider` and calls `waitPower`, `enable`, `disable`, `readDyn`, `readStatic`, `readCtrl`, `exchange` (with an `onSent` callback) and `stats` on the mailbox | `strnad/impl-0068-stickerdb:libs/sticker/include/hwio/sticker/st25dv_mailbox.h:69, 76, 110-115`; `mailbox_session.h:92`; `src/mailbox_session.cpp:126, 185, 209-219, 265-266, 288` |
| F10 | The STICKER firmware ends its mailbox session after **3 s without a request** (next exchange re-enables MB_EN), releases the tag after 120 s without a served reply; one exchange takes ~0.2–0.4 s | plan 0059 F39; plan 0041 line 314; Manager `docs/mailbox.md:449-458` |
| F11 | Encrypted frames are AES-128-CCM with nonce `serial ‖ counter ‖ dir`; Monitor resyncs counters from `basic_info` each session (forward only), so no persistent counter has to be shared between hosts | Manager `docs/mailbox.md:183-192`; `strnad/impl-0068-stickerdb:libs/sticker/include/hwio/sticker/mailbox_session.h:13-15` |
| F12 | Manager has its own complete mailbox driver and session (same protocol, golden vectors shared with Monitor): `St25dvMailbox.exchange()` on Android `NfcV.transceive` and iOS `customCommand` | `lib/core/nfc/st25dv_mailbox.dart:178, 327`; `docs/mailbox-app-status.md` §1 |
| F13 | **iOS NFC:** an `NFCTagReaderSession` is started by the app in the foreground with the system sheet; one tag connection ~20 s hard limit, the session ~60 s; "budget ~40 exchanges per iOS tap" | Manager `docs/mailbox.md:42, 457, 590-596`; `lib/core/nfc/nfc_session.dart:18` |
| F14 | **Android NFC:** reader mode (foreground activity only); presence checks 130–250 ms; a held `Tag` can go stale | Manager `docs/mailbox.md:453-458, 584-588`; `lib/core/nfc/nfc_popup_suppressor.dart` |
| F15 | Manager declares no `UIBackgroundModes`, no `NSLocalNetworkUsageDescription`, no `NSBonjourServices` (iOS) and no foreground service / multicast permission (Android); no mDNS package in `pubspec.yaml` | `grep` of `ios/`, `android/`, `pubspec.yaml`: not found |
| F16 | Manager already has `mobile_scanner` (QR scan), `qr_flutter`, `pointycastle`, `socket_io_client`, `flutter_blue_plus`, `nfc_manager`, `network_info_plus` | `pubspec.yaml:55-90` |
| F17 | Manager has CHESTER firmware update over Bluetooth (`chester_dfu.dart`). **Monitor has no BLE firmware update** (no mcumgr / SMP / DFU code in `libs` or `app`) | Manager `lib/features/chester/data/chester_dfu.dart`; Monitor `grep` (only nRF Util modem DFU strings) |
| F18 | Monitor has no LAN listener: the only `QTcpServer` is MCP's, bound to 127.0.0.1 (ADR-0102). Monitor has no QR encoder and no mDNS | `libs/mcp/src/http_server.cpp:32`; ADR-0102; `grep` not found |
| F19 | `libs/crypto` on the 0068 branch has AES-CCM and AES-256-GCM (at-rest encryption of keys, plan 0068 D21) through runtime-loaded OpenSSL; no key agreement (X25519 / ECDH) and no handshake | `strnad/impl-0068-stickerdb:libs/crypto/include/hwio/crypto/aes_gcm.h:27-38`; ADR-0342 |
| F20 | Manager has a debug-only loopback HTTP control server with `/mailbox` and `/command` endpoints (a precedent for driving NFC from outside the app, not a product feature) | `lib/debug/control_server.dart:1-3` |

So the **console-over-relay** half of the idea exists already (F1), with a security gap on the Manager side (F2,
F3). What is new: a direct LAN link, anything beyond the console, and NFC.

## Goals / Non-goals

Goals of this plan (research only):

- Answer the questions: console relay vs. full transport; where the seam in Monitor is; where the STICKER key lives;
  LAN discovery, pairing and security; what may travel over the relay; latency against the mailbox timeouts;
  iOS / Android limits; consent.
- Measure what can be measured (spikes S1–S5), so the follow-up plans rest on numbers, not guesses.
- Propose the follow-up plans: **Monitor side** (a numbered plan in this repository) and **Manager side** (a plan in
  the Manager repository, written there with its owners).

Non-goals:

- Any production code in Monitor or Manager. Spike code lives on throw-away branches and is not merged.
- Monitor running on a phone (U1). A new mobile app (U1).
- Changes to the relay server (ADR-0334 stays; the relay is shared with the web Terminal).
- Production-line work (set aside by the user, 2026-12-11).

## User experience (sketch of the recommended direction, for discussion only)

1. Monitor: **Connect → Use a phone** shows a QR code and the text *"Open HARDWARIO Manager on your phone, choose
   Connect to Monitor and scan this code."* The QR holds the pairing data (D5).
2. Manager: **Connect to Monitor** → scan → the phone shows *"Connected to Monitor on <PC name>. Keep this app open."*
   and a **Stop** button. Over the LAN when it reaches the PC, else over the relay (U2, D4).
3. Monitor: the phone appears as a source of devices. Bluetooth: its scan list appears in the normal Bluetooth device
   list, marked "through phone <name>". NFC: it appears like a reader in the STICKER page ("Phone <name>").
4. NFC use: Monitor says *"Hold the phone on the STICKER"*; the phone shows its system NFC sheet (iOS) or a full-screen
   hint (Android); the user taps, Monitor runs the read or write, the phone shows the result.
5. Phone goes to background, screen off, or link lost → Monitor's tab shows *"The phone link was lost. Open Manager
   on the phone and keep it in front."* with **Reconnect**.

Error texts get `hwio::Error` codes in the follow-up plan (e.g. `phone.unreachable`, `phone.link_lost`,
`phone.app_too_old`, `phone.nfc_unavailable`), each with what / why / what to do, in en / cs / de / pl / sk.

## CLI

None in this plan. The Monitor-side follow-up plan must add CLI commands (every backend feature gets one), for
example `hwio phone pair` (prints the QR as text or a link) and `--phone` as a transport for `ble` and `sticker`
commands; names are decided there.

## Design — findings and options

### Q1. Console relay or full transport?

| Option | What travels | Monitor features through the phone | Work |
|---|---|---|---|
| R. Console relay | shell lines (today's relay protocol) | CHESTER console and commands only (exists, F1) | Manager: join approval, hello; Monitor: nothing new |
| T-BLE. BLE transport | NUS bytes / link events | everything Monitor does over Bluetooth: console, commands, autocomplete, 0076 batch config, 0077 same command on many | new seam in Monitor (Q2), new Manager mode |
| T-NFC. NFC transport | mailbox exchanges (Q3) | STICKER pages, 0068 batch change, device database | new seam, new Manager mode |
| Flashing | — | Monitor flashes over J-Link only; it has no BLE DFU (F17). Manager can do BLE DFU itself | out of scope here; own plan if wanted |

Recommendation (D1): **T-BLE and T-NFC as a transport**, keep R as it is. A console-only relay gives nothing that F1
does not already give.

### Q2. The Bluetooth seam in Monitor

- **B1 `IBleApi` level (recommended):** a `PhoneBleApi` implements `IBleApi` and is injected through
  `BleHost(ApiFactory)` (F6). Everything above (`NusLink`, `BleSession`, scanner, the GUI list) is unchanged, like the
  fake backend of ADR-0087. Pairing and passkey are done by the phone's OS (the passkey prompt shows on the phone);
  `requestPairing` / `providePasskey` map to "pair on the phone". Device ids are the phone's ids (F7): on iOS a UUID,
  so a CHESTER seen by the phone may not have the id the PC sees; how saved CHESTERs (plan 0075) match a device
  seen through a phone is open (D13).
- Not quite "everything above unchanged": the GUI has one `BleHost` with one `IBleApi` (F6). PC and phone devices in
  one list need either a second `BleHost` for the phone (the `BleHost&` parameter of `BleSession::open` allows it) or
  a composite `IBleApi` that merges both — open (D12).
- **B2 NUS stream level:** the phone owns the GATT link and sends only the NUS byte stream and link state. Fewer
  messages, but a second code path in Monitor next to `NusLink` (duplicated reconnection, MTU and write-flow logic).
- Threading: `PhoneBleApi` runs on the BLE thread like `QtBleApi`; its network link has its own owned worker (as
  `libs/remote` does, ADR-0357) and talks to the BLE thread only through bounded queues. Write tokens
  (`onWriteDone`) give flow control end to end.

### Q3. The NFC seam and where the STICKER key lives

| Option | Network round trips per exchange | Key and counter | Reuse | Fit |
|---|---|---|---|---|
| N-F. `ITagLink` frame pipe (phone does one ISO 15693 frame) | dozens (MB_CTRL polled every 10 ms, F9) | PC | all Monitor code | **fails** over the relay and likely over Wi-Fi: 3 s firmware idle (F10) and the iOS ~20 s tap (F13) |
| N-E. Exchange level (recommended): phone runs its own mailbox driver (F12) and executes `exchange(frame, timeout)`; the PC builds and seals every frame | 1 | **PC** (frames arrive sealed; the phone never sees the key or plaintext) | Monitor's codec, `MailboxSession` logic, key store, 0068 database | good; needs a new interface in Monitor because `St25dvMailbox` is concrete (F9) |
| N-I. Intent level: PC sends "read config", phone holds the key and does everything | 1 per operation | **phone** | Manager's code; Monitor's STICKER logic bypassed | two implementations of every STICKER feature; keys must be copied to the phone |

N-E keeps the spirit of ADR-0420 — the key never leaves the PC — but not its letter: ADR-0420 says the relay carries
only decoded values and that requests are JSON intents, while N-E sends sealed CCM frames over the network (inside
the end-to-end envelope of Q4). The phone is a reader attached over the network, not a remote participant, so a new
ADR at approval **scopes ADR-0420 to remote support sessions** and states the phone rule. The counter is chosen by
the PC per session and resynced from `basic_info` (F11), so a phone that also talks to the same STICKER through
Manager's own pages does not break it.

Shape of the seam (incomplete sketch for the follow-up plan, not decided here): an `IMailboxPort` in `libs/sticker`
that covers **every** call `MailboxSession` makes on `St25dvMailbox` (F9): `acquire` / `release` (tag present, UID),
`waitPower`, `enable`, `disable` (bootstrap tells `sticker.no_power` from `sticker.legacy_firmware` with them),
`exchange(frame, timeout, onSent)`, `cycleField`, the register reads used for diagnosis, and `stats`. The PC/SC
implementation wraps today's `St25dvMailbox` + `ITagLinkProvider`; the phone implementation sends one message per
call. Whether bootstrap steps are batched into one phone message (fewer round trips) is open for the follow-up.

A reply lost on the network leg after the tag answered is the same as a lost RF reply: the verdict is **unknown**
and is settled by the existing `basic_info` nonce check; the owner channel resends, the vendor channel has no resend
cache (Manager `docs/mailbox.md:271`), so a lost vendor reply must not be retried blindly (Risks).

iOS limits shape the UX: ~40 exchanges per tap is the local figure (F13); network round trips reduce it (S2
measures). A 0068 batch row (read, diff, write) must fit one tap or continue in the next; `cycleField` on a phone is
always "lift and tap again" (`FieldRecovery::AskUser`).

### Q4. The link: LAN and relay (U2)

**LAN.** Monitor needs a listener on a non-loopback interface, which it does not have (F18); ADR-0102 keeps MCP on
127.0.0.1 and is not touched. Options:

- L1 (recommended): Monitor listens on an ephemeral port on its LAN addresses **only while a pairing QR is shown or a
  phone is paired**; the QR carries the addresses, port and pairing secret (D5), so **no mDNS** is needed and no new
  dependency for discovery (Qt has no mDNS; F15 shows Manager has none either). Windows Firewall asks once on first
  listen; the error path explains it. **But Monitor has no QR encoder (F18)**: showing a QR needs a pinned CPM
  library (ADR-0010, licence review) or an own encoder; either way the matrix is built in the backend without QtGui
  and drawn by QML (D14). A short text code typed on the phone is a fallback for cameras that fail.
- L2: mDNS/DNS-SD discovery (new dependency on PC and phone; iOS needs `NSBonjourServices`).
- L3: the phone listens and Monitor connects (mobile OSes make inbound listening fragile).

LAN carrier (D15): WebSocket (QtWebSockets is already used by `libs/remote`, ADR-0321; Manager would need a
WebSocket client, Dart's `dart:io` has one) or plain TCP with length-prefixed frames. Over the relay, binary payloads
(BLE bytes, mailbox frames, ciphertext) are base64 in the JSON tunnel. Where the code lives (D16): a new backend
module, e.g. `libs/hw/phone` (the transport adapters `PhoneBleApi` and the phone `IMailboxPort`, next to the other
`libs/hw/*` transports of `plan/0001-architecture.md`), using `libs/remote` for the relay carrier.

iOS 14+ asks the "Local Network" permission on the first LAN connection; Manager must add
`NSLocalNetworkUsageDescription` (F15). Guest / corporate Wi-Fi often isolates clients — then the relay is used.

**Relay.** The relay forwards only `at` / `sync` / `write` and cannot authenticate (F4). The phone link can be
tunnelled inside them as `hwio` objects with new types such as `phone-…` (the F5 pattern, both directions) in a fresh numeric namespace. The
6-digit id is guessable (F3) and the relay broadcasts to everyone in the namespace, so over the relay **every message
must be end-to-end encrypted and authenticated** with the key from the QR; this is new compared with ADR-0329 (which
allowed TLS-to-relay only) and needs its own ADR. Over the LAN the same envelope is used, so there is one code path.

**Security of the channel** (D6). Options:

- S-A (recommended for evaluation): one end-to-end envelope on both carriers: a 256-bit key and a pairing id in the
  QR (shown on the PC's screen, scanned by the phone: the out-of-band channel), AES-256-GCM per message with a
  direction byte and a strictly increasing counter (reuses `libs/crypto`, F19, and `pointycastle` on the phone,
  F16). No new dependency; the risk is a home-grown protocol — the follow-up needs an external-style review and test
  vectors shared by both apps. Forward secrecy is lost if the QR leaks.
- S-B: TLS over the LAN with a self-signed PC certificate whose fingerprint is in the QR (QtNetwork `QSslServer`; the
  TLS backend differs per OS), plus S-A over the relay — two code paths.
- S-C: a Noise protocol library (e.g. Noise_XXpsk3) on both sides — a new dependency in C++ and Dart (ADR-0010:
  pinned CPM, licence review) but a reviewed protocol with forward secrecy.

### Q5. Latency against the timeouts (to be measured, spikes S2, S3)

Expected, to be verified: LAN round trip 5–50 ms (Wi-Fi power save on phones can add 100+ ms); relay round trip
100–400 ms (TLS to terminal.hardwario.com both ways). With N-E one exchange costs one round trip plus 0.2–0.4 s on the
tag (F10), so even over the relay a request stays far inside 3 s; the firmware idle ends the session when Monitor
waits for the user (e.g. reviewing a diff), which Monitor already handles by re-enabling MB_EN. N-F needs tens of
round trips per exchange and is not viable on the relay. BLE console: one round trip per write chunk confirmation.
Size: the relay itself is not changed; Monitor's own joiner limit is ADR-0365's 512 KiB per event, so tunnelled
messages stay far below it.

### Q6. Phone OS limits (summary; NFC rows from Manager's docs, BLE and LAN rows platform knowledge to verify in S3 / S5)

| | iOS | Android |
|---|---|---|
| NFC | foreground, app starts a session, system sheet, ~20 s per tag connection, 60 s session (F13); cannot be started by Monitor without the user's tap | reader mode in foreground only (F14); no raw ISO 15693 in background |
| BLE | without `bluetooth-central` background mode (not declared, F15) the link stops when the app is backgrounded; with it, iOS still throttles scanning in background | foreground is reliable; background needs a foreground service (not declared, F15) |
| LAN | Local Network permission prompt; Wi-Fi may sleep with the screen | fine; Doze can cut the socket with the screen off |

Consequence (D8): the follow-up assumes **Manager stays in the foreground with the screen on** (keep-awake while
connected). Background operation would mean new background modes and App Store review justification.

### Q7. Consent and security

- **Who approves the phone** (D17): recommended — scanning the QR is the approval (the user stands at both devices),
  with no extra confirm on the PC and no per-operation prompt on the phone; the phone shows a permanent "Connected to
  Monitor" bar with **Stop**. Alternatives: a confirm on the PC after the scan; a prompt on the phone before every
  write (STICKER write, BLE command). A phone is never accepted without the QR secret; a reconnect after link loss
  re-uses the pairing for its lifetime (D7).
- **Manager's existing host gap (F2, F3)** is out of this plan's scope, but the Manager-side plan should add join
  approval like ADR-0335 to "Share this session" while it touches the same code; recorded as a recommendation to the
  Manager team (D10).
- **AI clients (MCP):** a device reached through the user's own phone is the user's device, not a customer's, so
  ADR-0436's RemoteDevice category does not fit. Options in D9.
- **Secrets:** the phone sees console text (it is the BLE endpoint) but never STICKER keys (N-E). Monitor applies
  its usual console-file redaction (ADR-0186) to a phone-reached console as to a local one; the relay sees only
  ciphertext (D4), so ADR-0432's relay-side hiding is not needed for this link. Logs on the phone must not keep
  relayed console text (Manager-side plan).

## Decisions requiring user confirmation

| # | Question | Options | Recommendation | Decision (by user) | ADR |
|---|---|---|---|---|---|
| U1 | Which app is the phone side | new app / Monitor on mobile / extend Manager | — | **Extend Manager with "Connect to Monitor"; no new app, not Monitor on mobile** (user, 2026-12-11) | at approval |
| U2 | Link between phone and PC | LAN / relay / both | — | **Both: direct LAN (same Wi-Fi, QR pairing) when available, the existing relay otherwise** (user, 2026-12-11) | at approval |
| U3 | Scope of this plan | exploratory / full design | — | **Exploratory first: findings, options, decisions, follow-up plans** (user, 2026-12-11) | at approval |
| D1 | Console relay or full transport | R only / T-BLE / T-NFC / both / + flashing | T-BLE and T-NFC; R stays as is; no flashing through the phone | open, at approval | at approval |
| D2 | Bluetooth seam | B1 `IBleApi` / B2 NUS stream | B1 | open, at approval | at approval |
| D3 | NFC seam and key location | N-F frames / N-E exchanges, key on PC / N-I intents, key on phone | N-E; a new ADR scopes ADR-0420 to remote support sessions | open, at approval (S2 confirms) | at approval |
| D4 | What may travel over the relay | console only / everything in an E2E envelope tunnelled in `at`/`write` / nothing beyond today | everything, E2E-encrypted, same envelope as LAN | open, after spikes S1–S2 | at approval |
| D5 | LAN discovery and pairing | L1 QR with addresses + secret / L2 mDNS / L3 phone listens | L1 (no discovery dependency; QR encoder see D14) | open, at approval | at approval |
| D6 | Channel security | S-A own AES-GCM envelope / S-B TLS + S-A / S-C Noise library | lean S-A with review, S-C if the review finds gaps | open, after spike S4 | at approval |
| D7 | Pairing lifetime | one session / until Monitor quits / remembered across restarts | until Monitor quits or "Forget phone" | open, at approval | at approval |
| D8 | Background operation on the phone | foreground only / background BLE / background both | foreground only, keep-awake while connected | open, after spike S3 | at approval |
| D9 | MCP on phone-reached devices | as local devices (normal categories) / a new "through phone" category / not exposed | as local devices, plus a one-time notice when the phone connects | open, at approval | at approval |
| D10 | Manager's "Share this session" without join approval (F2) | recommend to Manager team / ignore | recommend join approval in the Manager-side plan | open, at approval | — (Manager repository) |
| D11 | Which follow-up plans | Monitor plan (BLE + NFC) + Manager plan / BLE first, NFC later / NFC first | NFC first (biggest gain: no PC/SC reader needed), BLE second | open, after spikes | — |
| D12 | PC and phone Bluetooth devices together | a second `BleHost` for the phone / a composite `IBleApi` | a second `BleHost` (no change to the local path) | open, at approval | at approval |
| D13 | Matching saved CHESTERs (plan 0075) seen through a phone | by BLE id / by serial or name read on connect / phone devices not saved | by serial read on connect; to be aligned with plan 0075 | open, at approval | at approval |
| D14 | QR code in Monitor | pinned CPM QR library (ADR-0010) / own encoder; matrix built in the backend, drawn by QML | pinned library after licence review | open, at approval | at approval |
| D15 | LAN carrier and encoding | WebSocket (QtWebSockets) / plain TCP frames; base64 in JSON over the relay | WebSocket with binary frames on the LAN; base64 in the JSON tunnel over the relay | open, at approval | at approval |
| D16 | Where the Monitor code lives | new `libs/hw/phone` / inside `libs/remote` / inside `libs/hw/ble` + `libs/sticker` | new `libs/hw/phone`, using `libs/remote` for the relay | open, at approval | at approval |
| D17 | Approval of the phone | QR scan only / plus confirm on the PC / plus prompt on the phone per write | QR scan only, permanent "Connected" bar with Stop on the phone | open, at approval | at approval |

## Implementation steps (research and spikes only)

- [ ] R1 Review this plan's findings with the user; answer the "at approval" decisions (D1, D2, D5, D7, D9, D10,
      D12–D17). The others (D3 confirmation, D4, D6, D8, D11) are answered after the spikes.
- [ ] S1 Spike (Manager, throw-away branch, not in this repository): measure Wi-Fi round trip phone → PC and phone →
      relay → PC on one Android and one iPhone, screen on, 1000 pings; record median / p99.
- [ ] S2 Spike: N-E exchange over the LAN and over the relay against a STICKER with firmware 2.0.0: time per
      exchange, behaviour across the 3 s firmware idle, number of exchanges per iOS tap; one 0068 batch row
      (read config, diff, write) — does it fit one tap?
- [ ] S3 Spike: B1 BLE console through the phone: throughput of `config show`, write flow with `onWriteDone`, link
      loss when the app goes to background (iOS and Android).
- [ ] S4 Security review of the S-A envelope (threat model: guessed namespace, replay, reordering, leaked QR) and
      comparison with a Noise library (licence, size, CPM pinning per ADR-0010).
- [ ] S5 Check Windows Firewall / macOS firewall prompts for an ephemeral LAN listener; check guest-Wi-Fi isolation
      fallback to the relay.
- [ ] R2 Write the Monitor-side follow-up plan (next free number) with the chosen options, CLI, errors, translations.
- [ ] R3 Hand the Manager-side requirements (mode, protocol, permissions F15, D10) to the Manager repository as a plan
      written there.
- [ ] R4 Record the confirmed decisions as ADRs (numbers at approval).

## Tests and verification

This plan is done when: R1–R4 are ticked; spike results (S1–S5) are recorded in this file under "Findings of the
spikes" with the device models, OS versions and numbers; every open decision has the user's answer. No code is
merged, so no build, sanitizer or clang-tidy run applies. The follow-up plans carry the usual verification (GMock
of `IMailboxPort` and `IBleApi`, a fake phone peer in tests under `HWIO_TEST_OVERRIDES`, CLI end-to-end, HIL).

## Risks and open points

- **Own crypto protocol** (S-A): easy to get subtly wrong; mitigated by S4 or by S-C.
- **iOS NFC session model** may make batch work clumsy (one tap per STICKER, sheet per tap) — S2 decides whether
  NFC batch via iPhone is worth it.
- **App Store / Play review** of a "remote control" mode and of new permissions (Local Network, keep-awake).
- **Two release trains:** Monitor and Manager must agree on a protocol version; the hello carries versions and
  capabilities (ADR-0414 pattern).
- **Relay load and privacy:** BLE byte streams through terminal.hardwario.com increase traffic; with E2E the operator
  sees only ciphertext, which is better than today's console sharing (ADR-0329).
- **Manager ownership:** the Manager team decides its plan; this plan only proposes it.
- **Lost reply on the network leg:** an unknown verdict, settled by `basic_info`; a vendor-channel command must not be
  resent blindly (no resend cache, Manager `docs/mailbox.md:271`). The follow-up plan must test this path.
- **What the follow-up amends** (approved / done plans are frozen; each change is a new ADR at approval): plans
  0041 / 0068 (`MailboxSession` on an `IMailboxPort` instead of `St25dvMailbox` + `ITagLinkProvider`); ADR-0420 (scoped
  to remote support sessions); ADR-0329 (end-to-end encryption for the phone link); ADR-0336 / plan 0044 (new tunnel
  message types); ADR-0087 / ADR-0127 (a third `IBleApi` backend); ADR-0102 is not touched (MCP stays on loopback;
  the phone listener is separate).
