// hwio-shaderbake - build-time shader baker of HARDWARIO Monitor (plan/features/0074, ADR-0497).
//
//   hwio-shaderbake <input.vert|input.frag> <output.qsb>
//
// Compiles one Vulkan-style GLSL 440 shader with Qt's LGPL QShaderBaker (Qt Shader Tools,
// <rhi/qshaderbaker.h>, Qt6::ShaderToolsPrivate) into a .qsb file for every backend Qt Quick 6.8
// uses: SPIR-V 1.0 (Vulkan), GLSL 100 es / 120 / 150 (OpenGL ES 2 and OpenGL 2.1 / 3.2 core),
// HLSL 5.0 (Direct3D 11 / 12) and MSL 1.2 (Metal). The GPLv3 `qsb` tool and qt_add_shaders() are
// not used (ADR-0497). The stage comes from the input's extension. The output is written only when
// baking succeeds; errors go to stderr and the exit code is 1.
//
// Runs on the build host only (cmake/HWioShaders.cmake, hwio_bake_shaders()); never shipped.

#include <QByteArray>
#include <QFile>
#include <QIODevice>
#include <QList>
#include <QString>
#include <QStringLiteral>
#include <QtTypes>

#include <cstddef>
#include <iostream>
#include <optional>
#include <rhi/qshader.h>
#include <rhi/qshaderbaker.h>
#include <span>
#include <string_view>

namespace {

constexpr qint64 maxSourceBytes = qint64{256} * 1024; // our shaders are a few KiB

[[nodiscard]] std::optional<QShader::Stage> stageOf(const QString& path) {
    if (path.endsWith(QStringLiteral(".vert"))) {
        return QShader::VertexStage;
    }
    if (path.endsWith(QStringLiteral(".frag"))) {
        return QShader::FragmentStage;
    }
    return std::nullopt;
}

int fail(std::string_view message, const QString& detail = {}) {
    std::cerr << "hwio-shaderbake: " << message;
    if (!detail.isEmpty()) {
        std::cerr << ": " << detail.toStdString();
    }
    std::cerr << '\n';
    return 1;
}

} // namespace

int main(int argc, char** argv) {
    const std::span<char*> args(argv, static_cast<std::size_t>(argc));
    if (args.size() != 3) {
        return fail("usage: hwio-shaderbake <input.vert|input.frag> <output.qsb>");
    }
    const QString inputPath = QString::fromLocal8Bit(args[1]);
    const QString outputPath = QString::fromLocal8Bit(args[2]);

    const std::optional<QShader::Stage> stage = stageOf(inputPath);
    if (!stage) {
        return fail("the input must end in .vert or .frag", inputPath);
    }
    QFile input(inputPath);
    if (!input.open(QIODevice::ReadOnly)) {
        return fail("cannot read", inputPath);
    }
    const QByteArray source = input.read(maxSourceBytes + 1);
    if (source.size() > maxSourceBytes) {
        return fail("the shader source is over 256 KiB", inputPath);
    }

    QShaderBaker baker;
    baker.setSourceString(source, *stage, inputPath);
    baker.setGeneratedShaders({
        {QShader::SpirvShader, QShaderVersion(100)},
        {QShader::GlslShader, QShaderVersion(100, QShaderVersion::GlslEs)},
        {QShader::GlslShader, QShaderVersion(120)},
        {QShader::GlslShader, QShaderVersion(150)},
        {QShader::HlslShader, QShaderVersion(50)},
        {QShader::MslShader, QShaderVersion(12)},
    });
    baker.setGeneratedShaderVariants({QShader::StandardShader});
    const QShader shader = baker.bake();
    if (!shader.isValid()) {
        return fail("baking failed", baker.errorMessage());
    }

    QFile output(outputPath);
    if (!output.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return fail("cannot write", outputPath);
    }
    const QByteArray data = shader.serialized();
    if (output.write(data) != data.size() || !output.flush()) {
        output.close();
        output.remove();
        return fail("cannot write", outputPath);
    }
    return 0;
}
