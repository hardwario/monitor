#pragma once

// Logging category of the wizard 3D models (plan/features/0074 phase 2, ADR-0020): model and view
// file errors are logged here and the wizard step falls back to its picture.

#include <QLoggingCategory>

namespace hwio::gui::model3d {

Q_DECLARE_LOGGING_CATEGORY(lcModel3d) // "hwio.gui.model3d"

} // namespace hwio::gui::model3d
