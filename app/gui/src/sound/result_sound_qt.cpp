// The batch result sound through Qt Multimedia (ADR-0469). Compiled only when CMake found
// Qt6::Multimedia (HWIO_HAVE_QT_MULTIMEDIA); the two WAV files (Git LFS) are in the resources
// under :/sounds.

#include "sound/result_sound.h"

#include <QSoundEffect>
#include <QString>
#include <QStringLiteral>
#include <QUrl>

#include <memory>

namespace hwio::gui {

namespace {

constexpr float volume = 0.6F;

class QtResultSound final : public IResultSound {
public:
    QtResultSound() {
        m_done.setSource(QUrl(QStringLiteral("qrc:/sounds/batch-done.wav")));
        m_failed.setSource(QUrl(QStringLiteral("qrc:/sounds/batch-failed.wav")));
        m_done.setVolume(volume);
        m_failed.setVolume(volume);
    }

    void play(ResultSoundKind kind) override {
        QSoundEffect& effect = kind == ResultSoundKind::Done ? m_done : m_failed;
        effect.stop();
        effect.play(); // no audio device: nothing happens, no error
    }

private:
    QSoundEffect m_done;
    QSoundEffect m_failed;
};

} // namespace

std::unique_ptr<IResultSound> createResultSound() { return std::make_unique<QtResultSound>(); }

bool resultSoundAvailable() noexcept { return true; }

} // namespace hwio::gui
