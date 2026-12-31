// Build tool: writes the seed corpus of gltf_model_fuzz (plan 0074, tests/model3d/glb_seeds.h) into
// the directory given as the only argument. Fails, and with it the build, when the loader rejects a
// seed: an invalid seed would fuzz little more than the header checks.

#include "hwio/core/error.h"
#include "model3d/glb_seeds.h"
#include "model3d/gltf_model.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QIODevice>
#include <QString>
#include <QStringLiteral>

#include <cstddef>
#include <cstdlib>
#include <iostream>

int main(int argc, char* argv[]) {
    const QCoreApplication app(argc, argv);
    const auto arguments = QCoreApplication::arguments();
    if (arguments.size() != 2 || !QDir().mkpath(arguments.at(1))) {
        std::cerr << "usage: gltf_model_seeds <output directory>\n";
        return EXIT_FAILURE;
    }
    const QDir directory(arguments.at(1));
    for (const hwio::gui::model3d::test::GlbSeed& seed : hwio::gui::model3d::test::glbSeeds()) {
        const auto model = hwio::gui::model3d::loadGltfModel(seed.glb);
        if (!model || seed.glb.size() > hwio::gui::model3d::test::fuzzMaxLen) {
            std::cerr << "seed " << seed.name
                      << " rejected: " << (model ? "over -max_len" : model.error().detail) << '\n';
            return EXIT_FAILURE;
        }
        QFile file(directory.filePath(QString::fromStdString(seed.name) + QStringLiteral(".glb")));
        QByteArray bytes;
        for (const std::byte byte : seed.glb) {
            bytes.append(static_cast<char>(byte));
        }
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size()) {
            std::cerr << "cannot write " << file.fileName().toStdString() << '\n';
            return EXIT_FAILURE;
        }
        std::cout << seed.name << ": " << seed.glb.size() << " bytes, " << model->vertices.size()
                  << " vertices, " << model->parts.size() << " parts, " << model->materials.size()
                  << " materials, " << model->textures.size() << " textures\n";
    }
    return EXIT_SUCCESS;
}
