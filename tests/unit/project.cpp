#include "core/project/project.h"
#include "core/map_core/source.h"
#include "services/qa/qa.h"
#include <QDir>
#include <QTemporaryDir>
#include <gtest/gtest.h>
using namespace gams;
TEST(Project, RoundtripNoClobberAndIsolation) {
    QTemporaryDir tmp;
    Project p;
    p.root = tmp.path();
    p.map = tmp.filePath("original.map");
    p.wads << tmp.filePath("A.wad");
    ASSERT_TRUE(p.create());
    EXPECT_FALSE(p.create());
    auto opened = Project::open(tmp.filePath("project.gams"));
    ASSERT_TRUE(opened);
    EXPECT_EQ(opened.value().map, p.map);
    auto a = newWorkspace(p, false), b = newWorkspace(p, false), c = newWorkspace(p, true);
    ASSERT_TRUE(a);
    ASSERT_TRUE(b);
    ASSERT_TRUE(c);
    EXPECT_NE(a.value(), b.value());
    EXPECT_TRUE(c.value().contains("/build_release/"));
    p.map = QDir(a.value()).filePath("sample.map");
    EXPECT_FALSE(newWorkspace(p, false));
    ASSERT_TRUE(writeFile(tmp.filePath("hl.exe"), "marker"));
    EXPECT_FALSE(newWorkspace(p, true));
}
TEST(Project, RejectMalformedProject) {
    QTemporaryDir tmp;
    QString f = tmp.filePath("project.gams");
    ASSERT_TRUE(writeFile(f, "{}"));
    EXPECT_FALSE(Project::open(f));
}
TEST(MapInfo, ReliableWorldspawnKeys) {
    QTemporaryDir tmp;
    QString f = tmp.filePath("a.map");
    QByteArray b =
        "// export\n{\n\"classname\" \"worldspawn\"\n{ (1 2 3) }\n\"wad\" \"C:\\old\\a.wad;b.wad;\"\n}\n";
    ASSERT_TRUE(writeFile(f, b));
    auto info = mapInfo(f);
    ASSERT_TRUE(info);
    ASSERT_TRUE(info.value().wad);
    EXPECT_EQ(info.value().wad->refs.size(), 2);
    EXPECT_EQ(info.value().size, b.size());
    EXPECT_EQ(info.value().sha256, hashFile(f).value());
    EXPECT_TRUE(info.value().modified.isValid());
    EXPECT_TRUE(info.value().encoding.contains("UTF-8"));
    EXPECT_FALSE(worldWads("{\"wad\" \"broken\"}"));
    EXPECT_FALSE(hashFile(tmp.filePath("missing")));
}
