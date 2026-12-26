#include "ui_language.h"
#include "compile_options.h"
#include "compile_file_copies.h"
#include "compile_profiles.h"
#include "compiler_parameters.h"
#include "services/compiler/build.h"
#include "services/compiler/rad_arguments.h"
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <limits>
#include <QButtonGroup>
#include <QCheckBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QRadioButton>
#include <QStackedWidget>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QSignalBlocker>

namespace gams {
namespace {
const QList<QPair<QString, QStringList>> builtInProfiles{
    {"只看结构", {"off", "off"}}, {"快速检查", {"fast", "normal"}}, {"标准编译", {"normal", "normal"}}};

QString bounceDescription(const Result<QStringList>& args) {
    if (!args) return uiText("请检查 RAD 参数");
    std::optional<int> count;
    for (qsizetype i = 0; i < args.value().size(); ++i) {
        if (args.value()[i].compare("-bounce", Qt::CaseInsensitive) != 0) continue;
        bool ok = false;
        const int value = args.value().value(++i).toInt(&ok);
        if (!ok || value < 0 || (count && *count != value)) return uiText("请检查 -bounce 参数");
        count = value;
    }
    return count ? uiText("反射 %1 次").arg(*count) : uiText("反射次数由编译器决定");
}
}

std::optional<RecordedBuildQuality> RecordedBuildQuality::fromManifest(const QJsonObject& manifest) {
    const bool legacy = !manifest.contains("planned_stages");
    QJsonArray plan = manifest.value("planned_stages").toArray();
    if (legacy) {
        // Before optional stages, only a completed four-stage chain established the whole plan.
        if (manifest.value("status") != "succeeded")
            return {};
        for (const auto entry : manifest.value("stages").toArray()) {
            const auto row = entry.toObject();
            if (!row.value("completed").toBool())
                return {};
            plan.append(row.value("stage"));
        }
        if (plan.size() != 4)
            return {};
    }
    const bool hasVis = plan.contains("VIS");
    const bool hasRad = plan.contains("RAD");
    QJsonArray expected{"CSG", "BSP"};
    if (hasVis) expected.append("VIS");
    if (hasRad) expected.append("RAD");
    if (plan != expected && (legacy || plan != QJsonArray{"CSG", "BSP", "RAD", "VIS"}))
        return {};
    const auto options = manifest.value("options").toObject();
    auto name = manifest.value("editor_profile").toString();
    RecordedBuildQuality quality{"off", "off", name.isEmpty() ? QStringLiteral("自定义") : name};
    if (hasVis) {
        const auto full = options.value("full_vis");
        // Old full-chain builds predate fast VIS.
        const auto fast = legacy && !options.contains("fast_vis") ? QJsonValue(false) : options.value("fast_vis");
        if (!full.isBool() || !fast.isBool() || (fast.toBool() && full.toBool()))
            return {};
        quality.vis = full.toBool() ? "full" : fast.toBool() ? "fast" : "normal";
    }
    if (hasRad) {
        const auto extra = options.value("extra_rad");
        if (!extra.isBool())
            return {};
        quality.rad = extra.toBool() ? "extra" : "normal";
    }
    return quality;
}

QString CompileOptions::selectedProfileName(const QSettings& settings, const QString& visMode, const QString& radMode) {
    const auto name = settings.value("editor/build/qualityProfile").toString();
    if (name.isEmpty() || name == "自定义")
        return {};
    const QStringList current{visMode, radMode};
    for (const auto& [title, modes] : builtInProfiles)
        if (name == title)
            return modes == current ? name : QString();
    const auto saved = settings.value("editor/build/qualityProfiles").toMap();
    return saved.value(name).toStringList() == current ? name : QString();
}

QSize CompileOptions::sizeHint() const {
    // Let the command preview and editable paths share the available width.
    // Longer translated controls still determine the minimum size.
    auto size = QDialog::sizeHint();
    size.setWidth(qMin(size.width(), qMax(640, minimumSizeHint().width())));
    return size;
}

void CompileOptions::addBuildLimits(QComboBox& outputMode, QSpinBox& threads, QSpinBox& timeout) {
    auto* row = new QHBoxLayout;
    auto* output = new QComboBox;
    output->setObjectName("f9OutputMode");
    output->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    for (int i = 0; i < outputMode.count(); ++i) output->addItem(outputMode.itemText(i));
    output->setCurrentIndex(outputMode.currentIndex());
    row->addWidget(output, 1);
    auto addLimit = [&](QSpinBox& source, const QString& title, const char* id) {
        auto* label = new QLabel(title);
        auto* field = new QSpinBox;
        field->setObjectName(id);
        field->setRange(source.minimum(), source.maximum());
        field->setSpecialValueText(source.specialValueText());
        field->setSuffix(source.suffix());
        field->setValue(source.value());
        label->setBuddy(field);
        row->addWidget(label);
        row->addWidget(field);
        connect(this, &QDialog::accepted, this, [field, &source] { source.setValue(field->value()); });
    };
    addLimit(threads, uiText("线程数"), "f9Threads");
    addLimit(timeout, uiText("单阶段超时"), "f9Timeout");
    findChild<QFormLayout*>("expertCompileForm")->insertRow(1, uiText("输出类型"), row);
    connect(this, &QDialog::accepted, this, [output, &outputMode] {
        outputMode.setCurrentIndex(output->currentIndex());
    });
}

QString CompileOptions::seedDirectory() const { return seed->text().trimmed(); }

CompileOptions::CompileOptions(QSettings& settings, const QString& currentVis, const QString& currentRad,
                               QWidget* parent, const QString& historicalProfile, CompileAction action,
                               const QString& seedPath, std::function<bool(bool)> prepareBuild,
                               std::function<void()> configureTools,
                               std::function<ParameterSources()> parameterSources, bool offerTerrainLayers,
                               std::function<void()> editLights, std::function<QString()> lightFilePath) : QDialog(parent) {
    const bool history = !historicalProfile.isNull();
    const auto dialogTitle = history ? uiText("将历史设置用于下一次 F9") : uiText("运行地图 (Run Map)");
    setWindowTitle(dialogTitle);
    auto* layout = new QVBoxLayout(this);
    layout->setSpacing(4);
    auto* pages = new QStackedWidget;
    auto* normal = new QWidget;
    auto* stages = new QGridLayout(normal);
    stages->setContentsMargins(0, 0, 0, 0);
    auto* expert = new QWidget;
    auto* form = new QFormLayout(expert);
    form->setObjectName("expertCompileForm");
    form->setContentsMargins(0, 0, 0, 0);
    pages->addWidget(normal);
    pages->addWidget(expert);
    layout->addWidget(pages);
    csg.setObjectName("editorCsgMode");
    bsp.setObjectName("editorBspMode");
    for (auto* combo : {&csg, &bsp}) {
        combo->addItem(uiText("跳过"), "off");
        combo->addItem(uiText("正常"), "normal");
    }
    csg.addItem(uiText("仅更新实体"), "entities");
    auto loadMode = [&](QComboBox& combo, const QString& key) {
        const int index = combo.findData(settings.value(key, "normal"));
        combo.setCurrentIndex(index >= 0 ? index : combo.findData("normal"));
    };
    loadMode(csg, "editor/build/csgMode");
    loadMode(bsp, "editor/build/bspMode");
    auto* profiles = new QComboBox;
    profiles->setObjectName("compileProfiles");
    profiles->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    profiles->addItem(uiText("自定义"));
    profiles->setItemData(0, QStringLiteral("自定义"), profileKeyRole);
    for (const auto& [title, modes] : builtInProfiles) {
        profiles->addItem(uiText(title.toUtf8().constData()), modes);
        profiles->setItemData(profiles->count() - 1, title, profileKeyRole);
    }
    const int firstUserProfile = profiles->count();
    // A single settings value keeps names (including slashes) out of QSettings key paths.
    const auto saved = settings.value("editor/build/qualityProfiles").toMap();
    vis.setObjectName("editorVisMode");
    rad.setObjectName("editorRadMode");
    vis.addItem(uiText("正常"), "normal");
    vis.addItem(uiText("快速"), "fast");
    vis.addItem(uiText("完整"), "full");
    vis.addItem(uiText("跳过"), "off");
    rad.addItem(uiText("正常"), "normal");
    rad.addItem(uiText("额外采样"), "extra");
    rad.addItem(uiText("跳过"), "off");
    for (auto it = saved.cbegin(); it != saved.cend(); ++it) {
        const auto modes = it.value().toStringList();
        if (!it.key().trimmed().isEmpty() && profiles->findData(it.key(), profileKeyRole) < 0 && modes.size() == 2 &&
            vis.findData(modes[0]) >= 0 && rad.findData(modes[1]) >= 0)
            profiles->addItem(it.key(), modes);
    }
    vis.setCurrentIndex(qMax(0, vis.findData(currentVis)));
    rad.setCurrentIndex(qMax(0, rad.findData(currentRad)));
    const QString profile = historicalProfile.isNull() ? settings.value("editor/build/qualityProfile").toString()
                                                       : historicalProfile;
    int index = profiles->findData(profile, profileKeyRole);
    if (index < 0) {
        for (int i = firstUserProfile; i < profiles->count(); ++i)
            if (profiles->itemText(i) == profile) { index = i; break; }
    }
    if (index > 0 && profiles->itemData(index).toStringList() == QStringList{currentVis, currentRad})
        profiles->setCurrentIndex(index);
    auto* remove = new QPushButton(uiText("移除方案"));
    remove->setObjectName("removeCompileProfile");
    auto* profileRow = new QHBoxLayout;
    profileRow->addWidget(profiles, 1);
    auto* name = new QLineEdit;
    name->setObjectName("compileProfileName");
    name->setPlaceholderText(uiText("输入新方案名称"));
    auto* add = new QPushButton(uiText("添加方案"));
    add->setObjectName("addCompileProfile");
    add->setAutoDefault(false);
    profileRow->addWidget(name, 1);
    profileRow->addWidget(add);
    name->hide();
    add->hide();
    auto* edit = new QPushButton(uiText("编辑方案…"));
    edit->setObjectName("editCompileProfiles");
    edit->setAutoDefault(false);
    if (history) edit->hide();
    profileRow->addWidget(edit);
    profileRow->addWidget(remove);
    auto* saveAs = new QPushButton(uiText("保存当前组合"));
    saveAs->setObjectName("saveCompileProfileAs");
    saveAs->setAutoDefault(false);
    saveAs->setCheckable(true);
    profileRow->addWidget(saveAs);
    connect(saveAs, &QPushButton::toggled, this, [=](bool naming) {
        profiles->setVisible(!naming);
        edit->setVisible(!naming && !history);
        remove->setVisible(!naming && remove->isEnabled());
        name->setVisible(naming);
        add->setVisible(naming);
        saveAs->setText(naming ? uiText("取消") : uiText("保存当前组合"));
        if (naming) name->setFocus();
        else name->clear();
    });
    form->addRow(uiText("编译方案"), profileRow);
    const auto savedCommands = settings.value("editor/build/commandProfiles").toMap();
    for (int i = firstUserProfile; i < profiles->count(); ++i)
        profiles->setItemData(i, savedCommands.value(profiles->itemText(i)), Qt::UserRole + 1);
    const QList<QComboBox*> modes{&csg, &bsp, &vis, &rad};
    const QStringList names{"CSG", "BSP", "VIS", "LIGHT（RAD）"};
    const QStringList programs{"$csg_exe", "$bsp_exe", "$vis_exe", "$light_exe"};
    auto* commands = new QListWidget;
    commands->setObjectName("compileCommands");
    commands->setUniformItemSizes(true);
    commands->setFixedHeight(4 * (commands->fontMetrics().height() + 3) + 2 * commands->frameWidth());
    commands->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    commands->setTextElideMode(Qt::ElideRight);
    commands->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto* properties = new QGroupBox(uiText("编译/运行命令"));
    auto* details = new QVBoxLayout(properties);
    details->setSpacing(5);
    details->setAlignment(Qt::AlignTop);
    form->addRow(properties);
    auto* params = new QStackedWidget;
    auto* arguments = new QStackedWidget;
    auto* checks = new QStackedWidget;
    QList<QLineEdit*> outputs, argumentFields;
    QList<QComboBox*> outputModes;
    const auto savedArguments = settings.value("editor/build/stageArguments").toMap();
    const auto savedOutputs = settings.value("editor/build/expectedOutputs").toMap();
    const auto savedUpdated = settings.value("editor/build/requireUpdatedOutputs").toStringList();
    for (int stage = 0; stage < modes.size(); ++stage) {
        auto* extra = new QLineEdit(savedArguments.value(stageNames[stage]).toString());
        extra->setObjectName("stageArguments" + stageNames[stage]);
        extra->setToolTip(uiText("例如 -verbose，含空格的值用双引号括起"));
        arguments->addWidget(extra);
        argumentFields << extra;
        auto* field = new QLineEdit(savedOutputs.value(stageNames[stage]).toString());
        field->setObjectName("expectedOutput" + stageNames[stage]);
        field->setPlaceholderText(stage == int(Stage::CSG) ? "level.p0" : "level.bsp");
        field->setMinimumWidth(field->fontMetrics().horizontalAdvance("level.bsp") + 16);
        field->setToolTip(stage == int(Stage::CSG) ? uiText("例如 level.p0，留空跳过检查")
                                                  : uiText("例如 level.bsp，留空跳过检查"));
        auto* checkPage = new QWidget;
        auto* checkLayout = new QHBoxLayout(checkPage);
        checkLayout->setContentsMargins(0, 0, 0, 0);
        auto* mode = new QComboBox;
        mode->setObjectName("outputCheckMode" + stageNames[stage]);
        mode->addItems({uiText("文件存在"), uiText("本阶段新建或更新")});
        mode->setToolTip(uiText("本阶段新建或更新：阶段开始时没有该文件，或结束时文件内容已改变。"));
        mode->setCurrentIndex(savedUpdated.contains(stageNames[stage]) ? 1 : 0);
        outputModes.append(mode);
        checkLayout->addWidget(mode);
        checkLayout->addWidget(field, 1);
        checks->addWidget(checkPage);
        outputs.append(field);
        auto* item = new QListWidgetItem(names.at(stage), commands);
        item->setData(Qt::UserRole, stage);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        params->addWidget(modes[stage]);
    }
    auto* commandBar = new QHBoxLayout;
    auto* newCommand = new QPushButton(uiText("新建"));
    auto* newMenu = new QMenu(newCommand);
    newCommand->setObjectName("compileCommandNew");
    newCommand->setMenu(newMenu);
    auto* deleteCommand = new QPushButton(uiText("删除"));
    deleteCommand->setObjectName("compileCommandDelete");
    auto* up = new QPushButton(uiText("上移"));
    auto* down = new QPushButton(uiText("下移"));
    up->setObjectName("compileCommandUp");
    down->setObjectName("compileCommandDown");
    auto* stageLabel = new QLabel;
    commandBar->addWidget(stageLabel);
    commandBar->addWidget(params, 1);
    for (auto* button : {newCommand, deleteCommand, up, down}) {
        button->setAutoDefault(false);
        commandBar->addWidget(button);
    }
    details->addLayout(commandBar);
    details->addWidget(commands);
    params->setMaximumHeight(vis.sizeHint().height());
    arguments->setMaximumHeight(arguments->sizeHint().height());
    form->setFormAlignment(Qt::AlignTop);
    auto* guide = new CompilerParameters(arguments, modes);
    if (parameterSources) guide->setSources(parameterSources());
    auto* normalParameters = new QVBoxLayout;
    stages->addLayout(normalParameters, editLights ? 3 : 2, 0, 1, 2);
    normalParameters->addWidget(guide);
    auto* expertParameters = new QVBoxLayout;
    details->addLayout(expertParameters);
    auto syncParameters = [=] {
        const auto* item = commands->currentItem();
        std::optional<Stage> selected;
        if (pages->currentWidget() == expert && item)
            selected = Stage(item->data(Qt::UserRole).toInt());
        guide->setContext(selected);
    };
    checks->setMaximumHeight(checks->sizeHint().height());
    auto* outputRow = new QHBoxLayout;
    outputRow->addWidget(new QLabel(uiText("完成后检查文件")));
    outputRow->addWidget(checks, 1);
    auto* files = new QPushButton(uiText("文件…"));
    files->setObjectName("compileOutputFiles");
    files->setAutoDefault(false);
    auto* choices = new QMenu(files);
    for (const QString& pattern : QStringList{"$file.p0", "$file.prt", "$file.bsp", "$file.$ext"}) {
        auto* choice = choices->addAction(pattern);
        connect(choice, &QAction::triggered, this, [checks, outputs, pattern] {
            outputs[checks->currentIndex()]->setText(pattern);
        });
    }
    files->setMenu(choices);
    outputRow->addWidget(files);
    copyPlans = settings.value("editor/build/fileCopies").toMap();
    auto* copies = new QPushButton;
    copies->setObjectName("editStageFileCopies");
    copies->setAutoDefault(false);
    outputRow->addWidget(copies);
    details->addLayout(outputRow);
    auto syncCopies = [=, this] {
        const auto count = copyPlans.value(stageNames[checks->currentIndex()]).toList().size();
        copies->setText(count ? uiText("复制文件…（%1 条命令）").arg(count) : uiText("复制文件…"));
    };
    auto fieldValues = [](const QList<QLineEdit*>& fields) {
        QVariantMap result;
        for (int i = 0; i < fields.size(); ++i) {
            const auto value = fields[i]->text().trimmed();
            if (!value.isEmpty()) result.insert(stageNames[i], value);
        }
        return result;
    };
    auto updatedOutputs = [outputModes] {
        QStringList result;
        for (int i = 0; i < outputModes.size(); ++i)
            if (outputModes[i]->currentIndex() == 1) result.append(stageNames[i]);
        return result;
    };
    if (settings.value("editor/build/lightFirst", false).toBool())
        commands->insertItem(2, commands->takeItem(3));
    QMap<int, QAction*> insertStages;
    for (int row = 0; row < commands->count(); ++row) {
        auto* item = commands->item(row);
        const int stage = item->data(Qt::UserRole).toInt();
        auto* insert = newMenu->addAction(names[stage], this, [=] {
            item->setHidden(false);
            modes[stage]->setCurrentIndex(modes[stage]->findData("normal"));
            commands->setCurrentItem(item);
            argumentFields[stage]->setFocus();
        });
        insertStages.insert(stage, insert);
    }
    const auto deleted = settings.value("editor/build/removedCommands").toStringList();
    for (int row = 0; row < commands->count(); ++row) {
        auto* item = commands->item(row);
        const int stage = item->data(Qt::UserRole).toInt();
        item->setHidden(deleted.contains(stageNames[stage]) && modes[stage]->currentData() == "off");
    }
    auto selectVisible = [commands] {
        if (commands->currentItem() && !commands->currentItem()->isHidden()) return;
        for (int row = 0; row < commands->count(); ++row) {
            if (!commands->item(row)->isHidden()) {
                commands->setCurrentRow(row);
                return;
            }
        }
        commands->setCurrentRow(-1);
    };
    auto syncCommandButtons = [=](int row) {
        params->setEnabled(row >= 0);
        guide->setEnabled(row >= 0 || pages->currentWidget() == normal);
        checks->setEnabled(row >= 0);
        copies->setEnabled(row >= 0);
        files->setEnabled(row >= 0);
        deleteCommand->setEnabled(row >= 0);
        up->setEnabled(row == 3 && !commands->item(2)->isHidden());
        down->setEnabled(row == 2 && commands->count() == 4 && !commands->item(3)->isHidden());
    };
    connect(commands, &QListWidget::currentRowChanged, this, [=](int row) {
        syncCommandButtons(row);
        stageLabel->setText(uiText("阶段模式"));
        if (row >= 0) {
            const auto stage = commands->item(row)->data(Qt::UserRole).toInt();
            stageLabel->setText(stageNames[stage] + " · " + uiText("阶段模式"));
            params->setCurrentIndex(stage);
            syncParameters();
            checks->setCurrentIndex(stage);
            syncCopies();
        }
    });
    selectVisible();
    auto* summary = new QLabel;
    summary->setTextFormat(Qt::PlainText);
    summary->setWordWrap(true);
    summary->setObjectName("editorBuildPlan");
    auto stageBox = [&](QString title, QComboBox& mode, QStringList order, int row, int column) {
        auto* box = new QGroupBox(title);
        auto* choices = new QVBoxLayout(box);
        auto* group = new QButtonGroup(box);
        for (const auto& value : order) {
            const int index = mode.findData(value);
            auto* radio = new QRadioButton(mode.itemText(index));
            radio->setObjectName(mode.objectName() + "_" + value);
            choices->addWidget(radio);
            group->addButton(radio, index);
        }
        choices->addStretch();
        group->button(mode.currentIndex())->setChecked(true);
        connect(group, &QButtonGroup::idClicked, &mode, &QComboBox::setCurrentIndex);
        stages->addWidget(box, row, column);
        return group;
    };
    auto* gc = stageBox(uiText("运行 CSG"), csg, {"off", "normal", "entities"}, 0, 0);
    auto* gb = stageBox(uiText("运行 BSP"), bsp, {"off", "normal"}, 0, 1);
    auto* gv = stageBox(uiText("运行 VIS"), vis, {"off", "normal", "fast", "full"}, 1, 0);
    auto* gr = stageBox(uiText("运行 LIGHT（RAD）"), rad, {"off", "normal", "extra"}, 1, 1);
    auto* radBox = qobject_cast<QGroupBox*>(gr->parent());
    radBox->setObjectName("compileRadGroup");
    auto reloadBounces = [this, lightFilePath] {
        const auto path = lightFilePath ? lightFilePath() : QString{};
        savedBounces = !path.isEmpty() && QFile::exists(path) ? readRadBounces(path)
                                                              : Result<std::optional<int>>(std::nullopt);
    };
    reloadBounces();
    QPushButton* textureLightsButton = nullptr;
    if (editLights) {
        textureLightsButton = new QPushButton(uiText("纹理发光（RAD）…"));
        textureLightsButton->setObjectName("compileTextureLights");
        stages->addWidget(textureLightsButton, 2, 1);
    }
    auto* visible = new QCheckBox(uiText("仅编译可见对象"));
    visible->setObjectName("compileVisibleOnly");
    visible->setChecked(settings.value("editor/build/visibleOnly", false).toBool());
    auto* embed = new QCheckBox(uiText("自动嵌入纹理并打包地图资源"));
    embed->setToolTip(uiText("生成 package.zip，按游戏相对路径保存 BSP 和引用的声音、模型、精灵、天空贴图及所需 WAD。"));
    embed->setObjectName("embedMapTextures");
    embed->setChecked(settings.value("editor/build/embedTextures", true).toBool());
    auto* toggles = new QGridLayout;
    toggles->setVerticalSpacing(4);
    layout->addLayout(toggles);
    toggles->addWidget(embed, 0, 0);
    toggles->addWidget(visible, 0, 1);
    auto* seams = new QCheckBox(uiText("修复雕刻接缝（实验性）"));
    seams->setObjectName("repairCarvedSurfaces");
    seams->setChecked(settings.value("editor/build/repairCarvedSurfaces", false).toBool());
    seams->setToolTip(uiText("只修改编译副本，保留原始 BSP。校正雕刻面的共享顶点。配合兼容碰撞外壳完整编译时，遇到空间冲突、默认阈值下的雕刻小笔刷或剩余面偏差会尝试高精度复编。请检查切口、贴图和碰撞。"));
    auto* compatible = new QCheckBox(uiText("兼容碰撞外壳（CSG smallest）"));
    compatible->setObjectName("compatibleCarveHull");
    compatible->setToolTip(uiText("为 SDHLT 或 HLTools 添加 -cliptype smallest，减少雕刻笔刷缺少相邻面的警告。会改变整张地图的碰撞边界，请检查斜坡和窄道。已指定其他外壳参数时请在专家模式调整。"));
    toggles->addWidget(seams, 1, 0);
    toggles->addWidget(compatible, 1, 1);
    // Store the option in the normal CSG argument field. Profiles, history
    // replay and prerequisite checks all use this same command line.
    auto* csgArgs = argumentFields[int(Stage::CSG)];
    const QString hullFlag = "-cliptype smallest";
    connect(compatible, &QCheckBox::clicked, this, [=](bool checked) {
        const auto text = csgArgs->text().trimmed();
        if (checked)
            csgArgs->setText(text.isEmpty() ? hullFlag : hullFlag + " " + text);
        else if (text.startsWith(hullFlag, Qt::CaseInsensitive))
            csgArgs->setText(text.mid(hullFlag.size()).trimmed());
    });
    auto* playtest = new QCheckBox(uiText("编译成功后启动游戏测试"));
    playtest->setObjectName("playtestAfterBuild");
    playtest->setChecked(settings.value("editor/build/playtest", false).toBool());
    playtest->setToolTip(uiText("将本次 BSP 和所需资源复制到配置的 Mod 目录，然后启动游戏。"));
    toggles->addWidget(playtest, 2, 0);
    if (offerTerrainLayers && action == CompileAction::StartBuild) {
        layeredTerrain = new QCheckBox(uiText("生成的地形分层编译（VHLT）"));
        layeredTerrain->setObjectName("compileTerrainLayers");
        layeredTerrain->setToolTip(uiText("在编译副本中保留地形的世界底层，上部使用实心细节层。仅用于上部不承担封图的地面。"));
        toggles->addWidget(layeredTerrain, 3, 0, 1, 2);
    }
    auto* volume = new QDoubleSpinBox;
    volume->setObjectName("smallBrushVolume");
    volume->setDecimals(4);
    volume->setRange(0, std::numeric_limits<int>::max());
    volume->setValue(settings.value("editor/build/smallBrushVolume", defaultSmallBrushVolume).toDouble());
    auto* preflight = new QFormLayout;
    preflight->addRow(uiText("小笔刷警告阈值（立方单位）"), volume);
    toggles->addLayout(preflight, 2, 1);
    auto* seedBox = new QGroupBox(uiText("复用此前成功的编译目录"));
    auto* seedRow = new QHBoxLayout(seedBox);
    seed = new QLineEdit(seedPath);
    seed->setObjectName("compileSeedDirectory");
    seed->setPlaceholderText(uiText("选择含 manifest.json 的目录"));
    auto* browse = new QPushButton(uiText("浏览…"));
    seedRow->addWidget(seed, 1);
    seedRow->addWidget(browse);
    connect(browse, &QPushButton::clicked, this, [this] {
        const auto path = QFileDialog::getExistingDirectory(this, uiText("选择同一工程的编译结果"), seedDirectory());
        if (!path.isEmpty()) seed->setText(path);
    });
    layout->addWidget(seedBox);
    layout->addWidget(summary);
    const auto confirm = action == CompileAction::StartBuild ? QDialogButtonBox::Ok : QDialogButtonBox::Save;
    auto* buttons = new QDialogButtonBox(confirm | QDialogButtonBox::Cancel, this);
    connect(saveAs, &QPushButton::toggled, this, [=](bool naming) {
        buttons->button(confirm)->setDefault(!naming);
        add->setDefault(naming);
    });
    auto* switchMode = new QPushButton(uiText("专家模式(&E)…"));
    switchMode->setObjectName("compileModeSwitch");
    switchMode->setAutoDefault(false);
    auto showAdvanced = [=, this](bool advanced) {
        auto* position = advanced ? expertParameters : normalParameters;
        if (position->indexOf(guide) < 0) position->addWidget(guide);
        normal->setSizePolicy(advanced ? QSizePolicy::Ignored : QSizePolicy::Preferred,
                              advanced ? QSizePolicy::Ignored : QSizePolicy::Preferred);
        expert->setSizePolicy(advanced ? QSizePolicy::Preferred : QSizePolicy::Ignored,
                              advanced ? QSizePolicy::Preferred : QSizePolicy::Ignored);
        pages->setCurrentIndex(advanced ? 1 : 0);
        guide->setEnabled(!advanced || commands->currentRow() >= 0);
        saveAs->setChecked(false);
        syncParameters();
        switchMode->setText(advanced ? uiText("普通模式(&N)") : uiText("专家模式(&E)…"));
        setWindowTitle(advanced ? dialogTitle + uiText(" [专家]") : dialogTitle);
    };
    auto* footer = new QHBoxLayout;
    footer->addWidget(switchMode);
    if (configureTools) {
        auto* tools = new QPushButton(uiText("编译器设置…"));
        tools->setObjectName("runMapConfigureTools");
        tools->setAutoDefault(false);
        connect(tools, &QPushButton::clicked, this, [configureTools, syncParameters, parameterSources, guide] {
            configureTools();
            if (parameterSources) guide->setSources(parameterSources());
            syncParameters();
        });
        footer->addWidget(tools);
    }
    footer->addStretch();
    footer->addWidget(buttons);
    auto refresh = [=, this] {
        const bool entities = csg.currentData() == "entities";
        if (entities && bsp.currentData() != "off")
            bsp.setCurrentIndex(bsp.findData("off"));
        bsp.setEnabled(!entities);
        gb->button(bsp.findData("normal"))->setEnabled(!entities);
        for (auto [mode, group] : {std::pair{&csg, gc}, {&bsp, gb}, {&vis, gv}, {&rad, gr}})
            group->button(mode->currentIndex())->setChecked(true);
        QStringList stages;
        if (csg.currentData() != "off") stages << (entities ? uiText("CSG（仅实体）") : "CSG");
        if (bsp.currentData() != "off") stages << "BSP";
        QString error;
        QStringList customised;
        int copyCount = 0;
        for (int i = 0; i < commands->count(); ++i) {
            auto* item = commands->item(i);
            const int stage = item->data(Qt::UserRole).toInt();
            const bool run = modes[stage]->currentData() != "off";
            if (run) item->setHidden(false);
            insertStages[stage]->setEnabled(!run && (stage != int(Stage::BSP) || !entities));
            if (run) {
                const auto rows = stageFileCopies(copyPlans.value(stageNames[stage]).toList());
                const auto issue = fileCopyError(rows);
                if (!issue.isEmpty()) error = names[stage] + " · " + issue;
                for (const auto& copy : rows) if (copy.enabled) ++copyCount;
            }
            {
                const QSignalBlocker commandBlock(commands);
                item->setCheckState(run ? Qt::Checked : Qt::Unchecked);
                QStringList preview{programs[stage]};
                const auto mode = modes[stage]->currentData().toString();
                if (mode == "entities") preview << "-onlyents";
                if (mode == "fast") preview << "-fast";
                if (mode == "extra") preview << "-extra";
                const auto extra = stageOptionText(argumentFields[stage]->text());
                if (stage == int(Stage::RAD)) {
                    auto args = parseStageArguments(argumentFields[stage]->text(), Stage::RAD);
                    if (savedBounces && savedBounces.value() && args) {
                        args = withSavedRadBounces(args.value(), *savedBounces.value());
                        for (const auto& arg : args.value())
                            preview << (arg.isEmpty() || arg.contains(' ') ? '"' + arg + '"' : arg);
                    } else if (!extra.isEmpty()) preview << extra;
                    QString status;
                    if (!run) status = uiText("本次跳过");
                    else if (!savedBounces) status = uiText("无法读取 RAD 文件");
                    else status = bounceDescription(args);
                    radBox->setTitle(uiText("运行 LIGHT（RAD）") + " · " + status);
                } else if (!extra.isEmpty()) preview << extra;
                preview << stageMapOperand;
                if (mode == "full") preview << ("[" + modes[stage]->currentText() + "]");
                item->setText(preview.join(' '));
                item->setToolTip(item->text());
            }
            if (run && !validStageOutputPath(outputs[stage]->text()))
                error = names[stage] + uiText(" 的检查文件须填写构建目录内的相对文件名。");
            if (run && !argumentFields[stage]->text().trimmed().isEmpty()) {
                customised << names[stage];
                const auto parsed = parseStageArguments(argumentFields[stage]->text(), Stage(stage));
                if (!parsed) error = names[stage] + " · " + parsed.error().message;
            }
            if (run && stage >= 2) stages << (stage == 2 ? "VIS" : "RAD");
        }
        selectVisible();
        // Loading a profile blocks the individual argument and mode signals.
        guide->syncChecks();
        seams->setEnabled(!entities && bsp.currentData() != "off");
        const auto params = parseStageArguments(csgArgs->text(), Stage::CSG);
        const auto raw = csgArgs->text().trimmed();
        const bool prefix = raw.compare(hullFlag, Qt::CaseInsensitive) == 0 ||
                            raw.startsWith(hullFlag + " ", Qt::CaseInsensitive);
        const auto flags = params ? params.value() : QStringList{};
        const bool explicitHull = flags.contains("-cliptype", Qt::CaseInsensitive) ||
                                  flags.contains("-hullfile", Qt::CaseInsensitive) ||
                                  flags.contains("-noclip", Qt::CaseInsensitive);
        const auto family = parameterSources ? guide->csgFamily() : Family::SDHLT;
        bool selected = false;
        for (int i = 0; i + 1 < flags.size(); ++i)
            if (flags[i].compare("-cliptype", Qt::CaseInsensitive) == 0)
                selected = flags[i+1].compare("smallest", Qt::CaseInsensitive) == 0;
        compatible->setChecked(selected);
        compatible->setEnabled(csg.currentData() == "normal" && params && (!explicitHull || prefix) &&
                           (family == Family::SDHLT || family == Family::UnifiedHLTools));
        playtest->setEnabled(entities || bsp.currentData() != "off" || visMode() != "off" || radMode() != "off");
        if (layeredTerrain) layeredTerrain->setEnabled(csg.currentData() == "normal" && bsp.currentData() == "normal");
        syncCommandButtons(commands->currentRow());
        const bool needsSeed = entities || csg.currentData() == "off" ||
            (bsp.currentData() == "off" && (visMode() != "off" || radMode() != "off"));
        seedBox->setVisible(needsSeed && !stages.isEmpty());
        QString description = stages.isEmpty() ? uiText("请选择至少一个编译阶段。") : stages.join(" → ");
        if (!customised.isEmpty()) description += uiText("  ·  附加参数：") + customised.join("、");
        if (copyCount) description += uiText("  ·  复制 %1 个文件").arg(copyCount);
        summary->setText(error.isEmpty() ? description : error + uiText(" 请在专家模式中修改。"));
        summary->setVisible(pages->currentWidget() == normal || !error.isEmpty() || stages.isEmpty() || copyCount);
        buttons->button(confirm)->setEnabled(error.isEmpty() && !stages.isEmpty() &&
            (action != CompileAction::StartBuild || !needsSeed || !seedDirectory().isEmpty()));
        remove->setEnabled(profiles->currentIndex() >= firstUserProfile);
        remove->setVisible(!saveAs->isChecked() && remove->isEnabled());
        const auto candidate = name->text().trimmed();
        validProfilePlan = error.isEmpty() && !stages.isEmpty();
        add->setEnabled(validProfilePlan && !candidate.isEmpty() &&
                        profiles->findText(candidate) < 0 && profiles->findData(candidate, profileKeyRole) < 0);
    };
    showAdvanced(settings.value("editor/build/expertView", false).toBool());
    connect(switchMode, &QPushButton::clicked, this, [this, pages, showAdvanced, refresh, &settings] {
        const bool advanced = pages->currentIndex() == 0;
        showAdvanced(advanced);
        refresh();
        adjustSize();
        settings.setValue("editor/build/expertView", advanced);
    });
    if (textureLightsButton) {
        connect(textureLightsButton, &QPushButton::clicked, this, [editLights, reloadBounces, refresh] {
            editLights();
            reloadBounces();
            refresh();
        });
    }
    connect(commands, &QListWidget::itemChanged, this, [=](QListWidgetItem* item) {
        auto* mode = modes[item->data(Qt::UserRole).toInt()];
        if ((mode->currentData() != "off") != (item->checkState() == Qt::Checked))
            mode->setCurrentIndex(mode->findData(item->checkState() == Qt::Checked ? "normal" : "off"));
    });
    auto moveCommand = [commands, profiles, refresh](int direction) {
        const int row = commands->currentRow();
        if (row < 2 || row + direction < 2 || row + direction >= commands->count()) return;
        auto* item = commands->takeItem(row);
        commands->insertItem(row + direction, item);
        commands->setCurrentItem(item);
        profiles->setCurrentIndex(0);
        refresh();
    };
    connect(up, &QPushButton::clicked, this, [moveCommand] { moveCommand(-1); });
    connect(down, &QPushButton::clicked, this, [moveCommand] { moveCommand(1); });
    connect(deleteCommand, &QPushButton::clicked, this, [=] {
        auto* item = commands->currentItem();
        if (!item) return;
        const int stage = item->data(Qt::UserRole).toInt();
        item->setHidden(true);
        modes[stage]->setCurrentIndex(modes[stage]->findData("off"));
        profiles->setCurrentIndex(0);
        refresh();
    });
    connect(profiles, &QComboBox::currentIndexChanged, this, [=, this](int index) {
        if (index > 0) {
            const auto modes = profiles->itemData(index).toStringList();
            const QSignalBlocker blockVis(vis), blockRad(rad);
            vis.setCurrentIndex(vis.findData(modes[0]));
            rad.setCurrentIndex(rad.findData(modes[1]));
            const auto plan = profiles->itemData(index, Qt::UserRole + 1).toMap();
            if (!history && (index < firstUserProfile || !plan.isEmpty())) {
                const QSignalBlocker blockCsg(csg), blockBsp(bsp), blockVisible(visible), blockEmbed(embed), blockSeams(seams);
                auto select = [](QComboBox& box, const QVariant& value) {
                    const int at = box.findData(value);
                    box.setCurrentIndex(at < 0 ? box.findData("normal") : at);
                };
                select(csg, plan.value("csg", "normal"));
                select(bsp, plan.value("bsp", "normal"));
                visible->setChecked(plan.value("visibleOnly").toBool());
                embed->setChecked(plan.value("embedTextures", true).toBool());
                seams->setChecked(plan.value("repairCarvedSurfaces", false).toBool());
                const auto expected = plan.value("outputs").toMap();
                const auto updated = plan.value("requireUpdatedOutputs").toStringList();
                const auto extra = plan.value("arguments").toMap();
                copyPlans = plan.value("fileCopies").toMap();
                syncCopies();
                for (int i = 0; i < outputs.size(); ++i) {
                    const QSignalBlocker block(outputs[i]), blockArgs(argumentFields[i]), blockMode(outputModes[i]);
                    outputs[i]->setText(expected.value(stageNames[i]).toString());
                    outputModes[i]->setCurrentIndex(updated.contains(stageNames[i]) ? 1 : 0);
                    argumentFields[i]->setText(extra.value(stageNames[i]).toString());
                }
                if ((commands->item(2)->data(Qt::UserRole).toInt() == 3) != plan.value("lightFirst").toBool())
                    commands->insertItem(2, commands->takeItem(3));
                const auto removed = plan.value("removedCommands").toStringList();
                for (int row = 0; row < commands->count(); ++row) {
                    auto* item = commands->item(row);
                    item->setHidden(removed.contains(stageNames[item->data(Qt::UserRole).toInt()]));
                }
            }
        }
        refresh();
    });
    auto edited = [profiles, refresh] {
        profiles->setCurrentIndex(0);
        refresh();
    };
    connect(copies, &QPushButton::clicked, this, [=, this] {
        const int stage = checks->currentIndex();
        const auto name = stageNames[stage];
        const auto before = copyPlans.value(name).toList();
        const auto defaultSource = stage == int(Stage::CSG) && csg.currentData() != "entities" ? "$file.p0" : "$file.bsp";
        const auto rows = editStageFileCopies(this, Stage(stage), before, defaultSource);
        if (!rows || *rows == before) return;
        if (rows->isEmpty()) copyPlans.remove(name);
        else copyPlans.insert(name, *rows);
        syncCopies();
        edited();
    });
    for (auto* field : outputs) connect(field, &QLineEdit::textChanged, this, edited);
    for (auto* mode : outputModes) connect(mode, &QComboBox::currentIndexChanged, this, edited);
    for (auto* field : argumentFields) connect(field, &QLineEdit::textChanged, this, edited);
    connect(&vis, &QComboBox::currentIndexChanged, this, edited);
    connect(&rad, &QComboBox::currentIndexChanged, this, edited);
    connect(name, &QLineEdit::textChanged, this, refresh);
    auto removedCommands = [commands] {
        QStringList removed;
        for (int row = 0; row < commands->count(); ++row) {
            auto* item = commands->item(row);
            if (item->isHidden()) removed << stageNames[item->data(Qt::UserRole).toInt()];
        }
        return removed;
    };
    auto currentPlan = [=, this] {
        return QVariantMap{{"csg", csg.currentData()}, {"bsp", bsp.currentData()},
            {"outputs", fieldValues(outputs)}, {"arguments", fieldValues(argumentFields)},
            {"requireUpdatedOutputs", updatedOutputs()},
            {"fileCopies", copyPlans}, {"removedCommands", removedCommands()}, {"embedTextures", embed->isChecked()},
            {"repairCarvedSurfaces", seams->isChecked()},
            {"visibleOnly", visible->isChecked()}, {"lightFirst", commands->item(2)->data(Qt::UserRole).toInt() == 3}};
    };
    connect(edit, &QPushButton::clicked, this, [=, this] {
        editCompileProfiles(this, *profiles, firstUserProfile, {visMode(), radMode()}, currentPlan(), validProfilePlan);
    });
    connect(add, &QPushButton::clicked, this, [=, this] {
        profiles->addItem(name->text().trimmed(), QStringList{visMode(), radMode()});
        const int last = profiles->count() - 1;
        profiles->setItemData(last, currentPlan(), Qt::UserRole + 1);
        profiles->setCurrentIndex(last);
        saveAs->setChecked(false);
        name->clear();
    });
    connect(remove, &QPushButton::clicked, this, [profiles, refresh] {
        const int index = profiles->currentIndex();
        profiles->setCurrentIndex(0);
        profiles->removeItem(index);
        refresh();
    });
    connect(&csg, &QComboBox::currentIndexChanged, this, edited);
    connect(&bsp, &QComboBox::currentIndexChanged, this, edited);
    connect(visible, &QCheckBox::toggled, this, edited);
    connect(embed, &QCheckBox::toggled, this, edited);
    connect(seams, &QCheckBox::toggled, this, edited);
    connect(seed, &QLineEdit::textChanged, this, refresh);
    refresh();
    buttons->button(confirm)->setText(action == CompileAction::StartBuild ? uiText("开始编译") : uiText("保存选项"));
    buttons->button(QDialogButtonBox::Cancel)->setText(uiText("取消"));
    layout->addLayout(footer);
    buttons->button(confirm)->setDefault(true);
    connect(buttons, &QDialogButtonBox::accepted, this, [this, prepareBuild, playtest] {
        if (!prepareBuild || prepareBuild(playtest->isEnabled() && playtest->isChecked())) accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(this, &QDialog::accepted, this, [volume, &settings] {
        settings.setValue("editor/build/smallBrushVolume", volume->value());
    });
    connect(this, &QDialog::accepted, this, [this, profiles, firstUserProfile, visible, embed, seams, playtest, commands, fieldValues, outputs, updatedOutputs, argumentFields, removedCommands, &settings] {
        settings.setValue("editor/build/playtest", playtest->isChecked());
        settings.setValue("editor/build/embedTextures", embed->isChecked());
        settings.setValue("editor/build/repairCarvedSurfaces", seams->isChecked());
        settings.setValue("editor/build/expectedOutputs", fieldValues(outputs));
        settings.setValue("editor/build/requireUpdatedOutputs", updatedOutputs());
        settings.setValue("editor/build/stageArguments", fieldValues(argumentFields));
        settings.setValue("editor/build/fileCopies", copyPlans);
        settings.setValue("editor/build/removedCommands", removedCommands());
        settings.setValue("editor/build/lightFirst", commands->item(2)->data(Qt::UserRole).toInt() == 3);
        settings.setValue("editor/build/csgMode", csg.currentData());
        settings.setValue("editor/build/bspMode", bsp.currentData());
        settings.setValue("editor/build/visibleOnly", visible->isChecked());
        QVariantMap userProfiles, commandProfiles;
        for (int i = firstUserProfile; i < profiles->count(); ++i) {
            userProfiles.insert(profiles->itemText(i), profiles->itemData(i));
            const auto plan = profiles->itemData(i, Qt::UserRole + 1);
            if (plan.isValid()) commandProfiles.insert(profiles->itemText(i), plan);
        }
        settings.setValue("editor/build/commandProfiles", commandProfiles);
        settings.setValue("editor/build/qualityProfiles", userProfiles);
        const auto profileKey = profiles->currentData(profileKeyRole);
        settings.setValue("editor/build/qualityProfile", profileKey.isValid() ? profileKey : QVariant(profiles->currentText()));
    });
}
} // namespace gams
