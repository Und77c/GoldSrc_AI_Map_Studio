#include "apps/desktop/model_browser.h"
#include "apps/desktop/window.h"
#include <QApplication>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>
#include <gtest/gtest.h>

using namespace gams;
namespace {
QString fixture() { return QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/workshop_fan.mdl"); }
QByteArray read(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return f.readAll();
}
bool save(const QString& path, const QByteArray& data) {
    QFile f(path);
    return f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(data) == data.size();
}
int get(const QByteArray& b, int at) { return qFromLittleEndian<qint32>(b.constData() + at); }
void put(QByteArray& b, int at, int n) { qToLittleEndian<qint32>(n, b.data() + at); }
void shortAt(QByteArray& b, int at, int n) { qToLittleEndian<qint16>(qint16(n), b.data() + at); }
void near(QVector3D actual, QVector3D expected) { EXPECT_LT((actual - expected).length(), 0.0001f); }
} // namespace
TEST(Mdl, EmbeddedGeometrySkinPoseAndBounds) {
    auto result = mdl::open(fixture());
    ASSERT_TRUE(result) << result.error().message.toStdString();
    const auto& m = result.value();
    EXPECT_EQ(m.name, "workshop_fan");
    EXPECT_EQ(m.bones.size(), 2);
    EXPECT_EQ(m.bones[1].parent, 0);
    ASSERT_EQ(m.parts.size(), 1);
    const auto& sub = m.parts[0].models.at(0);
    EXPECT_EQ(sub.meshes, 3);
    EXPECT_EQ(sub.vertices.size(), 1254);
    EXPECT_EQ(sub.triangles.size(), 632);
    ASSERT_EQ(m.textures.size(), 3);
    EXPECT_EQ(m.textures[0].image.size(), QSize(32, 32));
    EXPECT_EQ(m.textures[0].image.pixelIndex(0, 0), 9);
    EXPECT_EQ(m.textures[0].image.colorCount(), 256);
    EXPECT_EQ(m.skins.at(1).at(0), 1);
    EXPECT_EQ(m.sha256.toLatin1(),
              QCryptographicHash::hash(read(fixture()), QCryptographicHash::Sha256).toHex());
    near(m.bounds.max, {28, 28, 66});
    ASSERT_EQ(m.sequences.size(), 1);
    auto& s = m.sequences[0];
    EXPECT_EQ(s.frames, 9);
    EXPECT_EQ(s.fps, 8);
    near(s.bounds.min, {-28, -28, 0});
    near(mdl::pose(m, 0, 0)[1].map({0, 10, 0}), {5, 10, 36});
    near(mdl::pose(m, 0, 2)[1].map({0, 10, 0}), {5, 0, 46});
    near(mdl::pose(m, 0, 1.5f)[1].map({0, 10, 0}), {5, 3.826834f, 45.238796f});
}
TEST(Mdl, ReadsDeclaredPayloadAndFingerprintsCompleteFile) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    auto path = dir.filePath("padded.mdl");
    const auto payload = read(fixture());
    const auto padded = payload + "\n\n";
    ASSERT_TRUE(save(path, padded));
    auto result = mdl::open(path);
    ASSERT_TRUE(result) << result.error().message.toStdString();
    EXPECT_EQ(result.value().sha256.toLatin1(), QCryptographicHash::hash(padded, QCryptographicHash::Sha256).toHex());
    EXPECT_EQ(result.value().parts.at(0).models.at(0).triangles.size(), 632);
    EXPECT_EQ(read(path), padded);

    // The palette is present on disk, but lies outside the declared payload.
    auto shortPayload = padded;
    put(shortPayload, 72, get(payload, 188));
    ASSERT_TRUE(save(path, shortPayload));
    EXPECT_FALSE(mdl::open(path));
}
TEST(Mdl, Accepts64StudioTexturesAndRejectsOnePixelOverBudget) {
    auto data = read(fixture());
    constexpr int side = 512, count = 64, entrySize = 80;
    const int table = int(data.size());
    data.append(QByteArray((count + 1) * entrySize, 0));
    const int pixels = int(data.size());
    data.append(QByteArray(side * side + 768, char(17)));
    // Shared file offsets still produce one decoded image per table entry.
    for (int i = 0; i <= count; ++i) {
        const int entry = table + i * entrySize;
        put(data, entry + 68, i < count ? side : 1);
        put(data, entry + 72, i < count ? side : 1);
        put(data, entry + 76, pixels);
    }
    put(data, 72, int(data.size()));
    put(data, 180, count);
    put(data, 184, table);
    QTemporaryDir dir;
    const auto path = dir.filePath("texture_set.mdl");
    ASSERT_TRUE(save(path, data));
    const auto accepted = mdl::open(path);
    ASSERT_TRUE(accepted) << accepted.error().message.toStdString();
    ASSERT_EQ(accepted.value().textures.size(), count);
    const auto& last = accepted.value().textures.last().image;
    EXPECT_EQ(last.size(), QSize(side, side));
    EXPECT_EQ(last.pixelIndex(side - 1, side - 1), 17);
    put(data, 180, count + 1);
    ASSERT_TRUE(save(path, data));
    const auto rejected = mdl::open(path);
    ASSERT_FALSE(rejected);
    EXPECT_EQ(rejected.error().message, "Decoded texture budget exceeded");
}
TEST(Mdl, RepeatedRleAndTriangleStripOrdering) {
    auto b = read(fixture());
    int seq = get(b, 168), anim = get(b, seq + 124);
    int track = anim + 12 + qFromLittleEndian<quint16>(b.constData() + anim + 18);
    b[track] = 2;
    b[track + 1] = 4;
    shortAt(b, track + 2, 0);
    shortAt(b, track + 4, 90);
    b[track + 6] = 2;
    b[track + 7] = 5;
    shortAt(b, track + 8, 180);
    shortAt(b, track + 10, 270);
    int sub = get(b, get(b, 208) + 72), mesh = get(b, sub + 76), cmd = get(b, mesh + 4);
    shortAt(b, cmd, 4);
    QTemporaryDir temp;
    auto path = temp.filePath("strip.mdl");
    ASSERT_TRUE(save(path, b));
    auto r = mdl::open(path);
    ASSERT_TRUE(r) << r.error().message.toStdString();
    near(mdl::pose(r.value(), 0, 3)[1].map({0, 10, 0}), {5, 0, 46});
    near(mdl::pose(r.value(), 0, 4)[1].map({0, 10, 0}), {5, -10, 36});
    const auto& tris = r.value().parts[0].models[0].triangles;
    EXPECT_EQ(tris[0].corners[2].vertex, tris[1].corners[0].vertex);
    EXPECT_EQ(tris[0].corners[1].vertex, tris[1].corners[1].vertex);
}
TEST(Mdl, ValveStudioCompilerOutput) {
    auto path = QFileInfo(fixture()).dir().filePath("sdk_triangle.mdl");
    auto result = mdl::open(path);
    ASSERT_TRUE(result) << result.error().message.toStdString();
    const auto& m = result.value();
    ASSERT_EQ(m.parts.size(), 1);
    ASSERT_EQ(m.parts[0].models.at(0).triangles.size(), 1);
    EXPECT_EQ(m.parts[0].models.at(0).vertices.size(), 3);
    ASSERT_EQ(m.sequences.size(), 1);
    EXPECT_EQ(m.sequences[0].name, "slide");
    EXPECT_EQ(m.sequences[0].frames, 3);
    auto p0 = mdl::pose(m, 0, 0)[0].map(QVector3D{}), p1 = mdl::pose(m, 0, 1)[0].map(QVector3D{});
    // Independent byte inspection of the SDK output: Z scale times signed sample 2047.
    near(p1 - p0, {0, 0, 0.003906369209289551f * 2047});
    ASSERT_EQ(m.textures.size(), 1);
    EXPECT_EQ(m.textures[0].image.size(), QSize(16, 16));
}
TEST(Mdl, IndexedTransparencyBodyVariantsAndBlendSamples) {
    auto bytes = read(fixture());
    int tex = get(bytes, 184), pixel = get(bytes, tex + 76);
    put(bytes, tex + 64, 64);
    bytes[pixel] = char(255);
    int seq = get(bytes, 168), oldAnim = get(bytes, seq + 124);
    auto anim = bytes.mid(oldAnim, 44);
    int newAnim = int(bytes.size());
    bytes.append(QByteArray(24, 0)); // Blend 0 has the bind pose.
    bytes.append(anim);              // Blend 1 retains the self-relative rotor channel.
    put(bytes, seq + 120, 2);
    put(bytes, seq + 124, newAnim);
    int part = get(bytes, 208), sub = get(bytes, part + 72);
    auto geometry = bytes.mid(sub, 112);
    int newSubs = int(bytes.size());
    bytes.append(geometry);
    bytes.append(geometry);
    bytes.replace(newSubs + 112, 4, QByteArray("alt\0", 4));
    put(bytes, part + 64, 2);
    put(bytes, part + 72, newSubs);
    put(bytes, 72, int(bytes.size()));
    QTemporaryDir dir;
    auto path = dir.filePath("variants.mdl");
    ASSERT_TRUE(save(path, bytes));
    auto r = mdl::open(path);
    ASSERT_TRUE(r) << r.error().message.toStdString();
    auto& m = r.value();
    EXPECT_EQ(qAlpha(m.textures[0].image.pixel(0, 0)), 0);
    EXPECT_EQ(qAlpha(m.textures[0].image.pixel(1, 0)), 255);
    ASSERT_EQ(m.parts[0].models.size(), 2);
    EXPECT_EQ(m.parts[0].models[1].name, "alt");
    near(mdl::pose(m, 0, 2, 0)[1].map({0, 10, 0}), {5, 10, 36});
    near(mdl::pose(m, 0, 2, 1)[1].map({0, 10, 0}), {5, 0, 46});
}
TEST(Mdl, ExternalTexturesAndSequenceGroupReload) {
    QTemporaryDir dir;
    const auto path = dir.filePath("separate.mdl");
    auto original = read(fixture());
    auto b = original;
    put(b, 180, 0);
    put(b, 184, 0);
    put(b, 188, 0);
    put(b, 192, 0);
    put(b, 196, 0);
    int seq = get(b, 168), groups = int(b.size()), old = get(b, 176), anim = get(b, seq + 124);
    b.append(original.mid(old, 104));
    b.append(QByteArray(104, 0));
    b.replace(groups + 104 + 32, 19, "../outside/nope.mdl");
    put(b, 172, 2);
    put(b, 176, groups);
    put(b, seq + 156, 1);
    put(b, seq + 124, 76);
    put(b, 72, int(b.size()));
    ASSERT_TRUE(save(path, b));
    auto missing = mdl::open(path);
    ASSERT_TRUE(missing);
    EXPECT_TRUE(missing.value().textures.isEmpty());
    EXPECT_TRUE(missing.value().sequences[0].blends.isEmpty());
    EXPECT_EQ(missing.value().dependencies.filter("Missing").size(), 2);
    EXPECT_EQ(missing.value().parts.size(), 1);
    auto tex = original;
    put(tex, 204, 0);
    put(tex, 164, 0);
    put(tex, 140, 0);
    ASSERT_TRUE(save(dir.filePath("separateT.mdl"), tex + "\n\n"));
    QByteArray companion(76, 0);
    companion.replace(0, 4, "IDSQ");
    put(companion, 4, 10);
    companion.append(original.mid(anim, 44));
    put(companion, 72, int(companion.size()));
    ASSERT_TRUE(save(dir.filePath("separate01.mdl"), companion + "\n\n"));
    auto complete = mdl::open(path);
    ASSERT_TRUE(complete) << complete.error().message.toStdString();
    EXPECT_EQ(complete.value().dependencies.filter("Loaded").size(), 2);
    EXPECT_EQ(complete.value().textures.size(), 3);
    near(mdl::pose(complete.value(), 0, 2)[1].map({0, 10, 0}), {5, 0, 46});
    auto textureOnly = mdl::open(dir.filePath("separateT.mdl"));
    ASSERT_TRUE(textureOnly);
    EXPECT_TRUE(textureOnly.value().parts.isEmpty());
    ASSERT_TRUE(save(dir.filePath("separate01.mdl"), companion.left(80)));
    EXPECT_FALSE(mdl::open(path));
    EXPECT_EQ(read(path), b);
}
TEST(Mdl, RejectsInvalidFieldsBeforePresentation) {
    auto original = read(fixture());
    int seq = get(original, 168), anim = get(original, seq + 124), sub = get(original, get(original, 208) + 72);
    int mesh = get(original, sub + 76), command = get(original, mesh + 4), tex = get(original, 184);
    QTemporaryDir tmp;
    auto path = tmp.filePath("bad.mdl");
    auto rejected = [&](const QByteArray& b) {
        ASSERT_TRUE(save(path, b));
        EXPECT_FALSE(mdl::open(path));
    };
    rejected(original.left(150));
    rejected(original.left(5));
    rejected(original.left(original.size() - 1));
    for (auto [at, value] : QList<QPair<int, int>>{{0, 0},
                                                   {4, 11},
                                                   {72, 0},
                                                   {get(original, 144) + 32, 1},
                                                   {168, 0x7fffffff},
                                                   {sub + 88, -1},
                                                   {tex + 76, 0x7fffffff},
                                                   {seq + 120, -1},
                                                   {seq + 156, 5},
                                                   {mesh, 1234567}}) {
        auto b = original;
        put(b, at, value);
        rejected(b);
    }
    auto b = original;
    shortAt(b, command + 2, 32000);
    rejected(b);
    b = original;
    int run = anim + 12 + qFromLittleEndian<quint16>(b.constData() + anim + 18);
    b[run + 1] = 0;
    rejected(b);
    b = original;
    shortAt(b, get(b, 200), 999);
    rejected(b);
}
TEST(MdlBrowser, TabOpensScrubsRendersAndRetainsLastGoodModel) {
    Window window;
    window.resize(1140, 740);
    window.show();
    ModelBrowser* browser = nullptr;
    auto* tabs = qobject_cast<QTabWidget*>(window.centralWidget());
    ASSERT_NE(tabs, nullptr);
    for (int i = 0; i < tabs->count(); ++i)
        if (tabs->tabText(i) == "模型浏览器") {
            tabs->setCurrentIndex(i);
            browser = dynamic_cast<ModelBrowser*>(tabs->widget(i));
            break;
        }
    ASSERT_NE(browser, nullptr);
    const auto original = read(fixture());
    ASSERT_TRUE(browser->openModel(fixture()));
    QApplication::processEvents();
    auto* view = browser->findChild<QWidget*>("mdlViewport");
    auto* slider = browser->findChild<QSlider*>("mdlFrame");
    auto* play = browser->findChild<QPushButton*>("mdlPlay");
    auto* skin = browser->findChild<QComboBox*>("mdlSkin");
    ASSERT_TRUE(view && slider && play && skin);
    QImage first = view->grab().toImage();
    ASSERT_FALSE(first.isNull());
    int tinted = 0;
    for (int y = 0; y < first.height(); y += 2)
        for (int x = 0; x < first.width(); x += 2) {
            QColor c = first.pixelColor(x, y);
            if (c.green() > c.red() * 2 && c.green() > 80)
                ++tinted;
        }
    EXPECT_GT(tinted, 100);
    slider->setValue(1);
    EXPECT_NE(first, view->grab().toImage());
    auto poseOne = view->grab().toImage();
    skin->setCurrentIndex(1);
    EXPECT_NE(poseOne, view->grab().toImage());
    play->click();
    QElapsedTimer clock;
    clock.start();
    while (slider->value() == 1 && clock.elapsed() < 2000)
        QTest::qWait(20);
    EXPECT_GT(slider->value(), 1);
    play->click();
    auto img = qEnvironmentVariable("GAMS_MDL_QA_IMAGE");
    if (!img.isEmpty()) {
        skin->setCurrentIndex(0);
        slider->setValue(1);
        ASSERT_TRUE(window.grab().save(img));
    }
    EXPECT_FALSE(browser->openModel(fixture() + ".missing"));
    EXPECT_EQ(browser->findChild<QComboBox*>("mdlSequence")->currentText(), "spin");
    auto* siblings = browser->findChild<QComboBox*>("mdlSiblings");
    ASSERT_NE(siblings, nullptr);
    int other = siblings->findText("sdk_triangle.mdl");
    ASSERT_GE(other, 0);
    siblings->setCurrentIndex(other);
    siblings->activated(other);
    EXPECT_EQ(browser->findChild<QComboBox*>("mdlSequence")->currentText(), "slide");
    EXPECT_EQ(read(fixture()), original);
}
