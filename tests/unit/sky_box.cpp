#include "core/assets/index.h"
#include "core/assets/sky_face.h"
#include "core/map_core/draft.h"
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <gtest/gtest.h>

namespace gams::assets {
namespace {
const QByteArray pixel = QByteArray::fromHex("0000020000000000000000000100010018003070ef");
bool putFace(const QString& path, const QByteArray& bytes = pixel) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

TEST(SkyBox, DuplicateSkyKeysUseTheSameFirstValueAsMapProperties) {
    for (const QByteArray first : {QByteArray("dawn"), QByteArray("")}) {
        const auto map = MapDocument::parse("{\"classname\" \"worldspawn\" \"skyname\" \"" + first +
                                            "\" \"skyname\" \"night\"}");
        ASSERT_TRUE(map);
        MapDraft draft(map.value());
        EXPECT_EQ(mapSkyName(map.value()), draft.firstValue(draft.entityIdAt(0), "skyname"));
    }
}

TEST(SkyBox, EachMissingAndTruncatedFaceBlocksSelectionAndPreflight) {
    QTemporaryDir root;
    ASSERT_TRUE(QDir(root.path()).mkpath("gfx/env"));
    const QStringList roots{root.path()};
    const auto map = MapDocument::parse(R"({"classname" "worldspawn" "skyname" "dawn"})");
    ASSERT_TRUE(map);
    const QStringList sides{"rt", "lf", "bk", "ft", "up", "dn"};
    for (const auto& side : sides)
        ASSERT_TRUE(putFace(root.filePath("gfx/env/dawn" + side + ".tga")));
    for (const auto& side : sides) {
        SCOPED_TRACE(side.toStdString());
        const auto relative = "gfx/env/dawn" + side + ".tga";
        const auto file = root.filePath(relative);
        ASSERT_TRUE(QFile::remove(file));
        auto box = inspectSky("dawn", roots, true);
        ASSERT_TRUE(box);
        EXPECT_FALSE(box.value().complete());
        EXPECT_EQ(box.value().missing, QStringList{relative});
        auto files = mapSkyFiles(map.value(), roots);
        ASSERT_FALSE(files);
        EXPECT_EQ(files.error().code, "asset.missing");
        EXPECT_TRUE(files.error().message.contains(relative));
        ASSERT_TRUE(putFace(file, pixel.chopped(1)));
        box = inspectSky("dawn", roots, true);
        ASSERT_TRUE(box);
        EXPECT_FALSE(box.value().complete());
        EXPECT_TRUE(box.value().missing.isEmpty());
        EXPECT_EQ(box.value().invalid, QStringList{file});
        files = mapSkyFiles(map.value(), roots);
        ASSERT_FALSE(files);
        EXPECT_EQ(files.error().code, "asset.sky");
        EXPECT_EQ(files.error().location, file);
        ASSERT_TRUE(putFace(file));
    }
    const auto result = inspectSky("dawn", roots, true);
    ASSERT_TRUE(result && result.value().complete());
    for (const auto& image : result.value().previews) {
        ASSERT_FALSE(image.isNull());
        EXPECT_EQ(image.pixel(0, 0), qRgb(239, 112, 48));
    }
    const auto files = mapSkyFiles(map.value(), roots);
    ASSERT_TRUE(files);
    EXPECT_EQ(files.value().size(), 6);
}

TEST(SkyBox, LooseFolderOverridesOnlyTheChosenSkyAndNeverFallsBackToGameFiles) {
    QTemporaryDir loose, game;
    ASSERT_TRUE(loose.isValid() && QDir(game.path()).mkpath("gfx/env"));
    const QStringList roots{game.path()};
    EXPECT_EQ(skyNameFromFile("blue_1UP.TGA"), "blue_1");
    EXPECT_TRUE(skyNameFromFile("blue.tga").isEmpty());
    EXPECT_TRUE(skyNameFromFile("../bluelf.tga").isEmpty());
    const auto map = MapDocument::parse(R"({"classname" "worldspawn" "skyname" "blue"})");
    ASSERT_TRUE(map);
    for (const auto* side : skySides) {
        const auto name = QString("blue") + side + ".tga";
        ASSERT_TRUE(putFace(game.filePath("gfx/env/" + name)));
        ASSERT_TRUE(putFace(loose.filePath(name)));
    }
    EXPECT_EQ(skyNames({}, loose.path()), QStringList{"blue"});
    const auto chosen = mapSkyFiles(map.value(), roots, loose.path());
    ASSERT_TRUE(chosen);
    for (const auto& path : chosen.value()) EXPECT_EQ(QFileInfo(path).absolutePath(), loose.path());
    ASSERT_TRUE(QFile::remove(loose.filePath("blueup.tga")));
    EXPECT_FALSE(mapSkyFiles(map.value(), roots, loose.path()));
    ASSERT_TRUE(putFace(loose.filePath("blueup.tga"), "broken"));
    EXPECT_FALSE(mapSkyFiles(map.value(), roots, loose.path()));
    EXPECT_TRUE(mapSkyFiles(map.value(), roots));
}

TEST(SkyBox, GroupByNameNeverMixDirectoriesOrHideAnInvalidOverride) {
    QTemporaryDir primary, fallback;
    for (auto* root : {&primary, &fallback})
        ASSERT_TRUE(QDir(root->path()).mkpath("gfx/env"));
    const QStringList roots{primary.path(), fallback.path()};
    for (const auto* side : {"rt", "lf", "bk", "ft", "up"})
        ASSERT_TRUE(putFace(primary.filePath(QString("gfx/env/night_2") + side + ".tga")));
    ASSERT_TRUE(putFace(fallback.filePath("gfx/env/night_2dn.tga")));
    ASSERT_TRUE(putFace(fallback.filePath("gfx/env/amber-up.tga")));
    ASSERT_TRUE(putFace(primary.filePath("gfx/env/ignore.tga")));
    ASSERT_TRUE(putFace(primary.filePath("gfx/env/invalid namert.tga")));
    EXPECT_EQ(skyNames(roots), (QStringList{"amber-", "night_2"}));
    EXPECT_FALSE(locateSky("../night_2", roots));
    EXPECT_FALSE(inspectSky("../night_2", roots, true));
    const auto partial = locateSky("night_2", roots);
    ASSERT_TRUE(partial);
    EXPECT_EQ(partial.value().missing, QStringList{"gfx/env/night_2dn.tga"});
    auto box = inspectSky("night_2", roots, true);
    ASSERT_TRUE(box);
    EXPECT_EQ(box.value().missing, QStringList{"gfx/env/night_2dn.tga"});
    for (const auto* side : {"rt", "lf", "bk", "ft", "up"})
        ASSERT_TRUE(putFace(fallback.filePath(QString("gfx/env/night_2") + side + ".tga")));
    box = inspectSky("night_2", roots, true);
    ASSERT_TRUE(box && box.value().complete());
    const auto paths = locateSky("night_2", roots);
    ASSERT_TRUE(paths);
    EXPECT_EQ(paths.value().paths, box.value().paths);
    const auto custom = locateSky("night_2", roots, primary.filePath("gfx/env"));
    ASSERT_TRUE(custom);
    EXPECT_EQ(custom.value().missing, partial.value().missing);
    for (const auto& path : box.value().paths)
        EXPECT_TRUE(path.startsWith(fallback.path() + "/"));
    ASSERT_TRUE(putFace(primary.filePath("gfx/env/night_2dn.tga"), "bad"));
    box = inspectSky("night_2", roots, true);
    ASSERT_TRUE(box);
    EXPECT_FALSE(box.value().complete());
    EXPECT_EQ(box.value().invalid.size(), 1);
}
} // namespace
} // namespace gams::assets
