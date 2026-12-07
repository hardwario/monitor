#pragma once

// IResultSound - the batch result sound (plan 0068 D4, ADR-0469): two short sounds, one for a
// STICKER that was changed or already had the settings, one for a STICKER that failed (or whose
// write was not confirmed), so the user need not look at the screen. StickerBatchViewModel asks
// for one (soundRequested) only while the setting sticker/batchSound is on.
//
// The player is Qt Multimedia's QSoundEffect (result_sound_qt.cpp, app/gui only - the backend
// never links Qt Multimedia, ADR-0004), compiled when CMake finds Qt6::Multimedia (required with
// HWIO_REQUIRE_SOUND=ON); without it createResultSound() gives a player that plays nothing. A
// machine without an audio device gets no sound and no error. Tests use a fake player.
//
// Ownership: AppViewModel owns the player (AppViewModel::setResultSound). GUI thread only.

#include <QString>

#include <cstdint>
#include <memory>

namespace hwio::gui {

enum class ResultSoundKind : std::uint8_t {
    Done,   // written or already set
    Failed, // failed or not confirmed
};

class IResultSound {
public:
    virtual ~IResultSound() = default;
    virtual void play(ResultSoundKind kind) = 0;

protected:
    IResultSound() = default;
    IResultSound(const IResultSound&) = default;
    IResultSound& operator=(const IResultSound&) = default;
    IResultSound(IResultSound&&) = default;
    IResultSound& operator=(IResultSound&&) = default;
};

// Plays nothing (no Qt Multimedia, tests of other parts, the self-test).
class SilentResultSound final : public IResultSound {
public:
    void play(ResultSoundKind /*kind*/) override {}
};

// The kind of a batch row state ("written", "unchanged" → Done; anything else → Failed).
[[nodiscard]] ResultSoundKind resultSoundKindOf(const QString& state);

// The Qt Multimedia player when this build has it, else a SilentResultSound.
[[nodiscard]] std::unique_ptr<IResultSound> createResultSound();

// True when this build plays sounds (Qt Multimedia found at configure time).
[[nodiscard]] bool resultSoundAvailable() noexcept;

} // namespace hwio::gui
