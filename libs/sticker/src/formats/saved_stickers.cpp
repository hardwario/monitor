#include "hwio/sticker/formats/saved_stickers.h"

#include "format_util.h"
#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/sticker/key_provider.h"
#include "hwio/sticker/key_store.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QLatin1String>
#include <QString>
#include <QStringLiteral>
#include <QtTranslation>
#include <QtTypes>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>

namespace hwio::sticker::formats {

namespace {

QJsonValue either(const QJsonObject& o, const char* a, const char* b) {
    const QJsonValue v = o.value(QLatin1String(a));
    return v.isUndefined() || v.isNull() ? o.value(QLatin1String(b)) : v;
}

std::optional<std::uint32_t> serialOf(const QJsonValue& v) {
    if (v.isDouble()) {
        const double d = v.toDouble();
        if (d > 0 && d <= 4294967295.0 && std::floor(d) == d) {
            return static_cast<std::uint32_t>(d);
        }
        return std::nullopt;
    }
    bool ok = false;
    const qulonglong value = v.toString().trimmed().toULongLong(&ok);
    if (!ok || value == 0 || value > 0xFFFFFFFFULL) {
        return std::nullopt;
    }
    return static_cast<std::uint32_t>(value);
}

} // namespace

Result<SavedStickers> parseSavedStickersJson(std::string_view text) {
    QJsonParseError parseError{};
    QByteArray raw(text.data(), static_cast<qsizetype>(text.size()));
    const QJsonDocument document = QJsonDocument::fromJson(raw, &parseError);
    raw.fill('\0');
    if (parseError.error != QJsonParseError::NoError) {
        return std::unexpected(detail::invalidArgument(
            QCoreApplication::translate("hwio::sticker", "The file is not valid JSON.")));
    }
    QJsonArray list;
    if (document.isArray()) {
        list = document.array();
    } else if (document.isObject() &&
               document.object().value(QStringLiteral("stickers")).isArray()) {
        list = document.object().value(QStringLiteral("stickers")).toArray();
    } else {
        return std::unexpected(detail::invalidArgument(QCoreApplication::translate(
            "hwio::sticker", "The file is not a list of saved STICKERs.")));
    }
    if (std::cmp_greater(list.size(), maxSavedStickers)) {
        return std::unexpected(detail::invalidArgument(
            QCoreApplication::translate("hwio::sticker", "The file has more than %1 entries.")
                .arg(maxSavedStickers)));
    }

    SavedStickers out;
    std::set<std::uint32_t> seen;
    const auto warn = [&](std::size_t entry, KeyStoreWarningKind kind, const QString& reason) {
        out.warnings.push_back(
            KeyStoreWarning{.line = entry, .reason = reason.toStdString(), .kind = kind});
    };
    for (qsizetype i = 0; i < list.size(); ++i) {
        const auto entry = static_cast<std::size_t>(i + 1);
        if (!list.at(i).isObject()) {
            continue;
        }
        const QJsonObject o = list.at(i).toObject();
        const auto serial = serialOf(either(o, "serial", "sn"));
        if (!serial) {
            warn(entry, KeyStoreWarningKind::InvalidSerial,
                 QCoreApplication::translate("hwio::sticker",
                                             "The entry has no valid serial; it is skipped."));
            continue;
        }
        if (!seen.insert(*serial).second) {
            warn(entry, KeyStoreWarningKind::DuplicateSerial,
                 QCoreApplication::translate("hwio::sticker",
                                             "Serial %1 is listed again; the entry is skipped.")
                     .arg(*serial));
            continue;
        }
        DeviceKeys keys;
        keys.serial = *serial;
        keys.name = either(o, "name", "n").toString().trimmed().toStdString();
        const auto key = [&](const char* a, const char* b, KeyStoreWarningKind malformed,
                             const char* what) -> std::optional<crypto::SecretKey> {
            std::string hex = either(o, a, b).toString().trimmed().toStdString();
            if (hex.empty()) {
                return std::nullopt;
            }
            auto parsed = crypto::SecretKey::fromHex(hex);
            detail::wipe(hex);
            if (!parsed) {
                warn(entry, malformed,
                     QCoreApplication::translate("hwio::sticker",
                                                 "The %1 of serial %2 is not 32 hexadecimal "
                                                 "digits; it is ignored.")
                         .arg(QCoreApplication::translate("hwio::sticker", what))
                         .arg(*serial));
                return std::nullopt;
            }
            return std::move(*parsed);
        };
        keys.secretKey = key("secret_key", "sk", KeyStoreWarningKind::SecretKeyMalformed,
                             QT_TRANSLATE_NOOP("hwio::sticker", "secret key"));
        if (keys.secretKey && keys.secretKey->isZero()) {
            keys.secretKey.reset();
            warn(entry, KeyStoreWarningKind::SecretKeyAllZero,
                 QCoreApplication::translate(
                     "hwio::sticker",
                     "The secret key of serial %1 is all zeros (not set); it is ignored.")
                     .arg(*serial));
        }
        keys.vendorKey = key("vendor_key", "vk", KeyStoreWarningKind::VendorKeyMalformed,
                             QT_TRANSLATE_NOOP("hwio::sticker", "vendor key"));
        out.stickers.push_back(std::move(keys));
    }
    return out;
}

} // namespace hwio::sticker::formats
