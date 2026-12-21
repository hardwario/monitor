// Locale-independent number parsing for cgltf (plan 0074 S2), part of the hwio_cgltf library
// (cmake/HWioDeps.cmake). cgltf parses JSON numbers with atof() by default, which follows the C
// locale of the process: after QGuiApplication calls setlocale(LC_ALL, "") a Czech, German, Polish
// or Slovak system reads "0.5" as 0 (decimal comma). QByteArrayView::toDouble() always uses '.'.

#include <QByteArrayView>

extern "C" double hwio_cgltf_atof(const char* text); // NOLINT(readability-identifier-naming)

extern "C" double hwio_cgltf_atof(const char* text) {
    bool ok = false;
    const double value = QByteArrayView(text).trimmed().toDouble(&ok);
    return ok ? value : 0.0;
}
