#include "inspector_view.h"
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>

namespace gams {
namespace {
QTableWidget* table(const QString& name, const QStringList& headers, QWidget* parent) {
    auto* view = new QTableWidget(0, int(headers.size()), parent);
    view->setObjectName(name);
    view->setHorizontalHeaderLabels(headers);
    view->setEditTriggers(QAbstractItemView::NoEditTriggers);
    view->setSelectionBehavior(QAbstractItemView::SelectRows);
    view->setSelectionMode(QAbstractItemView::SingleSelection);
    view->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    view->horizontalHeader()->setStretchLastSection(true);
    return view;
}
QString location(const QJsonObject& item) {
    return QString("#%1 / %2").arg(item.value("entityId").toInt()).arg(item.value("pairId").toString());
}
void row(QTableWidget* view, const QStringList& values, const QJsonObject& item) {
    const int r = view->rowCount();
    view->insertRow(r);
    for (int c = 0; c < values.size(); ++c) {
        auto* cell = new QTableWidgetItem(values[c]);
        cell->setToolTip(values[c]);
        cell->setData(Qt::UserRole, item.value("entityId").toInt());
        cell->setData(Qt::UserRole + 1, item.value("pairId").toString());
        view->setItem(r, c, cell);
    }
}
void note(QVBoxLayout* layout, const QString& text) {
    auto* label = new QLabel(text);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    layout->addWidget(label);
}
} // namespace
QWidget* evidenceView(const QJsonObject& evidence, QWidget* parent) {
    auto* widget = new QWidget(parent);
    auto* layout = new QVBoxLayout(widget);
    note(layout, QString("Local rules · draft r%1 · asset evidence: %2\nMAP SHA256: %3")
                     .arg(evidence.value("revision").toString(), evidence.value("assetState").toString(),
                          evidence.value("inputHash").toString()));
    note(layout, "Only selected fields are listed. OutsideSelection hides related entity identities. "
                 "Missing references concern this parsed MAP; assets describe the last matching index, not "
                 "current disk state.");
    auto* tabs = new QTabWidget;
    layout->addWidget(tabs);
    auto* findings = table("inspectorFindings", {"Severity", "Rule", "Entity / field", "Message"}, tabs);
    for (const auto& value : evidence.value("findings").toArray()) {
        const auto item = value.toObject();
        row(findings,
            {item.value("severity").toString(), item.value("rule").toString(), location(item),
             item.value("message").toString()},
            item);
    }
    tabs->addTab(findings, QString("Findings (%1)").arg(findings->rowCount()));
    auto* references =
        table("inspectorReferences", {"Field", "Direction", "Name", "Status", "Visible matches"}, tabs);
    for (const auto& value : evidence.value("references").toArray()) {
        const auto item = value.toObject();
        QStringList matches;
        for (const auto& match : item.value("matches").toArray())
            matches << location(match.toObject());
        if (item.value("truncated").toBool())
            matches << "More matches (budget limit)";
        row(references,
            {location(item), item.value("direction").toString(), item.value("name").toString(),
             item.value("status").toString(), matches.join(", ")},
            item);
    }
    tabs->addTab(references, QString("References (%1)").arg(references->rowCount()));
    auto* assets = table("inspectorAssets", {"Field", "Resource", "Status", "Snapshot candidates"}, tabs);
    for (const auto& value : evidence.value("assets").toArray()) {
        const auto item = value.toObject();
        QStringList candidates;
        for (const auto& candidateValue : item.value("candidates").toArray()) {
            const auto candidate = candidateValue.toObject();
            candidates << QString("%1 · %2")
                              .arg(candidate.value("ordinal").toInt())
                              .arg(candidate.value("sha256").toString().left(12));
        }
        if (item.value("truncated").toBool())
            candidates << "More candidates (budget limit)";
        row(assets,
            {location(item), item.value("name").toString(), item.value("status").toString(),
             candidates.join(", ")},
            item);
    }
    tabs->addTab(assets, QString("Assets (%1)").arg(assets->rowCount()));
    return widget;
}
QTableWidget* semanticView(const QJsonObject& semantic, QWidget* parent) {
    auto* view = table("aiSemantic", {"Snapshot", "Severity", "Rule / field", "Message"}, parent);
    for (const auto& phase : {"before", "after"}) {
        for (const auto& value : semantic.value(phase).toArray()) {
            const auto item = value.toObject();
            row(view,
                {phase, item.value("severity").toString(),
                 item.value("rule").toString() + " · " + location(item), item.value("message").toString()},
                item);
        }
    }
    for (const auto& value : semantic.value("referenceChanges").toArray()) {
        const auto item = value.toObject(), before = item.value("before").toObject(),
                   after = item.value("after").toObject();
        row(view,
            {"change", "REFERENCE", location(item),
             before.value("name").toString() + " (" + before.value("status").toString() + ") → " +
                 after.value("name").toString() + " (" + after.value("status").toString() + ")"},
            item);
    }
    return view;
}
InspectorDialog::InspectorDialog(const inspector::Evidence& evidence, QWidget* parent,
                                 std::function<void(InspectorDialog&)> explain)
    : QDialog(parent) {
    setObjectName("inspectorDialog");
    setWindowTitle("Inspector · local rules");
    resize(1000, 560);
    auto* layout = new QVBoxLayout(this);
    auto* view = evidenceView(evidence.json(), this);
    layout->addWidget(view, 1);
    note(layout, "Double-click a row to return to its source field. These findings do not change BSP QA or "
                 "build status.");
    for (auto* table : view->findChildren<QTableWidget*>()) {
        connect(table, &QTableWidget::cellDoubleClicked, this, [this, table](int r, int) {
            if (const auto* cell = table->item(r, 0)) {
                selectedEntity = cell->data(Qt::UserRole).toInt();
                selectedPair = cell->data(Qt::UserRole + 1).toString().toULongLong();
                accept();
            }
        });
    }
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto* explanation = buttons->addButton("Explain findings…", QDialogButtonBox::ActionRole);
    explanation->setObjectName("inspectorExplain");
    explanation->setAutoDefault(false);
    explanation->setEnabled(bool(explain));
    connect(explanation, &QPushButton::clicked, this, [this, explain] {
        if (explain)
            explain(*this);
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}
} // namespace gams
