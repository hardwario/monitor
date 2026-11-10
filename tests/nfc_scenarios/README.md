# Fake NFC scenarios (plan 0041 step 10)

JSON scenarios of the simulated PC/SC service (`hwio::hw::pcsc::FakePcscApi`) with simulated
STICKERs (`hwio::sticker::fake::FakeSt25dv`), loaded by `hwio::device::createPcscApi()` when
`$HWIO_FAKE_NFC_SCENARIO` names a file — in builds with `HWIO_TEST_OVERRIDES` only (ADR-0087,
ADR-0127). `keys.csv` holds the keys of the fake STICKER (serial 2162190413):

```sh
HWIO_FAKE_NFC_SCENARIO=tests/nfc_scenarios/sticker.json build/linux-debug/app/cli/hwio nfc readers
HWIO_FAKE_NFC_SCENARIO=tests/nfc_scenarios/sticker.json build/linux-debug/app/cli/hwio sticker info --keys tests/nfc_scenarios/keys.csv
```

Top level: `serviceError` (an error id such as `dependency.pcsc_not_found`), `readers` (list).
Reader: `name`, `transparent` (false: the reader refuses the transparent exchange), `inUse`
(another process holds it), `loseTagAfter` + `tagAbsentMs` (the tag leaves the field after that many
transceive APDUs, for that long; 0 = for good), `tag`. Tag: `serial`, `nonce`, `configVersion`,
`fwMajor`/`fwMinor`/`fwPatch`, `secretKey`, `vendorKey`, `legacy`, `noPower`, `speaksMailbox`,
`errorEvery`, `claimActive`, `vendorResetAllowed`, `rebootReads`, `historyRecords`,
`configPageFields`, `w1Roms` (hex strings).
