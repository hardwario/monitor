#pragma once

// Small file helpers of the STICKER tools (plan/features/0043-sticker-nfc-gui-tools.md): the
// files the native file dialogs chose (config export / import, templates, batch and history
// exports). GUI thread; the files are small (bounded by their formats: ≤ 2 MiB config files,
// ≤ 64 KiB templates, ≤ 1000 batch devices, ≤ 4000 history records).

#include "hwio/core/result.h"

#include <QString>
#include <QUrl>

#include <filesystem>
#include <string>
#include <string_view>

namespace hwio::gui::sticker_files {

// The local path of a file URL (a plain path is kept).
[[nodiscard]] QString localPath(const QUrl& url);
[[nodiscard]] std::filesystem::path fsPath(const QUrl& url);
// Writes `text` atomically (QSaveFile). Error: io.write_failed.
[[nodiscard]] Status writeTextFile(const QString& path, std::string_view text);
// "2026-12-01T10:00:00Z" (UTC, seconds).
[[nodiscard]] std::string isoNow();
// The file name of a path ("config.json").
[[nodiscard]] QString fileName(const QString& path);

} // namespace hwio::gui::sticker_files
