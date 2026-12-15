#include "ui_language.h"
#include "game_resources.h"
#include <QProcess>
#include <QSettings>
#include "model_browser.h"
#include "user_preferences.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QSplitter>
#include <QTabWidget>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <limits>

namespace gams {
namespace {
QString xyz(QVector3D p) { return QString("(%1, %2, %3)").arg(p.x()).arg(p.y()).arg(p.z()); }
QString box(mdl::Bounds b) { return xyz(b.min) + " … " + xyz(b.max); }
float edge(QVector3D a, QVector3D b, float x, float y) {
    return (b.x() - a.x()) * (y - a.y()) - (b.y() - a.y()) * (x - a.x());
}
int wrap(int value, int n) { return ((value % n) + n) % n; }
} // namespace
class ModelViewport final : public QWidget {
  public:
    std::optional<mdl::Model> model;
    QList<int> choices;
    bool bones = false, bounds = false;
    int sequence = -1, blend = 0, skin = 0;
    float frame = 0;
    explicit ModelViewport(QWidget* parent) : QWidget(parent) {
        setMinimumSize(300, 260);
        setObjectName("mdlViewport");
        setToolTip(uiText("拖动旋转 · 滚轮缩放"));
    }
    void fit() {
        zoom = 1;
        yaw = -32;
        pitch = 18;
        if (!model)
            return;
        auto pose = mdl::pose(*model, -1, 0);
        QVector3D lo, hi;
        bool any = false;
        auto include = [&](QVector3D p) {
            if (!any) {
                lo = hi = p;
                any = true;
            }
            for (int i = 0; i < 3; ++i) {
                lo[i] = std::min(lo[i], p[i]);
                hi[i] = std::max(hi[i], p[i]);
            }
        };
        for (const auto& part : model->parts)
            for (const auto& sub : part.models)
                for (int i = 0; i < sub.vertices.size(); ++i)
                    include(pose[sub.bones[i]].map(sub.vertices[i]));
        if (!any) {
            include(model->bounds.min);
            include(model->bounds.max);
        }
        center = (lo + hi) * 0.5f;
        extent = std::max(1.f, (hi - lo).length());
        update();
    }

  protected:
    void mousePressEvent(QMouseEvent* e) override { anchor = e->position(); }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (!(e->buttons() & Qt::LeftButton))
            return;
        auto delta = e->position() - anchor;
        anchor = e->position();
        yaw += float(delta.x()) * 0.5f;
        pitch = std::clamp(pitch + float(delta.y()) * .5f, -89.f, 89.f);
        update();
    }
    void wheelEvent(QWheelEvent* e) override {
        zoom = std::clamp(zoom * float(std::pow(1.15, e->angleDelta().y() / 120.)), 0.1f, 16.f);
        update();
    }
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.fillRect(rect(), QColor(35, 40, 46));
        if (!model || model->parts.isEmpty()) {
            painter.setPen(Qt::white);
            painter.drawText(rect(), Qt::AlignCenter,
                             model ? uiText("此文件没有网格") : uiText("请打开 GoldSrc 模型"));
            return;
        }
        QSize size = this->size().scaled(900, 700, Qt::KeepAspectRatio).boundedTo(this->size());
        int w = size.width(), h = size.height();
        if (!w || !h)
            return;
        QImage image(size, QImage::Format_RGB32);
        image.fill(QColor(35, 40, 46));
        QList<float> depth(w * h, -std::numeric_limits<float>::infinity());
        const float ang = 0.01745329252f, cy = std::cos(yaw * ang), sy = std::sin(yaw * ang);
        const float cp = std::cos(pitch * ang), sp = std::sin(pitch * ang),
                    scale = 0.91f * std::min(w, h) * zoom / extent;
        auto project = [&](QVector3D p) {
            p -= center;
            float forward = cy * p.x() + sy * p.y();
            return QVector3D(w * .5f + (-sy * p.x() + cy * p.y()) * scale,
                             h * .5f - (cp * p.z() - sp * forward) * scale, cp * forward + sp * p.z());
        };
        const auto transforms = mdl::pose(*model, sequence, frame, blend);
        qint64 pixels = 0;
        for (int j = 0; j < model->parts.size() && pixels < 12000000; ++j) {
            const auto& part = model->parts[j];
            if (part.models.isEmpty())
                continue;
            const auto& sub = part.models[choices.value(j)];
            QList<QVector3D> pts;
            pts.reserve(sub.vertices.size());
            for (int k = 0; k < sub.vertices.size(); ++k)
                pts.append(project(transforms[sub.bones[k]].map(sub.vertices[k])));
            for (const auto& tri : sub.triangles) {
                auto a = pts[tri.corners[0].vertex], b = pts[tri.corners[1].vertex],
                     c = pts[tri.corners[2].vertex];
                float area = edge(a, b, c.x(), c.y());
                if (std::abs(area) < 0.0001f)
                    continue;
                auto bounded = [](float x, int limit) { return int(std::clamp(x, 0.f, float(limit - 1))); };
                int x0 = bounded(std::min({a.x(), b.x(), c.x()}), w),
                    x1 = bounded(std::max({a.x(), b.x(), c.x()}), w);
                int y0 = bounded(std::min({a.y(), b.y(), c.y()}), h),
                    y1 = bounded(std::max({a.y(), b.y(), c.y()}), h);
                pixels += qint64(x1 - x0 + 1) * (y1 - y0 + 1);
                if (pixels > 12000000)
                    break;
                const QImage* texture = nullptr;
                if (skin >= 0 && skin < model->skins.size()) {
                    int id = model->skins[skin].value(tri.skinRef, -1);
                    if (id >= 0 && id < model->textures.size())
                        texture = &model->textures[id].image;
                }
                for (int y = y0; y <= y1; ++y) {
                    auto* row = reinterpret_cast<QRgb*>(image.scanLine(y));
                    for (int x = x0; x <= x1; ++x) {
                        float u = edge(b, c, x + .5f, y + .5f) / area, v = edge(c, a, x + .5f, y + .5f) / area,
                              t = 1 - u - v;
                        if (u < 0 || v < 0 || t < 0)
                            continue;
                        float z = u * a.z() + v * b.z() + t * c.z();
                        if (z <= depth[y * w + x])
                            continue;
                        auto coord = [&](int mdl::Corner::* field) {
                            return int(std::floor(u * (tri.corners[0].*field) + v * (tri.corners[1].*field) +
                                                  t * (tri.corners[2].*field)));
                        };
                        QRgb color = qRgb(162, 174, 184);
                        if (texture)
                            color = texture->pixel(wrap(coord(&mdl::Corner::s), texture->width()),
                                                   wrap(coord(&mdl::Corner::t), texture->height()));
                        if (qAlpha(color)) {
                            row[x] = color;
                            depth[y * w + x] = z;
                        }
                    }
                }
            }
        }
        painter.drawImage(rect(), image);
        painter.save();
        painter.scale(double(width()) / w, double(height()) / h);
        auto point = [&](QVector3D v) {
            auto p = project(v);
            return QPointF(p.x(), p.y());
        };
        if (bounds) {
            auto drawBox = [&](mdl::Bounds b, QColor color) {
                painter.setPen(color);
                std::array<QPointF, 8> points;
                for (int i = 0; i < 8; ++i)
                    points[i] = point({i & 1 ? b.max.x() : b.min.x(), i & 2 ? b.max.y() : b.min.y(),
                                       i & 4 ? b.max.z() : b.min.z()});
                for (int i = 0; i < 8; ++i)
                    for (int bit : {1, 2, 4})
                        if (!(i & bit))
                            painter.drawLine(points[i], points[i | bit]);
            };
            drawBox(model->bounds, QColor(65, 200, 240));
            if (sequence >= 0)
                drawBox(model->sequences[sequence].bounds, QColor(240, 180, 75));
        }
        if (bones) {
            painter.setPen(QPen(QColor(155, 246, 120), 2));
            for (int i = 0; i < transforms.size(); ++i) {
                auto p = point(transforms[i].map(QVector3D{}));
                int parent = model->bones[i].parent;
                if (parent >= 0)
                    painter.drawLine(p, point(transforms[parent].map(QVector3D{})));
                painter.drawEllipse(p, 2, 2);
            }
        }
        painter.restore();
        if (pixels > 12000000) {
            painter.setPen(Qt::white);
            painter.drawText(8, 20, uiText("预览已达像素上限，仅显示部分网格"));
        }
    }

  private:
    QPointF anchor;
    QVector3D center;
    float extent = 1, zoom = 1, yaw = -32, pitch = 18;
};

QWidget* createModelFilePreview(mdl::Model snapshot, QWidget* parent) {
    auto* view = new ModelViewport(parent);
    view->model = std::move(snapshot);
    view->fit();
    return view;
}

ModelBrowser::ModelBrowser(QWidget* parent, const QString& directory) : QWidget(parent) {
    auto layout = new QVBoxLayout(this);
    auto top = new QHBoxLayout;
    layout->addLayout(top);
    auto open = new QPushButton(uiText("打开 MDL…"));
    top->addWidget(open);
    auto* external = new QPushButton(uiText("外部查看器…"));
    top->addWidget(external);
    connect(external, &QPushButton::clicked, this, [this] {
        if (!model) { status->setText(uiText("请先打开 MDL 文件。")); return; }
        const QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
        const auto viewer = gamePath(prefs.value("editor/game/resources").toMap(), "modelViewer");
        if (!QFileInfo(viewer).isFile() || !QProcess::startDetached(viewer, {model->source}, QFileInfo(viewer).absolutePath()))
            status->setText(uiText("无法打开外部查看器，请检查 F2 → 游戏配置 → 目录中的模型浏览器。"));
    });
    open->setObjectName("mdlOpen");
    siblings = new QComboBox;
    siblings->setObjectName("mdlSiblings");
    siblings->setEnabled(false);
    siblings->setToolTip(uiText("切换到同一文件夹内的其他 MDL"));
    siblings->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    siblings->setMinimumContentsLength(14);
    top->addWidget(siblings, 1);
    fileLabel = new QLabel(uiText("尚未打开模型"));
    fileLabel->setTextFormat(Qt::PlainText);
    fileLabel->setWordWrap(true);
    fileLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(fileLabel);
    auto reset = new QPushButton(uiText("适应视图"));
    top->addWidget(reset);
    auto splitter = new QSplitter;
    layout->addWidget(splitter, 1);
    auto tabs = new QTabWidget;
    splitter->addWidget(tabs);
    view = new ModelViewport(this);
    tabs->addTab(view, uiText("三维模型"));
    texturePreview = new QLabel;
    texturePreview->setAlignment(Qt::AlignCenter);
    tabs->addTab(texturePreview, uiText("纹理"));
    auto side = new QWidget;
    splitter->addWidget(side);
    auto sideLayout = new QVBoxLayout(side);
    sideLayout->setContentsMargins(8, 0, 0, 0);
    auto fields = new QFormLayout;
    fields->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    sideLayout->addLayout(fields);
    auto combo = [&](QString label, QString name) {
        auto c = new QComboBox;
        c->setObjectName(name);
        fields->addRow(label, c);
        return c;
    };
    sequence = combo(uiText("动画序列"), "mdlSequence");
    blend = combo(uiText("混合样本"), "mdlBlend");
    skin = combo(uiText("皮肤组"), "mdlSkin");
    body = combo(uiText("身体部件"), "mdlBody");
    variant = combo(uiText("子模型"), "mdlVariant");
    texture = combo(uiText("纹理"), "mdlTexture");
    for (auto c : {sequence, blend, skin, body, variant, texture}) {
        c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        c->setMinimumContentsLength(12);
    }
    auto skeleton = new QCheckBox(uiText("显示骨骼"));
    auto boxes = new QCheckBox(uiText("显示模型和动画边界"));
    fields->addRow(skeleton);
    fields->addRow(boxes);
    info = new QPlainTextEdit;
    info->setReadOnly(true);
    info->setObjectName("mdlInfo");
    info->setAccessibleName(uiText("模型信息"));
    sideLayout->addWidget(info, 1);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({700, 360});
    auto timeline = new QHBoxLayout;
    layout->addLayout(timeline);
    play = new QPushButton(uiText("播放"));
    play->setObjectName("mdlPlay");
    play->setEnabled(false);
    timeline->addWidget(play);
    slider = new QSlider(Qt::Horizontal);
    slider->setObjectName("mdlFrame");
    slider->setEnabled(false);
    timeline->addWidget(slider, 1);
    frameLabel = new QLabel;
    timeline->addWidget(frameLabel);
    status = new QLabel;
    status->setTextFormat(Qt::PlainText);
    status->setObjectName("mdlStatus");
    status->setWordWrap(true);
    layout->addWidget(status);
    connect(siblings, &QComboBox::activated, this, [this](int n) {
        if (!model || n < 0)
            return;
        QFileInfo current(model->source);
        if (!openModel(current.dir().filePath(siblings->itemText(n))))
            siblings->setCurrentText(current.fileName());
    });
    connect(open, &QPushButton::clicked, this, [this, directory] {
        auto p =
            QFileDialog::getOpenFileName(this, uiText("打开 GoldSrc 模型"), directory, uiText("GoldSrc 模型 (*.mdl);;所有文件 (*)"));
        if (!p.isEmpty())
            openModel(p);
    });
    connect(reset, &QPushButton::clicked, this, [this] { view->fit(); });
    connect(skeleton, &QCheckBox::toggled, this, [this](bool v) {
        view->bones = v;
        view->update();
    });
    connect(boxes, &QCheckBox::toggled, this, [this](bool v) {
        view->bounds = v;
        view->update();
    });
    skeleton->setObjectName("mdlSkeleton");
    boxes->setObjectName("mdlBounds");
    userPreferences::remember(*skeleton, "browser/model/skeleton");
    userPreferences::remember(*boxes, "browser/model/bounds");
    connect(sequence, &QComboBox::currentIndexChanged, this, [this] { selectSequence(); });
    connect(blend, &QComboBox::currentIndexChanged, this, [this](int n) {
        view->blend = n;
        view->update();
    });
    connect(skin, &QComboBox::currentIndexChanged, this, [this](int n) {
        view->skin = n;
        view->update();
    });
    connect(body, &QComboBox::currentIndexChanged, this, [this] { selectPart(); });
    connect(variant, &QComboBox::currentIndexChanged, this, [this](int n) {
        if (n >= 0 && body->currentIndex() >= 0) {
            view->choices[body->currentIndex()] = n;
            view->update();
        }
    });
    connect(texture, &QComboBox::currentIndexChanged, this, [this] { updateTexture(); });
    connect(slider, &QSlider::valueChanged, this, [this](int n) {
        elapsed.restart();
        updateFrame(float(n));
    });
    timer.setInterval(16);
    connect(play, &QPushButton::clicked, this, [this] {
        if (timer.isActive()) {
            timer.stop();
            play->setText(uiText("播放"));
            return;
        }
        if (frame >= slider->maximum())
            updateFrame(0);
        elapsed.start();
        timer.start();
        play->setText(uiText("暂停"));
    });
    connect(&timer, &QTimer::timeout, this, [this] {
        if (!isVisible()) {
            timer.stop();
            play->setText(uiText("播放"));
            return;
        }
        const auto& s = model->sequences[view->sequence];
        float next = frame + s.fps * elapsed.restart() / 1000.f;
        if (next >= s.frames - 1) {
            if (s.flags & 1)
                next = std::fmod(next, float(s.frames - 1));
            else {
                next = float(s.frames - 1);
                timer.stop();
                play->setText(uiText("播放"));
            }
        }
        updateFrame(next);
    });
}
bool ModelBrowser::openModel(const QString& path,const QString& expectedHash) {
    auto result = mdl::open(path);
    if(result && !expectedHash.isEmpty() && result.value().sha256!=expectedHash){status->setText(uiText("MDL 文件已改动，请刷新资源索引。"));return false;}
    if (!result) {
        status->setText(QFileInfo(path).fileName() + " · " + result.error().message);
        return false;
    }
    timer.stop();
    play->setText(uiText("播放"));
    view->model = result.value();
    model = &*view->model;
    view->choices = QList<int>(model->parts.size(), 0);
    QFileInfo current(path);
    {
        QSignalBlocker block(siblings);
        siblings->clear();
        siblings->addItems(current.dir().entryList({"*.mdl"}, QDir::Files, QDir::Name | QDir::IgnoreCase));
        int selected = siblings->findText(current.fileName(), Qt::MatchFixedString);
        if (selected < 0) {
            siblings->addItem(current.fileName());
            selected = siblings->count() - 1;
        }
        siblings->setCurrentIndex(selected);
        siblings->setEnabled(true);
    }
    fileLabel->setText(model->name);
    fileLabel->setToolTip(model->source);
    {
        QSignalBlocker s(sequence), b(body), t(texture), f(skin);
        sequence->clear();
        body->clear();
        skin->clear();
        texture->clear();
        for (const auto& item : model->sequences)
            sequence->addItem(item.name);
        for (const auto& item : model->parts)
            body->addItem(item.name);
        for (const auto& item : model->textures)
            texture->addItem(
                QString("%1 · %2 × %3").arg(item.name).arg(item.image.width()).arg(item.image.height()));
        for (int i = 0; i < model->skins.size(); ++i)
            skin->addItem(QString::number(i));
    }
    QStringList lines;
    int meshes = 0, vertices = 0, triangles = 0;
    for (const auto& p : model->parts)
        for (const auto& s : p.models) {
            meshes += s.meshes;
            vertices += int(s.vertices.size());
            triangles += int(s.triangles.size());
        }
    lines << uiText("全部子模型共 %1 个网格 · %2 个顶点 · %3 个三角面")
                 .arg(meshes)
                 .arg(vertices)
                 .arg(triangles)
          << uiText("模型边界 ") + box(model->bounds) << uiText("移动碰撞边界 ") + box(model->hull)
          << uiText("%1 根骨骼").arg(model->bones.size());
    for (const auto& bone : model->bones)
        lines << bone.name + " ← " + (bone.parent < 0 ? uiText("根骨骼") : model->bones[bone.parent].name);
    lines << model->dependencies << "SHA256 " + model->sha256;
    info->setPlainText(lines.join('\n'));
    view->skin = skin->currentIndex();
    selectPart();
    selectSequence();
    updateTexture();
    view->fit();
    return true;
}
void ModelBrowser::selectPart() {
    QSignalBlocker block(variant);
    variant->clear();
    if (!model || body->currentIndex() < 0)
        return;
    for (const auto& sub : model->parts[body->currentIndex()].models)
        variant->addItem(sub.name);
    variant->setCurrentIndex(view->choices[body->currentIndex()]);
}
void ModelBrowser::selectSequence() {
    timer.stop();
    play->setText(uiText("播放"));
    int n = sequence->currentIndex();
    view->sequence = n;
    blend->clear();
    bool animate = false;
    QString description;
    if (model && n >= 0) {
        const auto& s = model->sequences[n];
        for (int i = 0; i < s.blends.size(); ++i)
            blend->addItem(QString::number(i));
        slider->setRange(0, s.frames - 1);
        animate = s.unavailable.isEmpty() && s.frames > 1;
        description = uiText("%1 帧/秒 · %2 帧 · %3 · 边界 %4 %5")
                          .arg(s.fps)
                          .arg(s.frames)
                          .arg(s.flags & 1 ? uiText("循环") : uiText("播放一次"), box(s.bounds), s.unavailable);
        play->setEnabled(animate && s.fps > 0);
    } else {
        slider->setRange(0, 0);
        play->setEnabled(false);
        description = uiText("此模型没有动画序列");
    }
    if (model && !model->dependencies.isEmpty())
        description += " · " + model->dependencies.join(" · ");
    status->setText(description);
    slider->setEnabled(animate);
    updateFrame(0);
}
void ModelBrowser::updateFrame(float value) {
    QSignalBlocker block(slider);
    frame = value;
    slider->setValue(int(value));
    view->frame = value;
    frameLabel->setText(QString("%1 / %2").arg(int(value)).arg(slider->maximum()));
    view->update();
}
void ModelBrowser::updateTexture() {
    int n = texture->currentIndex();
    if (!model || n < 0) {
        texturePreview->setText(uiText("尚未载入纹理"));
        return;
    }
    const auto& image = model->textures[n].image;
    texturePreview->setPixmap(
        QPixmap::fromImage(image.scaled(320, 320, Qt::KeepAspectRatio, Qt::FastTransformation)));
}
} // namespace gams
