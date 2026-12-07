# ADR-0469 — STICKER batch: per-device LoRaWAN fields and keys are out; LoRaWAN keys only from a file; result sound through Qt Multimedia

- **Status:** Accepted
- **Date:** 2026-12-07
- **Decided by:** Matej Strnad (2026-12-07, three answers during the implementation of plan
  [0068](../features/0068-sticker-batch-changes-and-device-database.md): "No, leave it out", "Refuse in batch, file
  only", "Add Qt Multimedia"). Amends ADR-0465 (batch change), ADR-0346 (CLI `hwio sticker`) and ADR-0002 / ADR-0003
  (Qt modules of the GUI).

## Context

Phase A of plan 0068 built the batch change with every writable setting selectable. Three points were left open:
a batch writes the *same* values to every STICKER, but DevEUI, JoinEUI and DevAddr identify one device; the LoRaWAN
keys are secrets, and `KEY=VALUE` arguments land in the shell history; and the batch result sound had a setting and a
hook but Monitor had no sound output.

## Decision

1. **Per-device LoRaWAN identity is not selectable in a batch.** `lorawan.radio_deveui`, `lorawan.lrw_joineui` and
   `lorawan.lrw_devaddr` cannot be part of a batch selection - not in the blank form of the Batch tool, not in
   `hwio sticker batch change`.
2. **LoRaWAN keys are never part of a batch, and never a command-line argument.** The four key settings
   (`lrw_nwkkey`, `radio_appkey`, `lrw_nwkskey`, `lrw_appskey`; `Setting::secret`) cannot be part of a batch selection
   either. `hwio sticker config set` (one STICKER) accepts them only from `--from FILE`; as `KEY=VALUE` it refuses
   them with a usage error that names `--from`.
3. **The batch result sound is played through Qt Multimedia**, in `app/gui` only (the backend stays without it,
   ADR-0004). Two short sounds: changed / already set, and failed. Setting `sticker/batchSound`, default off. The sound
   files are our own, small WAV files committed through Git LFS. Qt Multimedia joins the Qt modules of the CI jobs and
   of the three installers (LGPLv3, dynamic, as the other Qt modules - ADR-0002).

How the rule is applied (implementation reading, to be confirmed by the user with the report):
- The engine (`StickerBatchChange`) refuses a selection that contains one of the seven settings (`invalid_argument`),
  so no caller can get around the form.
- `KEY=VALUE` with one of them in `batch change` is a usage error (exit 2) that says why.
- **Fill from template…**, **Fill from file…**, `--template` and `--from` *leave these settings out* and say so
  ("Not taken over, they belong to one STICKER: DevEUI, AppKey"), because a configuration saved from one STICKER
  normally contains them and refusing the whole file would make templates useless for a batch.

## Consequences

- A fleet that needs one shared key on many STICKERs cannot be set up by a batch; each STICKER gets it on its
  Configuration page, by a template applied to one STICKER, or by `config set --from`.
- `config set lrw_nwkkey=…` that worked in the 2.1 development builds is now refused (never released).
- A new Qt module in every installer (size, updates); a machine without an audio device gets no sound and no error.
- The sound cannot be checked by the automated tests beyond "the player was asked"; a manual check per OS remains.
