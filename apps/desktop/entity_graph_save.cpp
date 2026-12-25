#include "entity_graph_save.h"
#include "entity_graph_copy.h"
#include "entity_kit_preview.h"
#include "ui_language.h"
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QScreen>

namespace gams {
QByteArray kitGraphMetadata(const graph_layout::Preferences& source, const QList<int>& ids,
                            const QString& description) {
    if (ids.isEmpty()) return {};
    QHash<int,int> rows;
    for (int i=0; i<ids.size(); ++i) rows.insert(ids[i],i);
    auto prefs = source;
    prefs.mapSelection = -1;
    if (!rows.contains(prefs.focus)) {
        prefs.focus = ids.first();
        prefs.layout.overview = true;
    }
    auto json = graph_layout::encodeRows(prefs,[&](int id) { return rows.value(id,-1); });
    json.insert("count",int(ids.size()));
    json.insert("description",description.trimmed().left(256));
    return QJsonDocument(json).toJson(QJsonDocument::Compact);
}

graph_layout::Preferences kitGraphLayout(const QByteArray& metadata, const QList<int>& ids) {
    const auto json = QJsonDocument::fromJson(metadata).object();
    if (ids.isEmpty() || json.value("count").toInt(-1) != ids.size()) return {};
    const auto rows = json.value("rows").toObject();
    return graph_layout::decodeRows(json,[&](int id) {
        return id < 0 ? -1 : ids.value(rows.value(QString::number(id)).toInt(-1),-1);
    });
}

QString kitDescription(const QByteArray& metadata) {
    return QJsonDocument::fromJson(metadata).object().value("description").toString().left(256);
}

void applyKitLayout(QSettings& settings, const MapDraft& draft, const QByteArray& metadata,
                    const PastedSelection& selection) {
    // The assembly is appended in source order. The world's brushes have
    // no independent graph card and must never claim the map's world ID.
    QSet<int> placed = selection.points;
    for (const auto& key : selection.brushes) placed.insert(key.first);
    QList<int> ids;
    for (int row=0; row<draft.document().entities().size(); ++row) {
        const int id = draft.entityIdAt(row);
        if (placed.contains(id) && draft.firstValue(id,"classname")!="worldspawn") ids << id;
    }
    const auto incoming = kitGraphLayout(metadata,ids);
    if (incoming.focus < 0) return;
    const auto key = graph_layout::key(draft);
    auto prefs = graph_layout::decode(settings.value(key).toByteArray(),draft);
    // Keep the destination's camera, unrelated pins and manual positions.
    prefs.layout.positions.insert(incoming.layout.positions);
    prefs.layout.groups += incoming.layout.groups;
    prefs.layout.locked.unite(incoming.layout.locked);
    prefs.pins = incoming.pins + prefs.pins;
    prefs.focus = incoming.focus;
    settings.setValue(key,graph_layout::encode(prefs,draft));
}

QString saveGraphKit(QWidget& parent, const ShapeLibrary& library, const MapDraft& draft,
                     const FgdCatalog& catalog, const GraphKitSelection& selection,
                     const std::function<bool()>& stillCurrent) {
    auto label = [&](int id) {
        auto text = "#" + QString::number(id) + "   " + draft.firstValue(id,"classname");
        const auto target = draft.firstValue(id,"targetname");
        if (!target.isEmpty()) text += "   ·   " + target;
        return text;
    };
    auto capture = [&](const QList<int>& order) -> Result<BrushClipboard> {
        const auto captured = captureGraphCopy(draft,catalog,QSet<int>(order.begin(),order.end()));
        if (!captured) return captured.error();
        return BrushClipboard::readAssembly(captured.value().bytes);
    };
    return saveGraphKit(parent, library, catalog, selection, {label, capture, stillCurrent});
}

QString saveGraphKit(QWidget& parent, const ShapeLibrary& library, const FgdCatalog& catalog,
                     const GraphKitSelection& selection, const GraphKitSource& source) {
    QDialog dialog(&parent);
    dialog.setObjectName("graphSaveKitDialog");
    dialog.setWindowTitle(uiText("保存到实体仓库"));
    dialog.resize(QSize(740,510).boundedTo(parent.screen()->availableGeometry().size()-QSize(32,64)));
    QVBoxLayout layout(&dialog);
    layout.setSpacing(10);
    QFormLayout form;
    QLineEdit name, description(selection.description);
    name.setObjectName("graphKitName");
    name.setMaxLength(64);
    description.setObjectName("graphKitDescription");
    description.setMaxLength(256);
    description.setPlaceholderText(uiText("可选，说明这组实体的用途"));
    form.addRow(uiText("名称"),&name);
    form.addRow(uiText("用途说明"),&description);
    QComboBox scope;
    scope.setObjectName("graphKitScope");
    scope.addItem(uiText("仅保存选中的 %1 个实体").arg(selection.ids.size()));
    const auto direct = selection.ids | selection.neighbours;
    const bool hasIntermediate = direct.size() > selection.ids.size() && direct.size() < selection.connected.size();
    if (hasIntermediate)
        scope.addItem(uiText("加入直接关联的实体，共 %1 个").arg(direct.size()));
    if (selection.connected.size()>selection.ids.size())
        scope.addItem(uiText("保存整条关联链，共 %1 个").arg(selection.connected.size()));
    form.addRow(uiText("保存范围"),&scope);
    layout.addLayout(&form);
    QLabel summary, note, error;
    summary.setObjectName("graphKitSummary");
    note.setWordWrap(true);
    error.setObjectName("graphKitError");
    error.setWordWrap(true);
    for (auto* label : {&summary,&note,&error}) label->setTextFormat(Qt::PlainText);
    layout.addWidget(&summary);
    QHBoxLayout content;
    QListWidget list;
    list.setObjectName("graphKitMembers");
    list.setUniformItemSizes(true);
    BrushScene scene;
    KitPreview preview(scene);
    content.addWidget(&list,1);
    content.addWidget(&preview,1);
    layout.addLayout(&content,1);
    layout.addWidget(&note);
    layout.addWidget(&error);
    QDialogButtonBox buttons(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    auto* save = buttons.button(QDialogButtonBox::Save);
    save->setText(uiText("保存到实体仓库"));
    save->setObjectName("graphKitConfirm");
    buttons.button(QDialogButtonBox::Cancel)->setText(uiText("取消"));
    layout.addWidget(&buttons);
    std::optional<BrushClipboard> clip;
    QList<int> order;
    QString problem;
    auto validate = [&] {
        error.setText(problem);
        error.setVisible(!problem.isEmpty());
        save->setEnabled(clip.has_value() && !name.text().trimmed().isEmpty());
    };
    auto update = [&] {
        clip.reset();
        scene = {};
        preview.reset();
        preview.select(-1);
        list.clear();
        summary.clear();
        problem.clear();
        const auto& ids = scope.currentIndex()==0 ? selection.ids :
                          hasIntermediate && scope.currentIndex()==1 ? direct : selection.connected;
        const auto omitted = direct.size() > ids.size() ? direct.size()-ids.size() : 0;
        note.setText((omitted ? uiText("另有 %1 个直接关联的实体未选中，可在上方更改保存范围。").arg(omitted) + "\n" : QString())
                     + uiText("未包含的目标保留原名。放置时请核对组外连线。"));
        auto append = [&](int id, bool included) {
            auto text = source.label(id);
            if (!included) text = uiText("未包含") + "   " + text;
            auto* item = new QListWidgetItem(text,&list);
            item->setToolTip(text.toHtmlEscaped());
            if (!included) item->setFlags(Qt::NoItemFlags);
        };
        // Stable MAP IDs and BSP row numbers follow source order. Keep preview,
        // stored bytes and layout metadata aligned after removing duplicates.
        order = ids.values();
        std::sort(order.begin(),order.end());
        for (int id : std::as_const(order)) append(id,true);
        if (omitted) {
            auto outside = selection.neighbours.values();
            std::sort(outside.begin(),outside.end());
            for (int id : outside) append(id,false);
        }
        auto assembly = source.capture(order);
        if (assembly && !selection.prefix.isEmpty())
            assembly = kitForStorage(assembly.value(),selection.prefix,catalog);
        if (!assembly) {
            problem = assembly.error().message;
            return validate();
        }
        clip = assembly.value();
        summary.setText(uiText("将保存 %1 个实体、%2 个固体及关联图布局。")
                        .arg(order.size()).arg(clip->previewKeys().size()));
        auto document = MapDocument::parse(clip->bytes());
        if (document) scene = BrushScene::build(MapDraft(document.value()),&catalog);
        preview.reset();
        list.setCurrentRow(0);
        validate();
    };
    QObject::connect(&list,&QListWidget::currentRowChanged,&dialog,[&](int row) {
        preview.select(row>=0 && row<order.size() ? row+1 : -1);
    });
    preview.picked = [&](int id) { if (id>0 && id<=order.size()) list.setCurrentRow(id-1); };
    QObject::connect(&scope,&QComboBox::currentIndexChanged,&dialog,update);
    QObject::connect(&name,&QLineEdit::textChanged,&dialog,[&] {
        if (clip) problem.clear();
        validate();
    });
    QObject::connect(&buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    QObject::connect(&buttons,&QDialogButtonBox::accepted,&dialog,[&] {
        if (!clip || !save->isEnabled()) return;
        if (source.stillCurrent && !source.stillCurrent()) {
            clip.reset();
            problem = uiText("草稿已变化，请重新执行操作。");
            return validate();
        }
        clip->setKitMetadata(kitGraphMetadata(selection.view,order,description.text()));
        const auto result = library.saveFragment(name.text().trimmed(),*clip);
        if (!result) {
            problem = result.error().message;
            name.selectAll();
            name.setFocus();
            return validate();
        }
        dialog.accept();
    });
    update();
    name.setFocus();
    return dialog.exec()==QDialog::Accepted ? name.text().trimmed() : QString();
}
} // namespace gams
