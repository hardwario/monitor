// libFuzzer target: parseViewSpec() on arbitrary input (plan 0074 S2). The parser must never crash
// and every view it accepts keeps its limits: camera within the orbit camera limits, unit normals,
// bounded label and highlight lists.

#include "model3d/orbit_camera.h"
#include "model3d/view_spec.h"

#include <QLoggingCategory>
#include <QString>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>

namespace {

void check(bool condition) {
    if (!condition) {
        std::abort();
    }
}

} // namespace

// NOLINTNEXTLINE(readability-identifier-naming) - libFuzzer's entry point
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    namespace m3 = hwio::gui::model3d;
    static const bool quiet = [] {
        QLoggingCategory::setFilterRules(QStringLiteral("hwio.*=false"));
        return true;
    }();
    static_cast<void>(quiet);
    const auto spec = m3::parseViewSpec(std::as_bytes(std::span(data, size)));
    if (!spec) {
        return 0;
    }
    check(size <= m3::maxViewFileBytes);
    check(!spec->device.empty() && spec->device.size() <= m3::maxViewIdChars);
    check(spec->camera == m3::clampedPose(spec->camera) || std::abs(spec->camera.yaw) > 180.0F);
    check(spec->camera.pitch >= m3::minPitch && spec->camera.pitch <= m3::maxPitch);
    check(spec->camera.distance >= m3::minDistance && spec->camera.distance <= m3::maxDistance);
    check(spec->camera.fovY >= m3::minFovY && spec->camera.fovY <= m3::maxFovY);
    check(spec->labels.size() <= m3::maxViewLabels);
    check(spec->highlight.size() <= m3::maxViewHighlights);
    for (const m3::LabelAnchor& label : spec->labels) {
        check(!label.id.empty() && label.id.size() <= m3::maxViewIdChars);
        check(std::abs(label.normal.length() - 1.0F) < 1e-3F);
    }
    return 0;
}
