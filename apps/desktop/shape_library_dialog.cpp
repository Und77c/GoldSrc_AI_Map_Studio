#include "shape_library_dialog.h"
#include "passage_editor.h"
#include "road_editor.h"
#include <QTabBar>
#include <QStackedWidget>
#include "core/map_core/terrain_section.h"
#include "editor_render.h"
#include "ui_language.h"
#include <QCache>
#include <QGridLayout>
#include <QStandardItemModel>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QtConcurrentRun>
#include <memory>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <algorithm>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include <QRandomGenerator>
#include <QSignalBlocker>
#include <QVBoxLayout>

namespace gams {
namespace {
// The top view and the rewrite use the same MAP corners, including shared seams.
class TerrainPlan final : public QWidget {
  public:
    explicit TerrainPlan(bool compact = false) {
        setObjectName("terrainPlan");
        setMinimumSize(compact ? 144 : 420, 156);
        setCursor(Qt::CrossCursor);
    }
    std::function<void()> selectionChanged;
    std::optional<PrimitivePoint> point() const {
        if (index < 0) return {};
        return surface[index / 3][index % 3];
    }
    void display(const QList<BrushClipboard::TerrainTriangle>& triangles, bool localEdit) {
        surface = triangles;
        if (!localEdit || reference.size() != surface.size()) {
            reference = surface;
            index = -1;
        }
        if (!surface.isEmpty()) {
            low = high = surface.first()[0];
            for (const auto& triangle : std::as_const(surface))
                for (const auto& p : triangle)
                    for (int i = 0; i < 3; ++i) {
                        low[i] = std::min(low[i], p[i]);
                        high[i] = std::max(high[i], p[i]);
                    }
        }
        update();
        selectionChanged();
    }

  private:
    QList<BrushClipboard::TerrainTriangle> surface, reference;
    PrimitivePoint low{}, high{};
    qsizetype index{-1};

    QPointF pixel(const PrimitivePoint& p) const {
        const auto scale = std::min((width() - 28) / (high[0] - low[0]), (height() - 28) / (high[1] - low[1]));
        return {width() * .5 + (p[0] - (low[0] + high[0]) * .5) * scale,
                height() * .5 - (p[1] - (low[1] + high[1]) * .5) * scale};
    }
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton) return;
        double best = 15.;
        index = -1;
        qsizetype i = 0;
        for (const auto& triangle : std::as_const(surface))
            for (const auto& p : triangle) {
                const auto distance = QLineF(pixel(p), event->position()).length();
                if (distance < best) {
                    best = distance;
                    index = i;
                }
                ++i;
            }
        update();
        selectionChanged();
    }
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.fillRect(rect(), QColor("#19212a"));
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QColor("#7897a9"));
        const double mid = (high[2] + low[2]) * .5;
        const double span = std::max(1., high[2] - low[2]);
        for (const auto& t : std::as_const(surface)) {
            const double value = ((t[0][2] + t[1][2] + t[2][2]) / 3 - mid) / span;
            painter.setBrush(QColor::fromHslF(.55f, .38f, float(.35 + .46 * value)));
            painter.drawPolygon(QPolygonF{pixel(t[0]), pixel(t[1]), pixel(t[2])});
        }
        // Mark local edits relative to the latest whole-shape preview.
        const QColor ink("#142d3d"), raised("#ffbc62"), lowered("#50e5d2"), dot("#dcf5ff");
        for (qsizetype i = 0; i < surface.size(); ++i) {
            for (int j = 0; j < 3; ++j) {
                const auto& p = surface.at(i)[j];
                const auto pos = pixel(p);
                const auto delta = p[2] - reference.at(i)[j][2];
                painter.setPen(ink);
                if (std::abs(delta) < .001) {
                    painter.setBrush(dot);
                    painter.drawEllipse(pos, 3., 3.);
                    continue;
                }
                painter.setBrush(delta > 0 ? raised : lowered);
                painter.drawEllipse(pos, 7., 7.);
                painter.setPen(QPen(ink, 2));
                painter.drawLine(pos - QPointF(3, 0), pos + QPointF(3, 0));
                if (delta > 0) painter.drawLine(pos - QPointF(0, 3), pos + QPointF(0, 3));
            }
        }
        if (const auto selected = point()) {
            painter.setPen(QPen(Qt::white, 2));
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(pixel(*selected), 10., 10.);
        }
    }
};

// Both the library and the creation dock edit the same generator settings.
class TerrainInputs final : public QWidget {
  public:
    explicit TerrainInputs(QStackedWidget* pages = nullptr) : pages_(pages), compact_(!pages) {
        grid_ = new QGridLayout(this);
        grid_->setContentsMargins(0,0,0,0);
        hide();
    }
    std::function<void(const TerrainSettings&)> changed;

    void configure(int preset, const std::optional<TerrainSettings>& saved = {}) {
        if (pages_) delete roadEditor_; // The dialog hosts it beside the local surface editor.
        roadEditor_ = nullptr;
        while (auto* item = grid_->takeAt(0)) {
            delete item->widget();
            delete item;
        }
        const auto params = saved ? saved : ShapeLibrary::parameters(preset);
        setVisible(params.has_value());
        settings_ = params.value_or(TerrainSettings{});
        if (!params) return;
        int count = 0;
        QHash<QWidget*,QLabel*> captions;
        auto add = [&](const char* text, QWidget* input) {
            const int columns = compact_ ? 1 : 2;
            const int row = count / columns, column = 2 * (count % columns);
            auto* caption = new QLabel(uiText(text));
            captions.insert(input,caption);
            grid_->addWidget(caption,row,column);
            grid_->addWidget(input, row, column+1);
            grid_->setColumnStretch(column+1,1);
            ++count;
        };
        auto number = [&](const char* name, const char* label, int& value, int low, int high, int step,
                          bool angle=false, bool magnitude=false) {
            auto* input = new QSpinBox;
            input->setObjectName(name);
            input->setRange(low, high);
            input->setSingleStep(step);
            input->setKeyboardTracking(false);
            input->setValue(magnitude ? std::abs(value) : value);
            if (angle) input->setSuffix(QStringLiteral("°"));
            add(label,input);
            connect(input, &QSpinBox::valueChanged, this, [this,&value,magnitude](int v) {
                value = magnitude && value < 0 ? -v : v;
                refresh();
            });
            return input;
        };
        if (settings_.custom) {
            auto& t = *settings_.custom;
            const bool bed = t.kind == TerrainKind::River;
            auto* title = new QLabel(terrainKindName(t.kind));
            title->setObjectName("customTerrainType");
            add("地形类型",title);
            auto* axis = new QComboBox;
            axis->setObjectName("customAxis");
            axis->addItems({"X","Y"});
            axis->setCurrentIndex(t.axis);
            add("纵向轴",axis);
            connect(axis,&QComboBox::currentIndexChanged,this,[this](int value) {
                auto& terrain = *settings_.custom;
                auto shape = describeTerrain(*settings_.source,terrain.kind,value);
                terrain.axis = shape.axis;
                terrain.span = shape.span;
                terrain.sections = shape.sections;
                refresh();
            });
            number("customLength","长度",t.length,25,400,5)->setSuffix("%");
            number("customWidth","宽度",t.width,25,400,5)->setSuffix("%");
            number("customHeight","高度",t.height,25,400,5)->setSuffix("%");
            if (t.kind == TerrainKind::Road || t.kind == TerrainKind::Ramp)
                number("customIncline","附加坡度",t.incline,-35,35,1,true);
            auto* curve = new QPushButton(uiText("套用 S 形"));
            auto* reset = new QPushButton(uiText("还原模板"));
            curve->setObjectName("customBend");
            reset->setObjectName("customRestore");
            for (auto* button : {curve,reset}) button->setAutoDefault(false);
            auto* actions = new QWidget;
            auto* row = new QHBoxLayout(actions);
            row->setContentsMargins(0,0,0,0);
            row->addWidget(curve);
            row->addWidget(reset);
            if (!compact_ && count%2) ++count;
            grid_->addWidget(actions,compact_ ? count : count/2,0,1,compact_ ? 2 : 4);
            count += compact_ ? 1 : 2;
            connect(curve,&QPushButton::clicked,this,[this] {
                auto& terrain = *settings_.custom;
                const int amplitude = std::clamp(qRound(terrain.span*terrain.length*.00125),1,128);
                for (int i = 0; i < 5; ++i) {
                    constexpr double bends[] = {-.65,-1,0,1,.65};
                    const int value = qRound(amplitude*bends[i]);
                    if (terrain.kind == TerrainKind::River) terrain.river.points[i].offset = value;
                    else terrain.points[i].offset = value;
                }
                refresh();
            });
            connect(reset,&QPushButton::clicked,this,[this,axis] {
                auto& terrain = *settings_.custom;
                terrain = describeTerrain(*settings_.source,terrain.kind);
                const QSignalBlocker block(axis);
                axis->setCurrentIndex(terrain.axis);
                for (auto* field : findChildren<QSpinBox*>()) {
                    if (!field->objectName().startsWith("custom")) continue;
                    const QSignalBlocker silence(field);
                    field->setValue(field->objectName() == "customIncline" ? 0 : 100);
                }
                refresh();
            });
            const bool generic = !bed && t.kind != TerrainKind::Road && t.kind != TerrainKind::Ramp;
            roadEditor_ = new RoadEditor(compact_,bed,generic);
            roadEditor_->changed = [this](const PassageProfile& points) {
                settings_.custom->points = points;
                refresh();
            };
            roadEditor_->riverChanged = [this](const RiverProfile& river) {
                settings_.custom->river = river;
                refresh();
            };
        } else if (settings_.road) {
            auto& r = *settings_.road;
            auto* path = new QComboBox;
            path->setObjectName("roadPath");
            path->addItems({uiText("圆弧"),uiText("S 形"),uiText("直线")});
            add("路线模板",path);
            if (settings_.slope) number("roadIncline","倾斜角度",r.incline,-35,35,1,true);
            auto* width = number("roadWidth","路宽",r.width,32,256,8);
            number("roadThickness","底部厚度",r.thickness,8,256,4);
            auto* segments = number("roadSegments","分段",r.segments,4,32,1);
            auto* radius = number("roadRadius","转弯半径",r.radius,128,1024,16);
            auto* length = new QSpinBox;
            length->setObjectName("roadLength");
            length->setRange(128,4096);
            length->setSingleStep(32);
            length->setValue(512);
            length->setKeyboardTracking(false);
            --count; // Length replaces radius in the same grid cell on a straight baseline.
            add("长度",length);
            auto* direction = new QComboBox;
            direction->setObjectName("roadDirection");
            direction->addItems({uiText("左转"),uiText("右转")});
            direction->setCurrentIndex(r.turn < 0 ? 1 : 0);
            add("方向",direction);
            auto* turn = number("roadTurn","转弯角度",r.turn,15,180,5,true,true);
            connect(direction,&QComboBox::currentIndexChanged,this,[this](int index) {
                settings_.road->turn = (index ? -1 : 1) * std::abs(settings_.road->turn);
                refresh();
            });
            auto showField = [captions](QWidget* field, bool show) {
                captions.value(field)->setVisible(show);
                field->setVisible(show);
            };
            showField(length,false);
            connect(length,&QSpinBox::valueChanged,this,[this](int value) {
                settings_.road->straightLength = value;
                refresh();
            });
            connect(radius,&QSpinBox::valueChanged,width,[width](int v) { width->setMaximum(std::min(v,256)); });
            auto setPoints = [this,segments](const PassageProfile& points) {
                auto& road = *settings_.road;
                road.points = points;
                const QSignalBlocker block(segments);
                segments->setMinimum(points == PassageProfile{} ? 4 : 6);
                road.segments = segments->value();
                refresh();
            };
            connect(path,&QComboBox::currentIndexChanged,this,[=,this](int mode) {
                const bool arc = mode == 0;
                showField(direction,arc);
                showField(turn,arc);
                showField(radius,arc);
                showField(length,!arc);
                auto& road = *settings_.road;
                road.straightLength = arc ? 0 : length->value();
                const QSignalBlocker block(width);
                width->setMaximum(arc ? std::min(road.radius,256) : 256);
                road.width = width->value();
                constexpr int bends[] = {-48,-64,0,64,48};
                for (int i = 0; i < 5; ++i) road.points[i].offset = mode == 1 ? bends[i] : 0;
                setPoints(road.points);
            });
            roadEditor_ = new RoadEditor(compact_);
            roadEditor_->changed = setPoints;
        } else {
            const bool river = ShapeLibrary::terrainSection(preset).has_value();
            if (settings_.river) {
                auto* path = new QComboBox;
                path->setObjectName("riverPath");
                path->addItems({uiText("自然河道"),uiText("S 形"),uiText("直线")});
                add("路线模板",path);
                connect(path,&QComboBox::currentIndexChanged,this,[this](int mode) {
                    auto& riverbed = *settings_.river;
                    riverbed.natural = mode == 0;
                    constexpr int bends[] = {-64,-96,0,96,64};
                    for (int i = 0; i < 5; ++i) riverbed.points[i].offset = mode == 1 ? bends[i] : 0;
                    refresh();
                });
                roadEditor_ = new RoadEditor(compact_,true);
                roadEditor_->riverChanged = [this](const RiverProfile& profile) {
                    settings_.river = profile;
                    refresh();
                };
            }
            number("libraryLength","长度",settings_.length,river ? 128 : 32,4096,16);
            number("libraryWidth","宽度",settings_.width,river ? 96 : 32,2048,16);
            number("libraryHeight","高度",settings_.height,river ? 24 : 8,1024,8);
            if (settings_.segments)
                number("librarySegments","分段",settings_.segments,3,32,1);
        }
        if (!roadEditor_) return;
        updateDiagram();
        if (pages_) {
            auto* tabs = new QTabBar;
            const bool bed = settings_.river || (settings_.custom && settings_.custom->kind == TerrainKind::River);
            tabs->setObjectName(bed ? "riverTabs" : "roadTabs");
            tabs->addTab(bed ? uiText("河道控制点") : settings_.custom ? uiText("地形控制点") : uiText("路线控制点"));
            if (!settings_.source || settings_.source->canVaryTerrain()) tabs->addTab(uiText("局部起伏"));
            grid_->addWidget(tabs,(count+1)/2,0,1,4);
            pages_->insertWidget(0,roadEditor_);
            pages_->setCurrentIndex(0);
            connect(tabs,&QTabBar::currentChanged,pages_,&QStackedWidget::setCurrentIndex);
        } else {
            grid_->addWidget(roadEditor_,count,0,1,2);
        }
    }

  private:
    void updateDiagram() {
        if (settings_.custom)
            roadEditor_->displayCustom(*settings_.custom);
        else if (settings_.river)
            roadEditor_->displayRiver(settings_.length,settings_.width,settings_.height,*settings_.river);
        else
            roadEditor_->display(*settings_.road);
    }
    void refresh() {
        if (roadEditor_) updateDiagram();
        changed(settings_);
    }
  public:
    bool hasCustom() const { return roadEditor_ && settings_.custom.has_value(); }
    bool customPassage() const {
        return hasCustom() && (settings_.custom->kind == TerrainKind::Tunnel ||
                               settings_.custom->kind == TerrainKind::Cave);
    }
    void randomizePassage(quint32 seed) {
        settings_.custom->points = PassageEditor::randomProfile(seed);
        refresh();
    }
  private:
    RoadEditor* roadEditor_{};
    QStackedWidget* pages_;
    bool compact_;
    TerrainSettings settings_;
    QGridLayout* grid_;
};


bool isRiver(TerrainSection section) {
    return section == TerrainSection::RiverBend || section == TerrainSection::StraightRiver;
}

QImage thumbnail(const BrushClipboard& shape, int preset, std::stop_token stop) {
    BrushScene scene;
    shape.appendPreview(scene);
    const auto center = shape.center();
    float radius = 1;
    for (const auto& brush : scene.brushes) {
        if (stop.stop_requested()) return {};
        for (const auto& face : brush.faces)
            for (auto vertex : face.vertices)
                radius = std::max(radius, (vertex - center).length());
    }
    EditorCamera camera;
    camera.yaw = 65;
    camera.pitch = -26;
    const auto section = ShapeLibrary::terrainSection(preset);
    if (section) {
        const bool river = isRiver(*section);
        camera.yaw = river ? 80 : 70;
        camera.pitch = river ? -56 : -12;
    }
    const auto params = ShapeLibrary::parameters(preset);
    const bool road = params && params->road;
    if (road) {
        camera.pitch = -42;
        if (shape.halfSize().x() > 1.5f * shape.halfSize().y()) {
            camera.yaw = 82;
            camera.pitch = -58;
        }
    }
    camera.eye = center - camera.forward() * ((section || road ? 1.89f : 2.05f) * radius + 1.f);
    return renderShapeThumbnail(scene, camera, {224, 192}, stop);
}

struct PreviewRequest {
    QString category, name;
    int preset;
    std::optional<BrushClipboard> terrainTemplate;
    quint32 seed{};
    std::optional<PrimitivePoint> point;
    int delta{};
    std::optional<PassageProfile> passage;
    std::optional<TerrainSettings> settings;
};
struct ShapePreview {
    BrushClipboard shape;
    QImage image;
    QList<BrushClipboard::TerrainTriangle> surface;
    bool localEdit{};
    std::optional<PassageProfile> passage;
    std::optional<TerrainSettings> saved;
};
using PreviewCache = QCache<QByteArray, ShapePreview>;

Result<ShapePreview> preparePreview(const ShapeLibrary& library, const PreviewRequest& request,
                                    PreviewCache& cache, std::stop_token stop) {
    const Error cancelled{"shape.cancelled", {}, {}};
    if (stop.stop_requested()) return cancelled;
    if (request.terrainTemplate) {
        if (request.passage) {
            const auto section = ShapeLibrary::terrainSection(request.preset);
            if (!section || isRiver(*section)) return cancelled;
            const auto bytes = terrainSectionMap(*section, *request.passage);
            if (!bytes) return bytes.error();
            const auto variant = BrushClipboard::read(bytes.value(), stop);
            if (!variant) return variant.error();
            auto clip = variant.value();
            auto image = thumbnail(clip, request.preset, stop);
            clip.setPlacementCenter(request.terrainTemplate->center());
            return ShapePreview{clip, image, {}, false, request.passage};
        }
        auto variant = request.point ? request.terrainTemplate->moveTerrainPoint(*request.point, request.delta, stop)
                                     : request.terrainTemplate->terrainVariation(request.seed, stop);
        if (!variant) return variant.error();
        auto clip = variant.value();
        if (ShapeLibrary::terrainSection(request.preset) == TerrainSection::RiverBend)
            clip.setPlacementCenter(request.terrainTemplate->center());
        return ShapePreview{clip, thumbnail(clip, request.preset, stop),
                            clip.terrainSurface(stop), request.point.has_value()};
    }
    QByteArray bytes, key;
    TerrainKind kind = TerrainKind::Object;
    if (request.preset >= 0) {
        key = QByteArray::number(request.preset);
    } else {
        if (!request.settings) {
            const auto entry = library.storedShape(request.name,request.category);
            if (!entry) return entry.error();
            bytes = entry.value().bytes;
            kind = entry.value().kind;
            key = terrainKindId(kind) + QCryptographicHash::hash(bytes,QCryptographicHash::Sha256);
        }
    }
    if (stop.stop_requested()) return cancelled;
    if (!request.settings)
        if (const auto* cached = cache.object(key)) return *cached;
    auto shape = request.settings ? ShapeLibrary::generate(request.preset, *request.settings,stop) :
                 request.preset >= 0 ? ShapeLibrary::terrain(request.preset) : BrushClipboard::read(bytes, stop);
    if (!shape) return shape.error();
    if (stop.stop_requested()) return cancelled;
    ShapePreview result{shape.value(), thumbnail(shape.value(), request.preset, stop),
                        shape.value().terrainSurface(stop)};
    if (request.preset < 0 && !request.settings) {
        if (kind == TerrainKind::Auto) kind = detectTerrain(shape.value());
        if (kind != TerrainKind::Object) {
            result.saved.emplace();
            result.saved->custom = describeTerrain(shape.value(),kind);
            result.saved->source = shape.value();
        } else result.surface.clear();
    }
    if (const auto section = ShapeLibrary::terrainSection(request.preset); section && !isRiver(*section))
        result.passage.emplace();
    if (stop.stop_requested()) return cancelled;
    // Count the pickable surface as well as serialized geometry and thumbnail pixels.
    const auto cost = result.shape.bytes().size() + result.image.sizeInBytes() +
                      result.surface.size() * qsizetype(sizeof(BrushClipboard::TerrainTriangle));
    if (!request.settings && cost <= cache.maxCost()) cache.insert(key, new ShapePreview(result), cost);
    return result;
}
} // namespace

class QuickShapePanel::State final : public QObject {
  public:
    State(QuickShapePanel* parent, ShapeLibrary library) : QObject(parent), library_(std::move(library)) {
        auto* layout = new QVBoxLayout(parent);
        layout->setContentsMargins(0,0,0,0);
        preview.setObjectName("quickShapePreview");
        preview.setAlignment(Qt::AlignCenter);
        preview.setFixedHeight(116);
        preview.setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        layout->addWidget(&preview);
        auto* placement = new QHBoxLayout;
        status.setTextFormat(Qt::PlainText);
        status.setWordWrap(true);
        placement->addWidget(&status, 1);
        place.setObjectName("quickPlace");
        placement->addWidget(&place);
        layout->addLayout(placement);
        layout->addWidget(&inputs);
        layout->addWidget(&passage);
        instruction.setWordWrap(true);
        layout->addWidget(&instruction);
        layout->addWidget(&plan);
        local.setContentsMargins(0,0,0,0);
        auto* row = new QHBoxLayout(&local);
        row->setContentsMargins(0,0,0,0);
        step.setRange(1,64);
        step.setValue(8);
        step.setToolTip(uiText("步长"));
        row->addWidget(&step);
        raise.setObjectName("quickRaise");
        lower.setObjectName("quickLower");
        for (auto* button : {&raise, &lower}) {
            button->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            button->setMinimumWidth(button->fontMetrics().horizontalAdvance(button->text()) + 10);
        }
        row->addWidget(&raise);
        row->addWidget(&lower);
        layout->addWidget(&local);
        auto* actions = new QHBoxLayout;
        reroll.setObjectName("quickReroll");
        reset.setObjectName("quickReset");
        actions->addWidget(&reroll);
        actions->addWidget(&reset);
        layout->addLayout(actions);
        inputs.changed = [this](const TerrainSettings& settings) {
            auto request = baseRequest();
            request.settings = settings;
            original.reset();
            submit(request);
        };
        passage.changed = [this](const PassageProfile& profile) {
            if (!original) return;
            auto request = baseRequest();
            request.terrainTemplate = original->shape;
            request.passage = profile;
            submit(request);
        };
        passage.restore = [this] { restore(); };
        plan.selectionChanged = [this] {
            raise.setEnabled(plan.point().has_value());
            lower.setEnabled(plan.point().has_value());
        };
        connect(&raise,&QPushButton::clicked,this,[this] { vary(step.value()); });
        connect(&lower,&QPushButton::clicked,this,[this] { vary(-step.value()); });
        connect(&reroll,&QPushButton::clicked,this,[this] {
            if (inputs.customPassage()) inputs.randomizePassage(++seed);
            else if (original && original->passage) passage.randomize(++seed);
            else vary(0);
        });
        connect(&reset,&QPushButton::clicked,this,[this] { restore(); });
        connect(&watcher,&QFutureWatcherBase::finished,this,[this] {
            running = false;
            if (active.stop_requested()) { start(); return; }
            const auto result = watcher.result();
            if (!result) {
                if (last && original) display(*last, true);
                status.setText(uiText(result.error().message.toUtf8().constData()));
                return;
            }
            if (result.value().saved) inputs.configure(-1,result.value().saved);
            const bool initial = !original;
            if (initial) original = result.value();
            display(result.value(), initial);
        });
    }
    ~State() override { active.request_stop(); }
    void load(const ShapeEntry& entry) {
        current = entry;
        original.reset();
        last.reset();
        passage.hide();
        instruction.hide();
        plan.hide();
        local.hide();
        reroll.hide();
        reset.hide();
        inputs.configure(entry.preset);
        submit(baseRequest());
    }
    std::optional<BrushClipboard> selection() const {
        if (!place.isEnabled() || !last) return {};
        return last->shape;
    }
    QPushButton place{uiText("放置形态")};

  private:
    ShapeLibrary library_;
    ShapeEntry current;
    TerrainInputs inputs;
    PassageEditor passage{true};
    TerrainPlan plan{true};
    QWidget local;
    QSpinBox step;
    QPushButton raise{uiText("抬高")}, lower{uiText("压低")};
    QPushButton reroll{uiText("换个造型")}, reset{uiText("恢复原形")};
    QLabel preview, status;
    QLabel instruction{uiText("局部起伏 · 在俯视图点选白点，再抬高或压低。")};
    std::optional<ShapePreview> original, last;
    quint32 seed = QRandomGenerator::global()->generate();
    QFutureWatcher<Result<ShapePreview>> watcher;
    std::stop_source active;
    bool running{};
    std::optional<PreviewRequest> pending;

    PreviewRequest baseRequest() const { return {current.category, current.name, current.preset}; }
    void submit(PreviewRequest request) {
        active.request_stop();
        pending = std::move(request);
        place.setEnabled(false);
        local.setEnabled(false);
        plan.setEnabled(false);
        reroll.setEnabled(false);
        reset.setEnabled(false);
        preview.clear();
        status.setText(uiText("正在载入预览…"));
        start();
    }
    void start() {
        if (running || !pending) return;
        active = std::stop_source{};
        running = true;
        watcher.setFuture(QtConcurrent::run([library = library_, request = *pending, stop = active.get_token()] {
            PreviewCache cache(0);
            return preparePreview(library, request, cache, stop);
        }));
        pending.reset();
    }
    void display(const ShapePreview& result, bool initial) {
        last = result;
        const bool terrain = !result.surface.isEmpty();
        passage.setVisible(result.passage.has_value());
        if (result.passage && initial)
            passage.display(*ShapeLibrary::terrainSection(current.preset), *result.passage, true);
        instruction.setVisible(terrain);
        plan.setEnabled(true);
        plan.setVisible(terrain);
        plan.display(result.surface,result.localEdit);
        local.setVisible(terrain);
        local.setEnabled(true);
        reroll.setVisible(terrain || result.passage.has_value() || inputs.customPassage());
        reroll.setEnabled(true);
        reset.setVisible(terrain);
        reset.setEnabled(!initial);
        preview.setPixmap(QPixmap::fromImage(result.image).scaled(152,116,Qt::KeepAspectRatio,Qt::SmoothTransformation));
        status.setText(uiText("%1 块固体").arg(result.shape.previewKeys().size()));
        place.setEnabled(true);
    }
    void restore() {
        if (!original) return;
        active.request_stop();
        pending.reset();
        display(*original, true);
    }
    void vary(int delta) {
        if (!original || !last || (delta && !plan.point())) return;
        auto request = baseRequest();
        request.terrainTemplate = delta ? last->shape : original->shape;
        request.seed = ++seed;
        if (delta) request.point = plan.point();
        request.delta = delta;
        submit(request);
    }
};

QuickShapePanel::QuickShapePanel(const ShapeLibrary& library, QComboBox* combo,
                                 std::function<void(BrushClipboard)> place)
    : library_(library), combo_(combo), state_(new State(this, library)) {
    setObjectName("quickShapePanel");
    hide();
    connect(&state_->place, &QPushButton::clicked, this, [this,place] {
        if (auto shape = selection()) place(*shape);
    });
    reloadFavorites();
}

std::optional<BrushClipboard> QuickShapePanel::selection() const {
    return activeKey_.isEmpty() ? std::nullopt : state_->selection();
}

void QuickShapePanel::reloadFavorites() {
    const int previous = combo_->currentData().toInt();
    const auto key = combo_->currentData(Qt::UserRole+1).toString();
    QSignalBlocker block(combo_);
    while (combo_->count() && combo_->itemData(combo_->count()-1).toInt() == itemValue)
        combo_->removeItem(combo_->count()-1);
    entries_ = library_.quickEntries();
    // Preserve native row numbers for old tool preferences and freehand editing.
    auto* view = qobject_cast<QListView*>(combo_->view());
    auto* model = qobject_cast<QStandardItemModel*>(combo_->model());
    for (auto shape : {BrushPrimitive::Mountain,BrushPrimitive::Cliff}) {
        const int index = combo_->findData(int(shape));
        const bool pinned = std::any_of(entries_.begin(), entries_.end(), [shape](const auto& e) {
            return ShapeLibrary::nativePrimitive(e.preset) == shape;
        });
        if (index < 0) continue;
        if (view) view->setRowHidden(index,!pinned);
        if (model) model->item(index)->setEnabled(pinned);
    }
    for (const auto& entry : entries_) {
        if (ShapeLibrary::nativePrimitive(entry.preset)) continue;
        QString label = entry.name;
        if (entry.preset < 0) {
            for (const auto& category : library_.categories())
                if (category.id == entry.category) label += " · " + category.label;
        }
        combo_->addItem(label,itemValue);
        combo_->setItemData(combo_->count()-1,entry.key(),Qt::UserRole+1);
    }
    const int restore = previous == itemValue ? combo_->findData(key,Qt::UserRole+1) : combo_->currentIndex();
    if (restore >= 0 && (!model || model->item(restore)->isEnabled())) combo_->setCurrentIndex(restore);
    else if (previous == itemValue || restore >= 0) {
        activeKey_.clear();
        combo_->setCurrentIndex(-1);
        if (!combo_->isHidden()) block.unblock();
        combo_->setCurrentIndex(0);
    }
}

void QuickShapePanel::showCurrent(bool box) {
    const auto key = combo_->currentData(Qt::UserRole+1).toString();
    const bool visible = box && combo_->currentData().toInt() == itemValue && !key.isEmpty();
    setVisible(visible);
    if (!visible || key == activeKey_) return;
    for (const auto& entry : entries_)
        if (entry.key() == key) {
            activeKey_ = key;
            state_->load(entry);
            return;
        }
}

std::optional<BrushClipboard> chooseLibraryShape(QWidget* parent, const ShapeLibrary& library,
                                                 const std::function<Result<BrushClipboard>()>& capture) {
    QDialog dialog(parent);
    dialog.setWindowTitle(uiText("对象库"));
    auto* layout = new QVBoxLayout(&dialog);
    auto* row = new QHBoxLayout;
    layout->addLayout(row);
    auto* column = new QVBoxLayout;
    row->addLayout(column, 1);
    QComboBox category;
    category.setObjectName("browseShapeCategory");
    auto* filter = new QFormLayout;
    filter->addRow(uiText("分类"), &category);
    column->addLayout(filter);
    auto populate = [&](QComboBox& combo) {
        combo.clear();
        for (const auto& entry : library.categories()) combo.addItem(entry.label, entry.id);
    };
    populate(category);
    column->addWidget(new QLabel(uiText("勾选常用项，显示在右侧「对象」中")));
    QListWidget shapes;
    column->addWidget(&shapes);
    QLabel preview, status;
    preview.setObjectName("shapePreview");
    preview.setFixedSize(224, 192);
    preview.setAlignment(Qt::AlignCenter);
    row->addWidget(&preview);
    QStackedWidget pages;
    TerrainInputs parameters(&pages);
    layout->addWidget(&parameters);
    QWidget local;
    auto* panel = new QVBoxLayout(&local);
    panel->setContentsMargins(0, 0, 0, 0);
    QLabel instruction(uiText("局部起伏 · 在俯视图点选白点，再抬高或压低。"));
    panel->addWidget(&instruction);
    TerrainPlan plan;
    panel->addWidget(&plan, 1);
    auto* controls = new QHBoxLayout;
    QLabel position, stepLabel(uiText("步长"));
    position.setObjectName("terrainPosition");
    controls->addWidget(&position, 1);
    controls->addWidget(&stepLabel);
    QSpinBox step;
    step.setObjectName("terrainStep");
    step.setRange(1, 64);
    step.setValue(8);
    controls->addWidget(&step);
    QPushButton raise(uiText("抬高")), lower(uiText("压低")), reset(uiText("恢复原形"));
    raise.setObjectName("terrainRaise");
    lower.setObjectName("terrainLower");
    reset.setObjectName("terrainReset");
    for (auto* button : {&raise, &lower, &reset}) {
        button->setAutoDefault(false);
        controls->addWidget(button);
    }
    panel->addLayout(controls);
    pages.addWidget(&local);
    layout->addWidget(&pages, 1);
    pages.hide();
    PassageEditor passage;
    layout->addWidget(&passage, 1);
    passage.hide();
    plan.selectionChanged = [&] {
        const auto p = plan.point();
        raise.setEnabled(p.has_value());
        lower.setEnabled(p.has_value());
        position.setText(p ? QStringLiteral("X %1   Y %2   Z %3").arg((*p)[0], 0, 'g', 6)
                                 .arg((*p)[1], 0, 'g', 6).arg((*p)[2], 0, 'g', 6) : QString{});
    };
    status.setObjectName("shapePreviewStatus");
    status.setTextFormat(Qt::PlainText);
    status.setWordWrap(true);
    layout->addWidget(&status);
    QDialogButtonBox buttons(QDialogButtonBox::Cancel);
    buttons.button(QDialogButtonBox::Cancel)->setText(uiText("关闭"));
    auto* reroll = buttons.addButton(uiText("换个造型"), QDialogButtonBox::ActionRole);
    reroll->setObjectName("rerollLibraryShape");
    reroll->hide();
    auto* save = buttons.addButton(uiText("保存当前选区…"), QDialogButtonBox::ActionRole);
    save->setObjectName("saveLibrarySelection");
    save->setEnabled(bool(capture));
    save->setToolTip(uiText("先在地图中选中组成该形态的固体。"));
    auto* place = buttons.addButton(uiText("放置形态"), QDialogButtonBox::AcceptRole);
    place->setObjectName("placeLibraryShape");
    place->setDefault(true);
    layout->addWidget(&buttons);
    std::optional<BrushClipboard> selected;
    std::optional<ShapePreview> original;
    PassageProfile lastPassage{};
    quint32 seed = QRandomGenerator::global()->generate();
    // Only the active worker accesses this dialog's cache. Its inputs outlive a closed dialog.
    auto cache = std::make_shared<PreviewCache>(2 * 1024 * 1024);
    QFutureWatcher<Result<ShapePreview>> watcher;
    std::stop_source active;
    bool running = false, placeWhenReady = false;
    std::optional<PreviewRequest> pending;
    QObject connections;
    auto startPending = [&] {
        if (running || !pending) return;
        active = std::stop_source{};
        running = true;
        watcher.setFuture(QtConcurrent::run([library, request = *pending, cache, stop = active.get_token()] {
            return preparePreview(library, request, *cache, stop);
        }));
        pending.reset();
    };
    auto currentPreset = [&] {
        const auto* item = shapes.currentItem();
        const auto preset = item ? item->data(Qt::UserRole) : QVariant{};
        return preset.isValid() ? preset.toInt() : -1;
    };
    auto showPreview = [&](const ShapePreview& result, bool initial) {
        selected = result.shape;
        const bool terrain = !result.surface.isEmpty();
        const bool corridor = result.passage.has_value();
        const bool canReroll = terrain || corridor || parameters.customPassage();
        reroll->setVisible(canReroll);
        reroll->setEnabled(canReroll);
        reroll->setToolTip(corridor || parameters.customPassage() ? uiText("随机调整全部五处，保留入口和出口。")
                                    : uiText("从原形重新生成整片起伏，会替换当前调整。"));
        passage.setVisible(corridor);
        if (corridor) {
            lastPassage = *result.passage;
            if (initial) passage.display(*ShapeLibrary::terrainSection(currentPreset()), lastPassage, true);
        }
        pages.setVisible(terrain || parameters.hasCustom());
        local.setEnabled(true);
        plan.display(result.surface, result.localEdit);
        preview.setPixmap(QPixmap::fromImage(result.image));
        auto summary = uiText("%1 块固体").arg(selected->previewKeys().size());
        if (const auto section = ShapeLibrary::terrainSection(currentPreset())) {
            const auto size = selected->halfSize() * 2;
            summary += " · ";
            summary += isRiver(*section) ? uiText("沿 X 轴长 %1 单位，水体需另加").arg(qRound(size.x()))
                                         : uiText("同款沿 Y 轴每 %1 单位放一段").arg(qRound(size.y()));
        }
        status.setText(summary);
        layout->activate();
        shapes.scrollToItem(shapes.currentItem());
        place->setEnabled(true);
    };
    QObject::connect(&watcher, &QFutureWatcherBase::finished, &connections, [&] {
        running = false;
        if (active.stop_requested()) {
            startPending();
            return;
        }
        const auto result = watcher.result();
        if (!result) {
            status.setText(uiText(result.error().message.toUtf8().constData()));
            // A failed reroll leaves the last valid preview available.
            place->setEnabled(selected.has_value());
            reroll->setEnabled(original.has_value());
            local.setEnabled(true);
            if (original && original->passage)
                passage.display(*ShapeLibrary::terrainSection(currentPreset()), lastPassage, false);
            placeWhenReady = false;
            return;
        }
        if (result.value().saved) parameters.configure(-1,result.value().saved);
        const bool editing = original.has_value();
        if (!editing && (!result.value().surface.isEmpty() || result.value().passage)) original = result.value();
        showPreview(result.value(), !editing);
        reset.setEnabled(editing);
        if (placeWhenReady) dialog.accept();
    });
    auto refresh = [&] {
        active.request_stop();
        pending.reset();
        placeWhenReady = false;
        selected.reset();
        original.reset();
        pages.hide();
        passage.hide();
        reroll->hide();
        preview.clear();
        place->setEnabled(false);
        auto* item = shapes.currentItem();
        parameters.configure(currentPreset());
        if (!item) {
            status.setText(uiText("此分类还没有形态。"));
            return;
        }
        status.setText(uiText("正在载入预览…"));
        pending = PreviewRequest{category.currentData().toString(), item->text(), currentPreset()};
        startPending();
    };
    parameters.changed = [&](const TerrainSettings& settings) {
        active.request_stop();
        placeWhenReady = false;
        selected.reset();
        original.reset();
        place->setEnabled(false);
        reroll->setEnabled(false);
        local.setEnabled(false);
        preview.clear();
        status.setText(uiText("正在载入预览…"));
        pending = PreviewRequest{{}, {}, currentPreset()};
        pending->settings = settings;
        startPending();
    };
    auto vary = [&](int delta) {
        if (!original || running || (delta && !plan.point())) return;
        reroll->setEnabled(false);
        local.setEnabled(false);
        place->setEnabled(false);
        status.setText(uiText("正在载入预览…"));
        const int preset = currentPreset();
        if (delta)
            pending = PreviewRequest{{}, {}, preset, selected, 0, plan.point(), delta};
        else
            pending = PreviewRequest{{}, {}, preset, original->shape, ++seed};
        startPending();
    };
    passage.changed = [&](const PassageProfile& profile) {
        if (!original || !original->passage) return;
        // Coalesce rapid spin-box changes without ever placing a stale preview.
        active.request_stop();
        place->setEnabled(false);
        status.setText(uiText("正在载入预览…"));
        pending = PreviewRequest{{}, {}, currentPreset(), original->shape, 0, {}, 0, profile};
        startPending();
    };
    passage.restore = [&] {
        if (!original || !original->passage) return;
        active.request_stop();
        pending.reset();
        placeWhenReady = false;
        showPreview(*original, true);
    };
    QObject::connect(reroll, &QPushButton::clicked, &connections, [&] {
        if (parameters.customPassage()) parameters.randomizePassage(++seed);
        else if (original && original->passage) passage.randomize(++seed);
        else vary(0);
    });
    QObject::connect(&raise, &QPushButton::clicked, &connections, [&] { vary(step.value()); });
    QObject::connect(&lower, &QPushButton::clicked, &connections, [&] { vary(-step.value()); });
    QObject::connect(&reset, &QPushButton::clicked, &connections, [&] {
        if (!original || running) return;
        showPreview(*original, true);
        reset.setEnabled(false);
    });
    auto listCategory = [&](const QString& selectName = {}) {
        {
            const QSignalBlocker block(shapes);
            shapes.clear();
            const auto id = category.currentData().toString();
            if (id == "terrain") {
                const auto names = ShapeLibrary::terrainNames();
                for (int i = 0; i < names.size(); ++i) {
                    auto* item = new QListWidgetItem(uiText("%1（内置）").arg(names[i]), &shapes);
                    item->setData(Qt::UserRole, i);
                }
                shapes.setMinimumHeight(shapes.sizeHintForRow(0) * std::min(11,int(names.size())) + 2 * shapes.frameWidth());
            }
            int initialRow = 0;
            for (const auto& name : library.savedNames(id)) {
                if (name == selectName) initialRow = shapes.count();
                shapes.addItem(name);
            }
            const auto favorites = library.favorites();
            for (int i = 0; i < shapes.count(); ++i) {
                auto* item = shapes.item(i);
                const auto preset = item->data(Qt::UserRole);
                const ShapeEntry entry{preset.isValid() ? preset.toInt() : -1, id, item->text()};
                item->setData(Qt::UserRole+1, entry.key());
                item->setCheckState(favorites.contains(entry.key()) ? Qt::Checked : Qt::Unchecked);
            }
            shapes.setCurrentRow(initialRow);
        }
        refresh();
    };
    QObject::connect(&category, &QComboBox::currentIndexChanged, &connections, [&] { listCategory(); });
    QObject::connect(&shapes, &QListWidget::itemChanged, &connections, [&](QListWidgetItem* item) {
        const bool checked = item->checkState() == Qt::Checked;
        if (library.setFavorite(item->data(Qt::UserRole+1).toString(), checked)) return;
        const QSignalBlocker block(shapes);
        item->setCheckState(checked ? Qt::Unchecked : Qt::Checked);
        status.setText(uiText("无法保存常用对象，请检查对象库目录。"));
    });
    QObject::connect(&shapes, &QListWidget::currentRowChanged, &connections, refresh);
    QObject::connect(&shapes, &QListWidget::itemDoubleClicked, &connections, [&] {
        if (place->isEnabled()) dialog.accept();
        else placeWhenReady = running;
    });
    QObject::connect(save, &QPushButton::clicked, &dialog, [&] {
        placeWhenReady = false;
        const auto selection = capture();
        if (!selection) {
            status.setText(selection.error().message);
            return;
        }
        const auto detected = detectTerrain(selection.value());
        QDialog form(&dialog);
        form.setWindowTitle(uiText("保存当前选区…"));
        auto* fields = new QFormLayout(&form);
        QLineEdit name;
        name.setObjectName("shapeName");
        QComboBox destination;
        destination.setObjectName("saveShapeCategory");
        destination.setEditable(true);
        destination.setInsertPolicy(QComboBox::NoInsert);
        populate(destination);
        destination.setCurrentIndex(destination.findData(category.currentData()));
        fields->addRow(uiText("形态名称"), &name);
        fields->addRow(uiText("分类"), &destination);
        fields->addRow(new QLabel(uiText("选择已有分类，或输入新分类名称。")));
        QComboBox kind;
        kind.setObjectName("saveTerrainKind");
        kind.addItem(uiText("自动识别（%1）").arg(terrainKindName(detected)),int(detected));
        for (int i = int(TerrainKind::Object); i <= int(TerrainKind::Cave); ++i)
            kind.addItem(terrainKindName(TerrainKind(i)),i);
        fields->addRow(uiText("地形类型"),&kind);
        auto* help = new QLabel(uiText("选地形后可在右侧调参。普通对象保留原形。"));
        help->setWordWrap(true);
        fields->addRow(help);
        QLabel error;
        error.setTextFormat(Qt::PlainText);
        error.setWordWrap(true);
        fields->addRow(&error);
        error.hide();
        QDialogButtonBox actions(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
        actions.button(QDialogButtonBox::Save)->setText(uiText("保存"));
        actions.button(QDialogButtonBox::Cancel)->setText(uiText("取消"));
        fields->addRow(&actions);
        QString savedCategory;
        QObject::connect(&actions, &QDialogButtonBox::rejected, &form, &QDialog::reject);
        QObject::connect(&actions, &QDialogButtonBox::accepted, &form, [&] {
            const auto label = destination.currentText().trimmed();
            int index = destination.currentIndex();
            if (index < 0 || destination.itemText(index) != label)
                index = destination.findText(label, Qt::MatchFixedString);
            savedCategory = index < 0 ? "user-" + label : destination.itemData(index).toString();
            const auto result = library.saveFragment(name.text().trimmed(),selection.value(),savedCategory,
                                                     TerrainKind(kind.currentData().toInt()));
            if (result) form.accept();
            else {
                error.setText(result.error().message);
                error.show();
            }
        });
        if (form.exec() != QDialog::Accepted) return;
        const QSignalBlocker block(category);
        populate(category);
        category.setCurrentIndex(category.findData(savedCategory, Qt::UserRole, Qt::MatchFixedString));
        listCategory(name.text().trimmed());
    });
    QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    listCategory();
    const auto outcome = dialog.exec();
    active.request_stop();
    return outcome == QDialog::Accepted ? selected : std::nullopt;
}
} // namespace gams
