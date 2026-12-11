#include "apps/vulkan_preview/mesh.h"
#include "tests/fixtures/preview.h"
#include <QFile>
#include <QTemporaryDir>
#include <gtest/gtest.h>
#include <cmath>

namespace gams::vulkan {
TEST(VulkanMesh, DemoHasFiniteTrianglesAndKnownBounds) {
    const auto demo = demoMesh();
    ASSERT_TRUE(demo);
    const auto& mesh = *demo.value();
    EXPECT_EQ(mesh.vertices.size(), 360u);
    EXPECT_EQ(mesh.faces, 60);
    EXPECT_EQ(mesh.skippedBrushes, 0);
    EXPECT_EQ(mesh.low, QVector3D(-256, -160, -24));
    EXPECT_EQ(mesh.high, QVector3D(256, 160, 176));
    for (const auto& v : mesh.vertices) {
        for (int axis = 0; axis < 3; ++axis) {
            EXPECT_TRUE(std::isfinite(v.position[axis]));
            EXPECT_GE(v.position[axis], mesh.low[axis]);
            EXPECT_LE(v.position[axis], mesh.high[axis]);
        }
    }
}

TEST(VulkanMesh, LoadsExistingMapFixture) {
    const auto room = loadMesh(QString::fromUtf8(GAMS_ROOM_FIXTURE));
    ASSERT_TRUE(room);
    EXPECT_GT(room.value()->faces, 0);
    EXPECT_EQ(room.value()->vertices.size() % 3, 0u);
    EXPECT_EQ(room.value()->skippedBrushes, 0);
}

TEST(VulkanMesh, LoadsBspWorldFaceWithReversedStoredEdge) {
    const QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    QFile file(temp.filePath("triangle.bsp"));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    const auto bytes = fixture::previewBsp();
    ASSERT_EQ(file.write(bytes), bytes.size());
    file.close();

    const auto triangle = loadMesh(file.fileName());
    ASSERT_TRUE(triangle) << triangle.error().message.toStdString();
    EXPECT_EQ(triangle.value()->vertices.size(), 3u);
    EXPECT_EQ(triangle.value()->faces, 1);
}

TEST(VulkanMesh, RejectsUnsupportedFormatAndMissingSource) {
    const QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    const auto bad = loadMesh(temp.filePath("unsupported.vmf"));
    ASSERT_FALSE(bad);
    EXPECT_EQ(bad.error().code, "vulkan.mesh.format");
    EXPECT_FALSE(loadMesh(temp.filePath("missing.map")));
    EXPECT_FALSE(loadMesh(temp.filePath("missing.bsp")));
}
} // namespace gams::vulkan
