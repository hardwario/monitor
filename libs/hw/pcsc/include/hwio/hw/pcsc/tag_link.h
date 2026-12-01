#pragma once

// ITagLink - what libs/sticker needs from a reader (plan 0041, ADR-0341): raw ISO 15693 frames to
// one tag, a field cycle and the tag's UID. Implemented by Iso15693Link (PC/SC) and by test fakes.
// Not thread-safe: used by the one thread that owns the reader (the ReaderWorker).

#include "hwio/core/result.h"
#include "hwio/hw/pcsc/types.h"

#include <chrono>
#include <cstddef>
#include <span>
#include <vector>

namespace hwio::hw::pcsc {

class ITagLink {
public:
    ITagLink() = default;
    virtual ~ITagLink() = default;
    ITagLink(const ITagLink&) = delete;
    ITagLink& operator=(const ITagLink&) = delete;
    ITagLink(ITagLink&&) = delete;
    ITagLink& operator=(ITagLink&&) = delete;

    // One raw ISO 15693 request frame (flags, command, [mfg code], params; ≤ maxFrameSize B, no
    // CRC) -> the response frame (flags, data; no CRC). A tag that does not answer is an error
    // (nfc.tag_lost when the card is gone, nfc.reader_failed for a missing answer).
    [[nodiscard]] virtual Result<std::vector<std::byte>>
    transceive(std::span<const std::byte> frame, std::chrono::milliseconds timeout) = 0;
    // How cycleField() gives the tag a field edge on this reader (ReaderQuirks, ADR-0412).
    [[nodiscard]] virtual FieldRecovery fieldRecovery() const noexcept = 0;
    // Gives the tag a field edge (ADR-0341, ADR-0412). RfDataObjects: the RF field off for `off`
    // (≈300 ms), then on again. AskUser: releases the card and waits up to `userWait` until the
    // tag was seen gone and is back (the caller has told the user to lift the STICKER and place
    // it back); never switches the field. Errors: nfc.tag_lost (not back in time; the detail says
    // whether the tag was ever lifted), cancelled, those of connecting again.
    [[nodiscard]] virtual Status cycleField(std::chrono::milliseconds off,
                                            std::chrono::milliseconds userWait) = 0;
    [[nodiscard]] virtual Result<TagId> tagId() = 0;
};

// Gives access to the link of one reader and takes it back (the ReaderWorker's session; test
// fakes). acquire() waits up to `wait` for a tag (nfc.no_tag), connects and starts the transparent
// session; the returned link stays valid until release() or the next acquire() after a release.
// Same thread rules as ITagLink.
class ITagLinkProvider {
public:
    ITagLinkProvider() = default;
    virtual ~ITagLinkProvider() = default;
    ITagLinkProvider(const ITagLinkProvider&) = delete;
    ITagLinkProvider& operator=(const ITagLinkProvider&) = delete;
    ITagLinkProvider(ITagLinkProvider&&) = delete;
    ITagLinkProvider& operator=(ITagLinkProvider&&) = delete;

    [[nodiscard]] virtual Result<ITagLink*> acquire(std::chrono::milliseconds wait) = 0;
    virtual void release(Disposition disposition) noexcept = 0;
};

} // namespace hwio::hw::pcsc
