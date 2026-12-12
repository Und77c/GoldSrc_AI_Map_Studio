#include "apps/desktop/editor_materials.h"
#include "apps/desktop/editor_render.h"
#include "apps/desktop/game_textures.h"
#include "apps/desktop/map_models.h"
#include "apps/desktop/walk_gpu.h"
#include <QCryptographicHash>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QTableWidget>
#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>

namespace gams {
// Explicit opt-in only. Read WADs, never open a map or change the game's files.
TEST(WadPerformance, DISABLED_LocalTextureLibrary) {
    const auto root = qEnvironmentVariable("GAMS_QA_WAD_DIR");
    ASSERT_FALSE(root.isEmpty());
    QDirIterator files(root, {"*.wad"}, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
    QStringList paths;
    while (files.hasNext()) paths.append(files.next());
    paths.sort();
    ASSERT_FALSE(paths.empty());
    GameTextures panel;
    panel.setAttribute(Qt::WA_DontShowOnScreen);
    panel.show();
    QElapsedTimer timer;
    timer.start();
    panel.addFiles(paths);
    std::cout << "files=" << paths.size() << " panel_ms=" << timer.elapsed() << std::endl;
    auto* table = panel.findChild<QTableWidget*>("profileWads");
    ASSERT_TRUE(table);
    int count = 0;
    for (int i = 0; i < table->rowCount(); ++i)
        count += table->item(i, 1)->text().toInt();

    EditorMaterials library;
    timer.restart();
    const auto errors = library.load(paths);
    std::cout << "load_ms=" << timer.elapsed() << " sources=" << library.sourcePaths().size()
              << " rows=" << library.rowCount() << " warnings=" << errors.size() << std::endl;
    for (const auto& error : errors) std::cout << error.toStdString() << '\n';
    ASSERT_EQ(count, library.rowCount());
    ASSERT_GT(count, 0);
    timer.restart();
    for (int i = 0; i < std::min(96, count); ++i)
        ASSERT_FALSE(library.thumbnail(i).isNull());
    std::cout << "thumb_ms=" << timer.elapsed() << std::endl;

    // Bypass the editor's decoded image cap to exercise the renderer under sustained pressure.
    QHash<QString, QImage> textures;
    qsizetype bytes = 0;
    constexpr qsizetype target = 140 * 1024 * 1024;
    for (int i = 0; i < count && bytes < target; ++i) {
        const auto index = library.index(i);
        const auto size = index.data(EditorMaterials::SizeRole).toSize();
        if (size.width() * size.height() < 65536 || !index.data(EditorMaterials::EffectiveRole).toBool()) continue;
        auto image = library.galleryImage(i, size).toImage().convertToFormat(QImage::Format_ARGB32);
        ASSERT_EQ(image.size(), size);
        bytes += image.sizeInBytes();
        textures.insert(QString::number(textures.size()), image);
    }
    std::cout << "textures=" << textures.size() << " bytes=" << bytes << std::endl;
    if (bytes < target) GTEST_SKIP() << "Need 140 MiB of distinct large textures";
    BrushScene scene;
    SceneBrush wall{};
    const int n = int(std::ceil(std::sqrt(double(textures.size()))));
    for (int i = 0; i < textures.size(); ++i) {
        const float d = 200.f / n, y = (i % n) * d - 100, z = (i / n) * d - 100;
        wall.faces.append({{1,0,0}, 256, {{256,y,z},{256,y+d,z},{256,y+d,z+d},{256,y,z+d}},
                           QString::number(i), {0,16,0}, {0,0,16}, {}});
    }
    scene.brushes.append(wall);
    scene.points.append({7, {100,0,0}, "info_target"});
    MapModels models;
    EditorCamera camera{{0,0,0},0,0};
    camera.models = &models;
    WalkGpu gpu(BrushApi::Vulkan);
    QImage ids, reference;
    for (bool picking : {false, true}) {
        QList<qint64> samples;
        size_t warmUploads = 0;
        camera.pointIds = picking ? &ids : nullptr;
        for (int i = -3; i < 40; ++i) {
            timer.start();
            auto image = renderMapGpu(gpu, scene, camera, {640,640}, textures, -1,-1, {},{},
                                      RenderStyle::Textured, false);
            const auto id = picking && !ids.isNull() ? ids.pixel(320,320) : 0u;
            const auto ns = timer.nsecsElapsed();
            ASSERT_TRUE(gpu.isVulkan() && !image.isNull());
            ASSERT_GT(gpu.lastReadbackBytes(), 0);
            if (i == -1) warmUploads = gpu.textureStats().uploads;
            if (picking) ASSERT_EQ(id, 8u);
            if (reference.isNull()) reference = image;
            ASSERT_EQ(image, reference);
            if (i >= 0) samples.append(ns);
        }
        std::sort(samples.begin(), samples.end());
        const auto hash = QCryptographicHash::hash(
            QByteArrayView(reinterpret_cast<const char*>(reference.constBits()), reference.sizeInBytes()),
            QCryptographicHash::Sha256);
        std::cout << gpu.device().toStdString() << " picking=" << picking
                  << " uploads=" << gpu.textureStats().uploads - warmUploads
                  << " median_us=" << (samples[19]+samples[20])/2000. << " p95_us=" << samples[37]/1000.
                  << " sha256=" << hash.toHex().constData() << std::endl;
    }
}
} // namespace gams
