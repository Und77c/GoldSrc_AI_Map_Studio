#include <QtGlobal>
#include <gtest/gtest.h>
TEST(DesktopDependency, Qt6) { EXPECT_EQ(QT_VERSION_MAJOR, 6); }
