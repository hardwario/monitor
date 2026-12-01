#pragma once

// The STICKER pages of a tab with transport "nfc" (plan/features/0042-sticker-nfc-gui-core.md,
// ADR-0348): Info and Commands (PageDescriptor::transports = {"nfc"}), and the Settings section
// "STICKER" (the key file; amendment 2026-12-01: no "Advanced tools" toggle, ADR-0455). The
// Configuration page and the Tools page follow with step 5 and plan 0043.

namespace hwio::gui {

class AppViewModel;

void registerStickerPages(AppViewModel& app);

} // namespace hwio::gui
