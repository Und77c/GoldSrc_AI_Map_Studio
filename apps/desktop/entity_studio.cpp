#include "ui_language.h"
#include "entity_studio.h"
#include "sky_browser.h"
#include "qa_trace.h"
#include "backup_retention.h"
#include "game_fgd_profiles.h"
#include "fgd_class_field.h"
#include "user_preferences.h"
#include "explanation_view.h"
#include "inspector_view.h"
#include "core/map_core/source.h"
#include "map_review.h"
#include "repair_history_view.h"
#include "point_plan_view.h"
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QElapsedTimer>
#include <QPointer>
#include <QScopeGuard>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QMessageBox>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTreeWidgetItemIterator>
#include <algorithm>
#include <cmath>

namespace gams {
namespace {
void plain(QLabel& label) {
    label.setTextFormat(Qt::PlainText);
    label.setWordWrap(true);
}
} // namespace
EntityStudio::EntityStudio(QWidget* parent) : QWidget(parent) {
    setObjectName("mapStudio");
    auto* layout = new QVBoxLayout(this);
    auto* tools = new QHBoxLayout;
    layout->addLayout(tools);
    auto* open = new QPushButton(uiText("打开 MAP…"));
    auto* import = new QPushButton(uiText("导入 FGD…"));
    auto* diagnostics = new QPushButton(uiText("FGD 诊断…"));
    for (auto* button : {open, import, diagnostics})
        tools->addWidget(button);
    templates_.setObjectName("mapTemplate");
    capture_.setObjectName("mapCapture");
    tools->addStretch();
    auto* pointPlan = new QPushButton(uiText("点实体组合…"));
    pointPlan->setObjectName("mapPointPlan");
    auto* creationTools = new QHBoxLayout;
    layout->addLayout(creationTools);
    for (auto* button : {&templates_, &capture_, pointPlan})
        creationTools->addWidget(button);
    creationTools->addStretch();
    connect(pointPlan, &QPushButton::clicked, this, [this] {
        if (!draft_) {message_.setText(uiText("请先打开 MAP，再准备点实体组合。"));return;}
        PointPlanDialog dialog(*draft_, this, inspector::Inputs::capture(&fgd_, assetEvidence));
        if (dialog.exec() == QDialog::Accepted) {
            index_ = EntityIndex(*draft_, fgd_);
            QList<int> rows;
            for (int id : dialog.createdEntities) rows.append(draft_->rowOfEntity(id));
            rebuild(rows);
            message_.setText(uiText("已添加点实体组合。可一次撤销整批操作，或另存 MAP 副本。"));
        }
    });
    auto* history = new QHBoxLayout;
    layout->addLayout(history);
    for (auto* button : {&undo_, &redo_, &diff_, &saveCopy_})
        tools->addWidget(button);
    auto* inspectorButton = new QPushButton(uiText("检查所选实体…"));
    inspectorButton->setObjectName("mapInspector");
    history->addWidget(inspectorButton);
    connect(inspectorButton, &QPushButton::clicked, this, [this] {
        if (!draft_ || selected().isEmpty()) {
            message_.setText(uiText("请先打开 MAP 并选中要检查的实体。"));
            return;
        }
        QList<int> ids;
        for (int row : selected()) ids.append(draft_->entityIdAt(row));
        inspectEntities(ids);
    });
    auto* records = new QPushButton(uiText("修复记录…"));
    records->setObjectName("mapRepairHistory");
    history->addWidget(records);
    connect(records, &QPushButton::clicked, this, [this] {
        if (!draft_) {
            message_.setText(uiText("请先打开 MAP。"));
            return;
        }
        RepairHistoryDialog dialog(repairHistory_, *draft_, this);
        dialog.exec();
    });
    history->addStretch();
    undo_.setObjectName("mapUndo");
    redo_.setObjectName("mapRedo");
    diff_.setObjectName("mapDiff");
    saveCopy_.setObjectName("mapSaveCopy");
    connect(&undo_, &QPushButton::clicked, this, [this] { historyStep(false); });
    connect(&redo_, &QPushButton::clicked, this, [this] { historyStep(true); });
    connect(&diff_, &QPushButton::clicked, this, [this] { reviewMapCopy(); });
    connect(&saveCopy_, &QPushButton::clicked, this, [this] {
        const QFileInfo source(path_);
        QFileDialog picker(this, uiText("另存 MAP 副本"), source.absolutePath(), "GoldSrc MAP (*.map)");
        picker.setAcceptMode(QFileDialog::AcceptSave);
        picker.setOption(QFileDialog::DontConfirmOverwrite);
        picker.setDefaultSuffix("map");
        picker.selectFile(source.completeBaseName() + "-copy.map");
        if (picker.exec() && !picker.selectedFiles().isEmpty())
            reviewMapCopy(picker.selectedFiles().first());
    });
    for (auto* label : {&identity_, &message_, &hint_, &selectionLabel_, &schema_})
        plain(*label);
    layout->addWidget(&identity_);
    layout->addWidget(&schema_);
    auto* splitter = new QSplitter;
    layout->addWidget(splitter, 1);
    auto* left = new QWidget;
    auto* browser = new QVBoxLayout(left);
    search_.setPlaceholderText(uiText("搜索实体类、目标名称或实体编号"));
    search_.setClearButtonEnabled(true);
    search_.setObjectName("mapSearch");
    browser->addWidget(&search_);
    auto* filters = new QHBoxLayout;
    browser->addLayout(filters);
    kind_.addItem(uiText("所有类型"));
    kind_.addItem(uiText("世界实体"), "World");
    kind_.addItem(uiText("点实体"), "Point");
    kind_.addItem(uiText("固体实体"), "Solid");
    kind_.addItem(uiText("未知类型"), "Unknown");
    kind_.setObjectName("mapKind");
    userPreferences::remember(kind_, "editor/entities/kind", true);
    group_.setObjectName("mapGroup");
    userPreferences::remember(group_, "editor/entities/groupByClass");
    filters->addWidget(&kind_);
    filters->addWidget(&group_);
    tree_.setObjectName("mapEntityTree");
    tree_.setHeaderLabels({uiText("实体类"), uiText("目标名称"), uiText("实体编号")});
    tree_.setAlternatingRowColors(true);
    tree_.header()->setStretchLastSection(false);
    tree_.header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree_.header()->setSectionResizeMode(1, QHeaderView::Stretch);
    tree_.header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    tree_.setUniformRowHeights(true);
    tree_.setSelectionMode(QAbstractItemView::ExtendedSelection);
    browser->addWidget(&tree_);
    auto* edit = new QPushButton(uiText("实体属性…"));
    browser->addWidget(edit);
    splitter->addWidget(left);
    auto* right = new QWidget;
    panelHost_ = new QVBoxLayout(right);
    panel_ = new QWidget;
    panelHost_->addWidget(panel_);
    auto* form = new QVBoxLayout(panel_);
    form->addWidget(&selectionLabel_);
    table_.setObjectName("mapPairs");
    table_.setColumnCount(4);
    table_.setHorizontalHeaderLabels({uiText("字段"), uiText("值"), uiText("FGD 类型"), uiText("校验")});
    table_.setAlternatingRowColors(true);
    table_.horizontalHeader()->setStretchLastSection(true);
    table_.setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_.setSelectionBehavior(QAbstractItemView::SelectRows);
    table_.setSelectionMode(QAbstractItemView::SingleSelection);
    form->addWidget(&table_, 3);
    auto* fields = new QFormLayout;
    key_.setEditable(true);
    key_.lineEdit()->setMaxLength(int(maxMapBytes));
    value_.setMaxLength(int(maxMapBytes));
    key_.setInsertPolicy(QComboBox::NoInsert);
    key_.setObjectName("mapEditKey");
    value_.setObjectName("mapEditValue");
    fields->addRow(uiText("字段"), &key_);
    fields->addRow(uiText("值"), &value_);
    fields->addRow(&replaceMixed_);
    replaceMixed_.setObjectName("mapReplaceMixed");
    form->addLayout(fields);
    form->addWidget(&hint_);
    hint_.setObjectName("mapFieldHint");
    auto* actions = new QHBoxLayout;
    form->addLayout(actions);
    for (auto* btn : {&set_, &add_, &remove_})
        actions->addWidget(btn);
    set_.setObjectName("mapSet");
    add_.setObjectName("mapAdd");
    remove_.setObjectName("mapRemove");
    form->addWidget(new QLabel(uiText("引用关系")));
    links_.setObjectName("mapLinks");
    form->addWidget(&links_, 1);
    message_.setObjectName("mapFeedback");
    form->addWidget(&message_);
    splitter->addWidget(right);
    splitter->setStretchFactor(1, 2);
    connect(open, &QPushButton::clicked, this, [this] {
        if (chooseMaps) {
            chooseMaps();
            return;
        }
        QString filter;
        auto path = QFileDialog::getOpenFileName(this, uiText("打开地图"), mapOpenDirectory(path_), mapOpenFilters(), &filter);
        if (!path.isEmpty() && !openBspIfSelected(this, path) && openMap(path, filter))
            rememberOpenedMap(path,filter);
    });
    connect(import, &QPushButton::clicked, this, [this] {
        auto path = QFileDialog::getOpenFileName(this, uiText("导入 GoldSrc FGD"), {}, "GoldSrc FGD (*.fgd)");
        if (!path.isEmpty())
            importFgd(path);
    });
    connect(diagnostics, &QPushButton::clicked, this, [this] {
        QStringList lines = fgd_.diagnostics();
        if (draft_)
            for (const auto& d : draft_->document().diagnostics())
                lines << QString("%1 [%2, %3)").arg(d.code).arg(d.span.begin).arg(d.span.end);
        QMessageBox box(QMessageBox::Information, uiText("FGD 导入诊断"),
                        uiText("%1 条诊断").arg(lines.size()), QMessageBox::Ok, this);
        if (!lines.isEmpty())
            box.setDetailedText(lines.join('\n'));
        box.exec();
    });
    connect(&search_, &QLineEdit::textChanged, this, [this] { rebuild(selected()); });
    connect(&kind_, &QComboBox::currentIndexChanged, this, [this] { rebuild(selected()); });
    connect(&group_, &QCheckBox::toggled, this, [this] { rebuild(selected()); });
    connect(&tree_, &QTreeWidget::itemSelectionChanged, this, &EntityStudio::properties);
    connect(&tree_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item) {
        if (item->data(0, Qt::UserRole).isValid())
            popout();
    });
    connect(edit, &QPushButton::clicked, this, &EntityStudio::popout);
    connect(&table_, &QTableWidget::currentCellChanged, this, &EntityStudio::selectRow);
    connect(&key_, &QComboBox::currentTextChanged, this, &EntityStudio::updateHint);
    connect(&value_, &QLineEdit::textChanged, this, &EntityStudio::updateHint);
    connect(&value_, &QLineEdit::textEdited, this, [this] { replaceMixed_.setChecked(true); });
    connect(&set_, &QPushButton::clicked, this, [this] { apply(PairAction::Set); });
    connect(&add_, &QPushButton::clicked, this, [this] { apply(PairAction::Append); });
    connect(&remove_, &QPushButton::clicked, this, [this] { apply(PairAction::Remove); });
    connect(&templates_, &QPushButton::clicked, this, &EntityStudio::templateDialog);
    connect(&capture_, &QPushButton::clicked, this, &EntityStudio::captureTemplate);
    auto follow = [this](QListWidgetItem* item) {
        if (item && item->data(Qt::UserRole).isValid())
            navigate({item->data(Qt::UserRole).toInt(), item->data(Qt::UserRole + 1).toInt()});
    };
    connect(&links_, &QListWidget::itemClicked, this, follow);
    connect(&links_, &QListWidget::itemActivated, this, follow);
    connect(&table_, &QTableWidget::cellClicked, this, [this](int row, int column) {
        if (column != 0 || row < 0 || row >= rows_.size() || rows_[row].key != "target" || links_.count() != 1)
            return;
        auto* item = links_.item(0);
        if (item->data(Qt::UserRole).isValid())
            navigate({item->data(Qt::UserRole).toInt(), item->data(Qt::UserRole + 1).toInt()});
    });
    rebuild({});
}
void EntityStudio::feedback(const Error& err) { message_.setText(err.location + " — " + err.message); }
bool EntityStudio::allowDiscard(QWidget* promptParent) {
    return !draft_ || !draft_->dirty() ||
           QMessageBox::question(promptParent ? promptParent : this, uiText("放弃 MAP 草稿？"), uiText("放弃以下草稿中未保存的改动？\n") + path_ + "?",
                                 QMessageBox::Discard | QMessageBox::Cancel,
                                 QMessageBox::Cancel) == QMessageBox::Discard;
}
bool EntityStudio::takeOpeningScene(BrushScene& scene, BrushMeshCache& cache) {
    if (!openingScene_ || !openingScene_->built || !draft_ ||
        !openingScene_->cache.bytes.isSharedWith(draft_->document().originalBytes())) return false;
    scene = std::move(openingScene_->scene);
    cache = std::move(openingScene_->cache);
    openingScene_->built = false;
    return true;
}

bool EntityStudio::openMap(const QString& path, const QString& filter) {
#ifdef GAMS_QA_TRACE
    QaOperation trace(this,"open_map");
    trace.result = "cancelled";
#endif
    if (openingScene_) return false;
    QPointer<EntityStudio> self(this);
    PreparedMapScene pending, ready;
    // Only expose the worker result to refresh() after discard has been accepted.
    openingScene_ = &pending;
    const auto clear = qScopeGuard([self] { if (self) self->openingScene_ = nullptr; });
    const auto previous = draft_ ? draft_->documentId() : QUuid{};
    const auto revision = draft_ ? draft_->revision() : 0;
    openError_.clear();
    QElapsedTimer loadClock;
    loadClock.start();
    auto result = readEditorMap(path, filter, &ready);
    if (!self || (draft_ && (draft_->documentId() != previous || draft_->revision() != revision)))
        return false;
    const auto readUs = loadClock.nsecsElapsed()/1000;
    if (!result) {
#ifdef GAMS_QA_TRACE
        if (trace.session) trace.session->error(result.error().code);
        trace.result = "failed";
#endif
        openError_ = result.error().message;
        if (!openError_.isEmpty()) feedback(result.error());
        return false;
    }
    if (!allowDiscard())
        return false;
    openingScene_ = &ready;
    draft_.emplace(result.value().document, result.value().draftPath);
    importDirectory_ = result.value().imported;
    repairHistory_.clear();
    savedTemplates_.clear();
    path_ = path;
    index_ = EntityIndex(*draft_, fgd_);
    message_.clear();
    {
        QSignalBlocker a(search_), b(kind_);
        search_.clear();
        kind_.setCurrentIndex(userPreferences::index("editor/entities/kind", kind_.count(), 0));
    }
    const auto readyUs = loadClock.nsecsElapsed()/1000;
    rebuild({0});
#ifdef GAMS_QA_TRACE
    trace.result = "opened";
#endif
    if (qEnvironmentVariableIsSet("GAMS_LOAD_TRACE"))
        qInfo("load read_us=%lld index_us=%lld publish_us=%lld",readUs,readyUs-readUs,loadClock.nsecsElapsed()/1000-readyUs);
    return true;
}
void EntityStudio::adoptSavedMap() {
    if (!draft_) return;
    path_ = draft_->sourcePath();
    importDirectory_.reset();
}
void EntityStudio::refreshDraft() {
    if (!draft_) return;
    index_ = EntityIndex(*draft_, fgd_);
    rebuild(selected());
}
void EntityStudio::refreshTranslation(const QSet<int>& points, quint64 previous) {
    // Brush spans and existing point origins changed in place. The tree
    // and link row numbers survive, unless the FGD treats origin as a link.
    if (!draft_ || previous!=shownRevision_ || draft_->revision()<=previous || draft_->revisionReason()!="move_selection")
        return refreshDraft();
    for (int id : points) {
        if (draft_->rowOfEntity(id)<0 ||
            EntityIndex::role("origin",draft_->firstValue(id,"origin"),
                              fgd_.field(draft_->firstValue(id,"classname"),"origin"))!=EntityIndex::None)
            return refreshDraft();
    }
    publishDraft();
}
void EntityStudio::refreshPointOrigin(int id) {
    // The tree and its search filters depend on class, target name, kind
    // and identity. A coordinate-only move cannot change any of them.
    if (!draft_ || draft_->revision()!=shownRevision_+1 || draft_->rowOfEntity(id)<0 ||
        draft_->revisionReason()!="edit_fields" ||
        EntityIndex::role("origin",draft_->firstValue(id,"origin"),
                          fgd_.field(draft_->firstValue(id,"classname"),"origin"))!=EntityIndex::None) {
        refreshDraft();
        return;
    }
    publishDraft();
}
void EntityStudio::selectEntity(int id) {
    if (!draft_) return;
    search_.clear();
    kind_.setCurrentIndex(0);
    rebuild({draft_->rowOfEntity(id)});
}
void EntityStudio::historyStep(bool forward) {
    if (!draft_ || !(forward ? draft_->redo() : draft_->undo()))
        return;
    const auto keep = selected();
    index_ = EntityIndex(*draft_, fgd_);
    rebuild(keep);
    message_.setText(uiText("%1 · 草稿 r%2").arg(forward ? uiText("已重做") : uiText("已撤销")).arg(draft_->revision()));
}
Result<std::shared_ptr<PendingMapCopy>> EntityStudio::prepareMapCopy(const MapDraft& draft, quint64 revision,
                                                                    const QString& path, MapSaveMode mode) {
    const auto id = draft.documentId();
    const bool live = activeDraft() == &draft;
    QString chosen;
    for (;;) {
        auto result = PendingMapCopy::prepare(draft,revision,path,chosen,mode);
        if (result || (result.error().code!="copy.wad_exists" && result.error().code!="copy.wad_name"))
            return result;
        bool ok = false;
        const auto suggestion = chosen.isEmpty() ? QFileInfo(path).completeBaseName()+"_gams.wad" : chosen;
        const auto reason = result.error().code=="copy.wad_exists"
            ? uiText("已存在或已引用同名 WAD。") : uiText("请输入有效的 WAD 文件名，不要包含路径。");
        chosen = QInputDialog::getText(this,uiText("选择自定义纹理包名称"),
                  reason+"\n"+result.error().location+"\n"+
                  uiText("原文件将保留。请输入与地图保存在同一目录的新文件名。"),
                  QLineEdit::Normal,suggestion,&ok).trimmed();
        if (!ok) return Error{"copy.cancelled",uiText("已取消保存。"),path};
        if (!draft_ || draft_->documentId()!=id || (live && activeDraft()!=&draft))
            return Error{"copy.revision",uiText("当前文档已有改动，请重新检查副本。"),path};
    }
}

void EntityStudio::inspectEntities(QList<int> ids) {
    if (!draft_ || ids.isEmpty()) return;
    const auto keep = selected();
    const auto version = draft_->revision();
    const auto documentId = draft_->documentId();
    const auto inputs = inspector::Inputs::capture(&fgd_, assetEvidence);
    auto evidence = inspector::inspect(*draft_, ids, inputs);
    if (!evidence) { feedback(evidence.error()); return; }
    InspectorDialog dialog(evidence.value(), this, [&](InspectorDialog& inspectorDialog) {
        if (!draft_ || draft_->documentId() != documentId || draft_->revision() != version) {
            message_.setText(uiText("草稿已有改动，请重新打开检查窗口。"));
            inspectorDialog.reject();
            return;
        }
        ExplanationDialog explanation(*draft_, ids, evidence.value(), &inspectorDialog, inputs);
        if (explanation.exec() == QDialog::Accepted) {
            inspectorDialog.repairApplied = explanation.repairApplied;
            inspectorDialog.setProperty("repairRecord", explanation.property("repairRecord"));
            inspectorDialog.selectedEntity = explanation.selectedEntity;
            inspectorDialog.selectedPair = explanation.selectedPair;
            inspectorDialog.accept();
        }
    });
    if (dialog.exec() == QDialog::Accepted && draft_ && draft_->documentId() == documentId) {
        if (dialog.repairApplied) {
            repairHistory_.append(dialog.property("repairRecord").toJsonObject());
            index_ = EntityIndex(*draft_, fgd_);
            rebuild(keep);
            message_.setText(uiText("已将确认的修复应用到草稿，可撤销。重新打开检查窗口可查看当前版本。"));
            return;
        }
        if (draft_->revision() != version) return;
        const int entity = draft_->rowOfEntity(dialog.selectedEntity);
        if (entity >= 0)
            for (int row = 0; row < draft_->document().entities()[entity].pairs.size(); ++row)
                if (draft_->pairId(dialog.selectedEntity, row) == dialog.selectedPair) { navigate({entity, row}); break; }
    }
}
bool EntityStudio::reviewMapCopy(const QString& newPath) {
    if (!draft_)
        return false;
    const auto id = draft_->documentId();
    const auto revision = draft_->revision();
    const auto disk = inspectDiskSource(draft_->sourcePath());
    MapReview review(*draft_, disk, newPath, this);
    if (review.exec() != QDialog::Accepted || newPath.isEmpty() || !disk)
        return false;
    if (!draft_ || draft_->documentId() != id) {
        message_.setText(uiText("当前文档已有改动，请重新检查副本。"));
        return false;
    }
    auto staged = prepareMapCopy(*draft_, revision, newPath);
    if (!staged) {
        if (staged.error().code!="copy.cancelled") feedback(staged.error());
        return false;
    }
    auto saved = staged.value()->publish(*draft_, disk.value().fingerprint, backupOnSave);
    if (!saved) {
        feedback(saved.error());
        return false;
    }
    inheritSkyDirectory(draft_->document(), path_, draft_->lastCopy());
    refreshDraft();
    const auto& backup = staged.value()->wadBackup();
    message_.setText(backup.isEmpty() ? uiText("已保存 r%1 · %2").arg(draft_->savedRevision()).arg(draft_->lastCopy())
                                      : uiText("已合并纹理，原包备份在 %1").arg(backup));
    const auto warning = maintainBackups(*staged.value());
    if (!warning.isEmpty()) message_.setText(warning+" · "+message_.text());
    return true;
}
bool EntityStudio::importFgd(const QString& path) {
    return importFgds({path});
}
bool EntityStudio::importFgds(const QStringList& paths) {
    return importFgds(paths, compilerFgds_);
}
bool EntityStudio::importFgds(const QStringList& paths, const QStringList& compilerFgds) {
    QStringList files = paths;
    QMap<QString, QString> captionFiles;
    if (paths.contains(csFgdChinese)) {
        for (const auto& path : compilerFgds) {
            const auto file = QFileInfo(path);
            const auto name = file.fileName().toLower();
            if (name == "zhlt.fgd" || name == "sdhlt.fgd")
                captionFiles.insert(path, ":/fgd-locales/" + file.completeBaseName().toLower() + ".zh-CN.fgd");
        }
    }
    auto result = FgdCatalog::readFiles(files, captionFiles);
    if (!result) {
        feedback(result.error());
        return false;
    }
    std::optional<Error> compilerError;
    for (const auto& companion : compilerFgds) {
        if (std::any_of(files.cbegin(), files.cend(), [&](const QString& path) {
                return QFileInfo(path) == QFileInfo(companion);
            })) continue;
        auto merged = FgdCatalog::readFiles(files + QStringList{companion}, captionFiles);
        if (merged) {
            files << companion;
            result = std::move(merged);
        } else {
            compilerError = merged.error();
        }
    }
    fgd_ = result.value();
    fgdPaths_ = files;
    gameFgds_ = paths;
    compilerFgds_ = compilerFgds;
    if (fgdChanged) fgdChanged();
    if (compilerError) feedback(*compilerError);
    else message_.clear();
    if (files.isEmpty()) schema_.clear();
    if (draft_)
        index_ = EntityIndex(*draft_, fgd_);
    rebuild(selected());
    return true;
}
QList<int> EntityStudio::selected() const {
    QList<int> ids;
    for (auto* item : tree_.selectedItems()) {
        const auto id = item->data(0, Qt::UserRole);
        if (id.isValid())
            ids << id.toInt();
    }
    std::sort(ids.begin(), ids.end());
    return ids;
}
void EntityStudio::rebuild(const QList<int>& retain) {
    QSignalBlocker blocker(tree_);
    tree_.clear();
    QHash<QString, QTreeWidgetItem*> groups;
    const QSet<int> wanted(retain.cbegin(), retain.cend());
    const auto query = search_.text().trimmed();
    auto* first = static_cast<QTreeWidgetItem*>(nullptr);
    for (int id = 0; id < index_.entities.size(); ++id) {
        const auto& e = index_.entities[id];
        const auto number = QString::number(draft_->entityIdAt(id));
        if ((kind_.currentIndex() && e.kind != kind_.currentData().toString()) ||
            (!e.classname.contains(query, Qt::CaseInsensitive) &&
             !e.targetname.contains(query, Qt::CaseInsensitive) && !number.contains(query) &&
             query != "#" + number))
            continue;
        auto* parent = tree_.invisibleRootItem();
        if (group_.isChecked()) {
            auto& group = groups[e.classname];
            if (!group) {
                group = new QTreeWidgetItem(parent, {e.classname.isEmpty() ? uiText("（未命名）") : e.classname});
                group->setFlags(group->flags() & ~Qt::ItemIsSelectable);
            }
            parent = group;
        }
        auto* item = new QTreeWidgetItem(parent, {e.classname, e.targetname, number});
        item->setData(0, Qt::UserRole, id);
        if (!first)
            first = item;
        if (wanted.contains(id))
            item->setSelected(true);
    }
    if (group_.isChecked())
        tree_.expandAll();
    if (tree_.selectedItems().isEmpty() && first)
        first->setSelected(true);
    publishDraft();
}
void EntityStudio::publishDraft() {
    undo_.setEnabled(draft_ && draft_->canUndo());
    redo_.setEnabled(draft_ && draft_->canRedo());
    diff_.setEnabled(draft_.has_value());
    saveCopy_.setEnabled(draft_.has_value());
    templates_.setEnabled(draft_ && draft_->document().region() != MapRegion::Damaged);
    properties();
    if (documentChanged) documentChanged();
}
void EntityStudio::refreshLanguageLabels() {
    if (!fgdPaths_.isEmpty())
        schema_.setText(uiText("%1 · %2 个实体类 · %3 条诊断")
                            .arg(fgdPaths_.join(", ")).arg(fgd_.classes().size()).arg(fgd_.diagnostics().size()));
    if (draft_) {
        identity_.setText(uiText("%1 · %2 个实体 · 草稿 r%3 · %4 · 源文件 SHA256 %5")
                              .arg(path_)
                              .arg(index_.entities.size())
                              .arg(draft_->revision())
                              .arg(draft_->dirty() ? uiText("有未保存的改动") : uiText("无未保存的改动"))
                              .arg(draft_->original().sha256()));
        if (!draft_->lastCopy().isEmpty())
            identity_.setText(
                identity_.text() +
                uiText("\n最近保存的副本 · r%1 · %2").arg(draft_->savedRevision()).arg(draft_->lastCopy()));
    }
    bool safe = draft_ && !selection_.isEmpty();
    for (const auto id : selection_) safe = safe && draft_->editable(draft_->entityIdAt(id));
    const auto selectedLabel = selection_.size() == 1 ? QString("#%1 · %2")
                                                            .arg(draft_->entityIdAt(selection_.first()))
                                                            .arg(index_.entities[selection_.first()].classname)
                                                      : uiText("已选中 %1 个实体").arg(selection_.size());
    selectionLabel_.setText(selectedLabel + (safe || selection_.isEmpty() ? "" : uiText(" · 选区只读")));
}
void EntityStudio::properties() {
    QSignalBlocker block(table_), keyBlock(key_);
    selection_ = selected();
    shownRevision_ = draft_ ? draft_->revision() : 0;
    rows_.clear();
    table_.setRowCount(0);
    key_.clear();
    QMap<QPair<QString, int>, int> positions;
    QSet<QString> suggested;
    bool safe = !selection_.empty();
    for (int id : selection_) {
        safe &= draft_->editable(draft_->entityIdAt(id));
        const auto& cls = index_.entities[id].classname;
        auto def = fgd_.classes().constFind(cls.toLower());
        if (def != fgd_.classes().cend())
            for (const auto& field : def->fields)
                suggested.insert(field.key);
        QHash<QString, int> occurrences;
        const auto& pairs = draft_->document().entities()[id].pairs;
        for (int i = 0; i < pairs.size(); ++i) {
            const auto key = draft_->display(pairs[i].key), value = draft_->display(pairs[i].value);
            const auto slot = qMakePair(key, ++occurrences[key]);
            if (!positions.contains(slot)) {
                positions.insert(slot, int(rows_.size()));
                rows_.append({key, value, {}, false});
            }
            auto& row = rows_[positions.value(slot)];
            row.mixed |= value != row.value;
            row.fields.append({id, i});
        }
    }
    suggested.unite({"origin", "target", "targetname", "classname"});
    QStringList choices(suggested.begin(), suggested.end());
    choices.sort();
    key_.addItems(choices);
    table_.setRowCount(int(rows_.size()));
    for (int i = 0; i < rows_.size(); ++i) {
        const auto& r = rows_[i];
        QSet<QString> types, hints;
        for (auto loc : r.fields) {
            auto* f = fgd_.field(index_.entities[loc.entity].classname, r.key);
            types.insert(f && !f->ambiguous ? f->type : uiText("原始字段"));
            const auto value = draft_->display(draft_->document().entities()[loc.entity].pairs[loc.row].value);
            if (f)
                hints.insert(f->hint(value));
            else if (r.key == "origin") {
                FgdField origin;
                origin.key = "origin";
                hints.insert(origin.hint(value));
            }
        }
        hints.remove("");
        if (r.fields.size() != selection_.size())
            hints.insert(uiText("%1 个实体缺少此字段").arg(selection_.size() - r.fields.size()));
        const QStringList cells{r.key, r.mixed ? uiText("（多个值）") : r.value,
                                QStringList(types.values()).join(", "),
                                QStringList(hints.values()).join(" | ")};
        for (int col = 0; col < cells.size(); ++col)
            table_.setItem(i, col, new QTableWidgetItem(cells[col]));
    }
    refreshLanguageLabels();
    add_.setEnabled(safe);
    capture_.setEnabled(selection_.size() == 1 && safe && index_.entities[selection_.first()].kind == "Point" &&
                        draft_->document().entities()[selection_.first()].region == MapRegion::Known);
    if (!rows_.isEmpty())
        table_.setCurrentCell(0, 0);
    selectRow();
}
void EntityStudio::selectRow() {
    const int i = table_.currentRow();
    const bool valid = i >= 0 && i < rows_.size();
    bool all = valid && rows_[i].fields.size() == selection_.size() && add_.isEnabled();
    set_.setEnabled(all);
    remove_.setEnabled(all);
    key_.setEditText(valid ? rows_[i].key : "");
    value_.setText(valid && !rows_[i].mixed ? rows_[i].value : QString());
    value_.setPlaceholderText(valid && rows_[i].mixed ? uiText("所选实体的值不同，输入新值可覆盖") : "");
    replaceMixed_.setVisible(valid && rows_[i].mixed);
    replaceMixed_.setChecked(false);
    updateHint();
    showLinks();
}
void EntityStudio::updateHint() {
    QStringList lines;
    QSet<QString> classes;
    for (int id : selection_)
        classes.insert(index_.entities[id].classname);
    for (const auto& classname : classes) {
        const auto* f = fgd_.field(classname, key_.currentText());
        if (!f)
            continue;
        const auto note = f->description();
        const auto warning = f->hint(value_.text());
        lines << classname + " · " + f->type + (note.isEmpty() ? "" : " · " + note) +
                     (warning.isEmpty() ? "" : " · " + warning);
    }
    hint_.setText(lines.join('\n'));
}
void EntityStudio::showLinks() {
    links_.clear();
    const int i = table_.currentRow();
    if (selection_.size() != 1 || i < 0 || i >= rows_.size())
        return;
    const auto& r = rows_[i];
    const auto role =
        EntityIndex::role(r.key, r.value, fgd_.field(index_.entities[selection_.first()].classname, r.key));
    if (role == EntityIndex::None)
        return;
    if (role == EntityIndex::Reference && r.value.startsWith('!')) {
        links_.addItem(uiText("运行时目标"));
        return;
    }
    const auto locations =
        role == EntityIndex::Reference ? index_.definitions.value(r.value) : index_.references.value(r.value);
    if (locations.isEmpty())
        links_.addItem(role == EntityIndex::Reference ? uiText("找不到匹配的目标名称") : uiText("没有静态引用"));
    for (const auto& loc : locations) {
        auto* item = new QListWidgetItem(uiText("#%1 · %2 · 第 %3 行")
                                             .arg(draft_->entityIdAt(loc.entity))
                                             .arg(index_.entities[loc.entity].classname)
                                             .arg(loc.row + 1),
                                         &links_);
        item->setData(Qt::UserRole, loc.entity);
        item->setData(Qt::UserRole + 1, loc.row);
    }
}
void EntityStudio::navigate(FieldLocation loc) {
    {
        QSignalBlocker a(search_), b(kind_);
        search_.clear();
        kind_.setCurrentIndex(0);
    }
    rebuild({loc.entity});
    if (!tree_.selectedItems().empty())
        tree_.scrollToItem(tree_.selectedItems().first());
    table_.setCurrentCell(loc.row, 0);
}
void EntityStudio::apply(PairAction action) {
    if (!draft_ || selection_.empty())
        return;
    const int i = table_.currentRow();
    QList<PairEdit> edits;
    if (action == PairAction::Append) {
        for (int id : selection_)
            edits.append({action, draft_->entityIdAt(id), 0, key_.currentText(), value_.text()});
    } else {
        if (i < 0 || i >= rows_.size() || rows_[i].fields.size() != selection_.size())
            return;
        for (const auto loc : rows_[i].fields) {
            const auto& p = draft_->document().entities()[loc.entity].pairs[loc.row];
            const auto value =
                rows_[i].mixed && !replaceMixed_.isChecked() ? draft_->display(p.value) : value_.text();
            const int id = draft_->entityIdAt(loc.entity);
            edits.append({action, id, draft_->pairId(id, loc.row), key_.currentText(), value});
        }
    }
    auto result = draft_->apply(shownRevision_, edits);
    if (!result) {
        feedback(result.error());
        return;
    }
    message_.setText(
        result.value()
            ? uiText("已更新 %1 个实体 · 草稿 r%2").arg(edits.size()).arg(draft_->revision())
            : uiText("没有改动"));
    index_ = EntityIndex(*draft_, fgd_);
    const auto keep = selection_;
    rebuild(keep);
    if (table_.rowCount())
        table_.setCurrentCell(std::clamp(i, 0, table_.rowCount() - 1), 0);
}
void EntityStudio::popout() {
    if (selection_.empty())
        return;
    QDialog dialog(this);
    dialog.setWindowTitle(uiText("实体属性"));
    dialog.resize(760, 560);
    QVBoxLayout layout(&dialog);
    layout.addWidget(panel_);
    QDialogButtonBox buttons(QDialogButtonBox::Close);
    buttons.button(QDialogButtonBox::Close)->setText(uiText("关闭"));
    layout.addWidget(&buttons);
    connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    dialog.exec();
    panelHost_->addWidget(panel_);
    panel_->show();
}
void EntityStudio::captureTemplate() {
    if (!capture_.isEnabled() || selection_.size() != 1)
        return;
    const int id = selection_.first();
    bool ok = false;
    const auto name = QInputDialog::getText(this, uiText("保存点实体模板"), uiText("模板名称"), QLineEdit::Normal,
                                            index_.entities[id].classname, &ok)
                          .trimmed();
    if (!ok || name.isEmpty())
        return;
    if (savedTemplates_.contains(name)) {
        message_.setText(uiText("这个模板名称已被使用。"));
        return;
    }
    TemplateFields fields;
    for (const auto& pair : draft_->document().entities()[id].pairs)
        fields.append({draft_->display(pair.key), draft_->display(pair.value)});
    savedTemplates_.insert(name, fields);
    message_.setText(uiText("已保存点实体模板：") + name);
}
void EntityStudio::templateDialog() {
    if (!draft_)
        return;
    QDialog dialog(this);
    dialog.setWindowTitle(uiText("用模板创建点实体"));
    QFormLayout form(&dialog);
    QComboBox cls;
    QStringList classes{"info_target", "light", "info_player_start"};
    for (const auto& def : fgd_.classes())
        if (def.kind == "pointclass")
            classes << def.name;
    classes.removeDuplicates();
    classes.sort();
    for (auto it = savedTemplates_.cbegin(); it != savedTemplates_.cend(); ++it) {
        cls.addItem(uiText("模板 · ") + it.key(), it.key());
        for (const auto& [key, value] : it.value()) {
            if (key.compare("classname", Qt::CaseInsensitive) != 0) continue;
            cls.setItemData(cls.count() - 1, value, fgdClassNameRole);
            break;
        }
    }
    for (const auto& classname : classes) {
        auto def = fgd_.classes().constFind(classname.toLower());
        if (def == fgd_.classes().cend() || def->kind == "pointclass")
            cls.addItem(classname);
    }
    cls.setObjectName("templateClass");
    auto explicitFields = [&]() -> TemplateFields {
        return cls.currentData().isValid() ? savedTemplates_.value(cls.currentData().toString())
                                           : TemplateFields{{"classname", cls.currentText()}};
    };
    QLabel preview;
    preview.setObjectName("templatePreview");
    plain(preview);
    auto showPreview = [&] {
        const auto pairs = explicitFields();
        QStringList lines;
        for (const auto& [k, v] : pairs)
            lines << k + " = " + v;
        preview.setText(lines.join('\n'));
    };
    connect(&cls, &QComboBox::currentIndexChanged, &dialog, showPreview);
    showPreview();
    QLineEdit origin, name, target;
    form.addRow(uiText("模板或实体类"), fgdClassField(cls, fgd_));
    form.addRow(uiText("将写入的字段"), &preview);
    form.addRow(uiText("位置（origin）"), &origin);
    form.addRow(uiText("目标名称（targetname）"), &name);
    form.addRow(uiText("目标（target）"), &target);
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons.button(QDialogButtonBox::Ok)->setText(uiText("创建"));
    buttons.button(QDialogButtonBox::Cancel)->setText(uiText("取消"));
    form.addRow(&buttons);
    connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (!dialog.exec())
        return;
    auto fields = explicitFields();
    auto overrideValue = [&](QString key, const QString& value) {
        if (value.isEmpty())
            return;
        for (auto& field : fields)
            if (field.first == key) {
                field.second = value;
                return;
            }
        fields.append({key, value});
    };
    overrideValue("origin", origin.text());
    overrideValue("targetname", name.text());
    overrideValue("target", target.text());
    auto result = draft_->createPoint(shownRevision_, fields);
    if (!result) {
        feedback(result.error());
        return;
    }
    index_ = EntityIndex(*draft_, fgd_);
    navigate({draft_->rowOfEntity(result.value()), 0});
    message_.setText(uiText("已在草稿中创建点实体。"));
}
void EntityStudio::placeAsset(const QString& name) {
    if (!draft_ || draft_->document().region() == MapRegion::Damaged)
        return;
    QDialog dialog(this);
    dialog.setWindowTitle(uiText("将资源放入 MAP 草稿"));
    QFormLayout form(&dialog);
    QComboBox action, classes;
    const bool sound = name.endsWith(".wav",Qt::CaseInsensitive);
    const QString fieldName = sound ? "message" : "model";
    const QString reference = sound && name.startsWith("sound/",Qt::CaseInsensitive) ? name.mid(6) : name;
    action.addItem(uiText("创建点实体"));
    auto selection = selected();
    int selectedId = selection.size() == 1 ? draft_->entityIdAt(selection.first()) : -1;
    if (selectedId >= 0 && draft_->editable(selectedId) &&
        draft_->document().entities()[selection.first()].brushes.isEmpty() &&
        draft_->firstValue(selectedId, "classname") != "worldspawn" &&
        (!sound || draft_->firstValue(selectedId,"classname")=="ambient_generic"))
        action.addItem(uiText("更新所选点实体"));
    classes.setEditable(true);
    classes.setObjectName("assetClass");
    for (const auto& def : fgd_.classes())
        if (def.kind == "pointclass")
            classes.addItem(def.name);
    classes.setCurrentIndex(-1);
    if(sound) { classes.setEditText("ambient_generic"); classes.setEnabled(false); }
    QLineEdit origin("0 0 0"), angles("0 0 0");
    QLabel value(reference), problem;
    value.setTextFormat(Qt::PlainText);
    action.setObjectName("assetAction");
    origin.setObjectName("assetOrigin");
    angles.setObjectName("assetAngles");
    form.addRow(uiText("操作"), &action);
    form.addRow(uiText("点实体类"), fgdClassField(classes,fgd_));
    form.addRow(fieldName, &value);
    form.addRow(uiText("位置（origin）"), &origin);
    form.addRow(uiText("角度（angles）"), &angles);
    form.addRow(&problem);
    connect(&action, &QComboBox::currentIndexChanged, &dialog, [&](int n) {
        classes.setEnabled(!sound && n == 0);
        origin.setText(n ? draft_->firstValue(selectedId, "origin") : "0 0 0");
        angles.setText(n ? draft_->firstValue(selectedId, "angles") : "0 0 0");
    });
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons.button(QDialogButtonBox::Ok)->setText(uiText("应用"));
    buttons.button(QDialogButtonBox::Cancel)->setText(uiText("取消"));
    form.addRow(&buttons);
    connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(&buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        auto cls = classes.currentText().trimmed();
        auto def = fgd_.classes().constFind(cls.toLower());
        if (!action.currentIndex() && (cls.isEmpty() || cls.compare("worldspawn", Qt::CaseInsensitive) == 0 ||
                                       (def != fgd_.classes().cend() && def->kind != "pointclass"))) {
            problem.setText(uiText("请选择点实体类。"));
            return;
        }
        for (auto text : {origin.text(), angles.text()}) {
            if (text.trimmed().isEmpty() && action.currentIndex())
                continue;
            auto parts = text.simplified().split(' ');
            bool ok = parts.size() == 3;
            for (auto part : parts) {
                bool numeric = false;
                double v = part.toDouble(&numeric);
                ok &= numeric && std::isfinite(v);
            }
            if (!ok) {
                problem.setText(uiText("请输入三个有效数字。"));
                return;
            }
        }
        dialog.accept();
    });
    if (!dialog.exec())
        return;
    QList<QPair<QString, QString>> fields{
        {fieldName, reference}, {"origin", origin.text().trimmed()}, {"angles", angles.text().trimmed()}};
    if (!action.currentIndex()) {
        if (sound) fields.append(qMakePair(QStringLiteral("health"), QStringLiteral("10")));
        fields.prepend({"classname", classes.currentText().trimmed()});
        auto r = draft_->createPoint(shownRevision_, fields);
        if (!r) {
            feedback(r.error());
            return;
        }
        index_ = EntityIndex(*draft_, fgd_);
        navigate({draft_->rowOfEntity(r.value()), 0});
    } else {
        QList<PairEdit> edits;
        for (auto [key, val] : fields) {
            const auto& pairs = draft_->document().entities()[selection.first()].pairs;
            int row = -1;
            for (int i = 0; i < pairs.size(); ++i)
                if (draft_->display(pairs[i].key) == key) {
                    row = i;
                    break;
                }
            if (row < 0 && val.isEmpty())
                continue;
            edits.append({row < 0 ? PairAction::Append : PairAction::Set, selectedId,
                          row < 0 ? 0 : draft_->pairId(selectedId, row), key, val});
        }
        auto r = draft_->apply(shownRevision_, edits);
        if (!r) {
            feedback(r.error());
            return;
        }
        index_ = EntityIndex(*draft_, fgd_);
        rebuild(selection);
    }
    message_.setText(uiText("已将资源放入草稿，可查看改动或撤销。"));
}
} // namespace gams
