#include "entity_graph_copy.h"
#include "core/map_core/entity_link.h"
#include "map_overview_p.h"
#include "ui_language.h"
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace gams {
namespace {
Error invalidCopy() {
    return {"graph.copy", uiText("请选择完整的非世界实体。"), "MAP"};
}

// Tag exact source spans. A timer's output name is in the key, and its
// optional #suffix and delay must survive even for repeated outputs.
template<class Visit>
void visitNames(const MapDraft& draft, const FgdCatalog& catalog, int row, Visit visit) {
    const auto& doc = draft.document();
    const auto& pairs = doc.entities().at(row).pairs;
    const int id = draft.entityIdAt(row);
    const auto type = draft.firstValue(id, "classname");
    const auto outputs = managerOutputs(draft, id);
    int timed = 0;
    for (int i = 0; i < pairs.size(); ++i) {
        const auto& pair = pairs.at(i);
        if (timed < outputs.size() && outputs.at(timed).row == i) {
            ++timed;
            auto span = pair.key;
            const auto hash = doc.view(span).indexOf('#');
            if (hash >= 0) span.end = span.begin + hash;
            visit(span, false);
            continue;
        }
        const auto key = draft.display(pair.key);
        const auto value = draft.display(pair.value);
        if (value.isEmpty()) continue;
        const auto role = EntityIndex::role(key, value, catalog.field(type, key));
        if (role == EntityIndex::Definition)
            visit(pair.value, true);
        else if (role == EntityIndex::Reference ||
                 (type == "trigger_changetarget" && key.compare("m_iszNewTarget", Qt::CaseInsensitive) == 0) ||
                 (key == "netname" && type.startsWith("func_door")) ||
                 (key == "message" && (type == "path_track" || type == "path_corner")))
            visit(pair.value, false);
    }
}

void collectFields(GraphCopy& copy, const MapDraft& draft, const FgdCatalog& catalog, int row, qsizetype base) {
    visitNames(draft, catalog, row, [&](MapSpan span, bool definition) {
        if (!definition && map_analysis::Link{row, {}, draft.display(span), {}}.dynamic()) return;
        copy.fields.append({{base + span.begin, base + span.end}, draft.document().view(span).toByteArray(), definition});
    });
}

QString position(QVector3D v) {
    return QString("%1 %2 %3").arg(v.x(), 0, 'g', 9).arg(v.y(), 0, 'g', 9).arg(v.z(), 0, 'g', 9);
}
} // namespace

Result<GraphCopy> captureGraphCopy(const MapDraft& draft, const FgdCatalog& catalog, const QSet<int>& ids) {
    GraphCopy copy;
    copy.bytes = "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n";
    const auto& doc = draft.document();
    for (int row = 0; row < doc.entities().size(); ++row) {
        const auto id = draft.entityIdAt(row);
        if (!ids.contains(id)) continue;
        const auto& entity = doc.entities().at(row);
        if (!draft.editable(id) || entity.region != MapRegion::Known ||
            draft.firstValue(id, "classname").compare("worldspawn", Qt::CaseInsensitive) == 0)
            return invalidCopy();
        collectFields(copy, draft, catalog, row, copy.bytes.size() - entity.span.begin);
        copy.bytes.append(doc.view(entity.span));
        if (entity.brushes.isEmpty() && std::none_of(entity.pairs.cbegin(), entity.pairs.cend(),
                [&](const MapPair& pair) { return doc.view(pair.key) == "origin"; })) {
            // Logic-only points without an origin use the map origin for placement.
            copy.bytes.chop(1);
            copy.bytes += "\n\"origin\" \"0 0 0\"\n}";
        }
        copy.bytes += '\n';
        ++copy.entities;
        copy.brushes += int(entity.brushes.size());
    }
    if (!copy.entities || copy.entities != ids.size()) return invalidCopy();
    const auto clip = BrushClipboard::readAssembly(copy.bytes);
    if (!clip) return clip.error();
    copy.center = clip.value().center();
    copy.offset = {std::ceil(2 * clip.value().halfSize().x()) + 16.f, 0, 0};
    return copy;
}

Result<BrushClipboard> prepareGraphCopy(const GraphCopy& copy, const MapDraft& draft, const FgdCatalog& catalog) {
    // Reserve unresolved targets too, so paste cannot silently activate old outputs.
    QSet<QByteArray> occupied;
    for (int row = 0; row < draft.document().entities().size(); ++row)
        visitNames(draft, catalog, row, [&](MapSpan span, bool) {
            occupied.insert(draft.document().view(span).toByteArray());
        });
    for (const auto& field : copy.fields) occupied.insert(field.name);
    QHash<QByteArray, QByteArray> renamed;
    QHash<QByteArray, int> suffixes;
    for (const auto& field : copy.fields) {
        if (!field.definition || renamed.contains(field.name)) continue;
        // Repeating Ctrl+D on a copy continues the series instead of nesting suffixes.
        auto base = field.name;
        const auto at = base.lastIndexOf("_copy");
        if (at > 0 && at + 5 < base.size() &&
            std::all_of(base.cbegin() + at + 5, base.cend(), [](char c) { return c >= '0' && c <= '9'; }))
            base.truncate(at);
        QByteArray candidate;
        auto& suffix = suffixes[base];
        do { candidate = base + "_copy" + QByteArray::number(++suffix); }
        while (occupied.contains(candidate));
        occupied.insert(candidate);
        renamed.insert(field.name, candidate);
    }
    MapReplacements changes;
    for (const auto& field : copy.fields) {
        const auto it = renamed.constFind(field.name);
        if (it != renamed.cend()) changes.insert(field.span.begin, {field.span, it.value()});
    }
    auto rewritten = rewriteMapSpans(copy.bytes, 0, changes);
    if (!rewritten) return rewritten.error();
    return BrushClipboard::readAssembly(rewritten.value());
}

Result<BrushClipboard> prepareMapChain(const QByteArray& bytes, const MapDraft& target, const FgdCatalog& catalog) {
    // Rebuild field spans from the clipboard and reserve names against the destination on each paste.
    auto doc = MapDocument::parse(bytes);
    if (!doc || doc.value().region() != MapRegion::Known || doc.value().entities().size() < 2 ||
        !doc.value().entities().front().brushes.isEmpty())
        return invalidCopy();
    MapDraft source(doc.value());
    GraphCopy copy;
    copy.bytes = bytes;
    for (int row = 1; row < doc.value().entities().size(); ++row)
        collectFields(copy, source, catalog, row, 0);
    return prepareGraphCopy(copy, target, catalog);
}

std::optional<QVector3D> askGraphPlacement(QWidget& parent, const GraphCopy& copy) {
    QDialog dialog(&parent);
    dialog.setWindowTitle(uiText("粘贴实体"));
    dialog.setObjectName("graphPasteDialog");
    dialog.setMinimumWidth(410);
    QVBoxLayout layout(&dialog);
    layout.setContentsMargins(18, 16, 18, 16);
    layout.setSpacing(10);
    QLabel summary(uiText("%1 个实体，%2 个固体。原中心为 %3。")
                   .arg(copy.entities).arg(copy.brushes).arg(position(copy.center)));
    layout.addWidget(&summary);
    QLabel caption(uiText("新中心的地图坐标 X Y Z（用空格分隔）"));
    layout.addWidget(&caption);
    QLineEdit location(position(copy.center + copy.offset));
    location.setObjectName("graphPastePosition");
    layout.addWidget(&location);
    QLabel note;
    note.setWordWrap(true);
    layout.addWidget(&note);
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto* ok = buttons.button(QDialogButtonBox::Ok);
    ok->setText(uiText("粘贴实体"));
    buttons.button(QDialogButtonBox::Cancel)->setText(uiText("取消"));
    layout.addWidget(&buttons);
    std::optional<QVector3D> delta;
    auto validate = [&] {
        delta.reset();
        const auto v = parseMapVector(location.text().simplified().toLatin1());
        if (v && std::all_of(v.value().begin(), v.value().end(),
                             [](double n) { return std::isfinite(n) && std::abs(n) <= 65535; })) {
            const auto& p = v.value();
            delta = QVector3D(float(p[0]), float(p[1]), float(p[2])) - copy.center;
        }
        ok->setEnabled(delta.has_value());
        note.setText(delta ? uiText("组内连线指向副本，组外连线保留原目标。") : uiText("请输入三个有效坐标。"));
    };
    QObject::connect(&location, &QLineEdit::textChanged, &dialog, validate);
    QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    validate();
    location.selectAll();
    return dialog.exec() == QDialog::Accepted ? delta : std::nullopt;
}
} // namespace gams
