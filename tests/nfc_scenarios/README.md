# Fake NFC scenarios (plan 0041 step 10)

JSON scenarios of the simulated PC/SC service (`hwio::hw::pcsc::FakePcscApi`) with simulated
STICKERs (`hwio::sticker::fake::FakeSt25dv`), loaded by `hwio::device::createPcscApi()` when
`$HWIO_FAKE_NFC_SCENARIO` names a file — in builds with `HWIO_TEST_OVERRIDES` only (ADR-0087,
ADR-0127). `keys.csv` holds the keys of the fake STICKER (serial 2162190413); test builds take it as the key
provider with `$HWIO_STICKER_TEST_KEYS`, and `$HWIO_STICKER_TEST_DB` keeps the database of saved STICKERs in a
temporary folder with the fake keychain (plan 0068, ADR-0468; never the user's database or keychain):

```sh
HWIO_FAKE_NFC_SCENARIO=tests/nfc_scenarios/sticker.json build/linux-debug/app/cli/hwio nfc readers
HWIO_FAKE_NFC_SCENARIO=tests/nfc_scenarios/sticker.json HWIO_STICKER_TEST_DB=$(mktemp -d) \
  HWIO_STICKER_TEST_KEYS=tests/nfc_scenarios/keys.csv build/linux-debug/app/cli/hwio sticker info
```

Top level: `serviceError` (an error id such as `dependency.pcsc_not_found`), `readers` (list).
Reader: `name`, `transparent` (false: the reader refuses the transparent exchange), `inUse`
(another process holds it), `loseTagAfter` + `tagAbsentMs` (the tag leaves the field after that many
transceive APDUs, for that long; 0 = for good), `rfKillsReader` (an RF off/on data object loses the
tag for good, like the ACR1581 of 2026-11-23; the fake prints `fake: RF off/on sent to …` to stderr),
`userReplacesMs` (a simulated user lifts the STICKER whenever the card is released and places it
back after that many ms), `tag`. Tag: `serial`, `nonce`, `configVersion`,
`fwMajor`/`fwMinor`/`fwPatch`, `secretKey`, `vendorKey`, `legacy`, `noPower`, `speaksMailbox`,
`hung` (firmware 2.0 that never reads the request), `gpo` (static GPO; default 0xD8, legacy
0xC8), `ndef` (user memory, hex), `errorEvery`, `claimActive`, `vendorResetAllowed`,
`rebootReads`, `historyRecords`, `configPageFields`, `w1Roms` (hex strings).

Plan 0041 addition 2026-11-24: `acr1581_rf_kills.json` (field recovery by asking the user, never
RF off/on), `firmware_hung.json` (`sticker.firmware_not_answering`).
