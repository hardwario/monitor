# Vendored STICKER schema (reference text, not compiled)

Source: `hardwario/sticker-firmware` v2.0.0, commit `df27e86876019f77b80ad48946e26c867a8b1559`,
files `app/src/app_config.proto` and `app/src/app_config.yml` (byte-identical copies). The Manager
app's `lib/features/sticker/domain/proto/app_config.proto` is byte-identical to this `.proto`.

- `libs/sticker/src/proto/messages.cpp` is the hand codec (ADR-0343); the unit test
  `schema_check_test.cpp` checks every field number it uses against `app_config.proto`.
- `libs/sticker/src/config_schema.cpp` holds the 75 settings of `app_config.yml`, written once from
  the YAML; `app_config.parameters.json` is the reviewed JSON conversion of its `enums` and
  `parameters` sections, and `config_schema_test.cpp` compares the table with it.

A firmware schema bump (new `config_version`) means: replace both files, regenerate the JSON, update
the codec and the table until the tests pass, and accept the new `config_version` in the STICKER
profile (`sticker.unsupported_config_version` until then).
