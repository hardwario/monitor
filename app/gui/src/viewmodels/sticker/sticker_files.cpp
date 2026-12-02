#include "viewmodels/sticker/sticker_files.h"

#include "hwio/core/error.h"
#include "hwio/core/result.h"

#include <QFileInfo>
#include <QIODevice>
#include <QSaveFile>
#include <QString>
#include <QUrl>
#include <QtTypes>

#include <chrono>
#include <expected>
#include <filesystem>
#include <format>
#include <string>
#include <string_view>

namespace hwio::gui::sticker_files {

QString localPath(const QUrl& url) {
    return url.isLocalFile() ? url.toLocalFile() : url.toString(QUrl::PreferLocalFile);
}

std::filesystem::path fsPath(const QUrl& url) { return {localPath(url).toStdU16String()}; }

Status writeTextFile(const QString& path, std::string_view text) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) ||
        file.write(text.data(), static_cast<qint64>(text.size())) !=
            static_cast<qint64>(text.size()) ||
        !file.commit()) {
        return std::unexpected(
            makeError(ErrorCode::IoWriteFailed,
                      path.toStdString() + ": " + file.errorString().toStdString()));
    }
    return {};
}

std::string isoNow() {
    const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
    return std::format("{:%Y-%m-%dT%H:%M:%SZ}", now);
}

QString fileName(const QString& path) { return QFileInfo(path).fileName(); }

} // namespace hwio::gui::sticker_files
