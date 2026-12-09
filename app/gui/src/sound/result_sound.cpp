#include "sound/result_sound.h"

#include <QLatin1String>
#include <QString>

#ifndef HWIO_HAVE_QT_MULTIMEDIA
#include <memory> // only the silent createResultSound() below uses it
#endif

namespace hwio::gui {

ResultSoundKind resultSoundKindOf(const QString& state) {
    return state == QLatin1String("written") || state == QLatin1String("unchanged")
               ? ResultSoundKind::Done
               : ResultSoundKind::Failed;
}

#ifndef HWIO_HAVE_QT_MULTIMEDIA
// Without Qt Multimedia (result_sound_qt.cpp is not compiled): nothing is played.
std::unique_ptr<IResultSound> createResultSound() { return std::make_unique<SilentResultSound>(); }

bool resultSoundAvailable() noexcept { return false; }
#endif

} // namespace hwio::gui
