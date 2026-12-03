#include "ui_language.h"
#include "manual_search.h"

#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QRegularExpression>
#include <QShortcut>
#include <QTabWidget>
#include <QTextBlock>
#include <QTextBrowser>
#include <QTextTable>
#include <QVBoxLayout>

namespace gams {
namespace {
enum HitRole { Chapter = Qt::UserRole, Start, End };

QRegularExpression searchPattern(QString query) {
    query.replace(QChar(0xff0b), '+');
    static const QRegularExpression plusSpacing(R"(\s*\+\s*)");
    query.replace(plusSpacing, "+");
    auto pattern = QRegularExpression::escape(query);
    static const QRegularExpression key(R"(^(F\d{1,2}|(?:(?:Ctrl|Shift|Alt)\+)+[A-Z0-9]+)$)",
                                        QRegularExpression::CaseInsensitiveOption);
    if (key.match(query).hasMatch())
        pattern = "(?<![a-zA-Z0-9+])" + pattern + "(?![a-zA-Z0-9+])";
    return QRegularExpression(pattern, QRegularExpression::CaseInsensitiveOption);
}

void appendChapterHits(QListWidget& results, const QTabWidget& chapters, int index,
                       const QRegularExpression& pattern) {
    const auto* page = qobject_cast<QTextBrowser*>(chapters.widget(index));
    if (!page) return;
    const auto* document = page->document();
    int from = 0;
    while (true) {
        const auto hit = document->find(pattern, from);
        if (hit.isNull()) break;
        const auto block = hit.block();
        QString summary = block.text().simplified();
        from = block.position() + block.length();
        if (const auto* table = hit.currentTable()) {
            const int row = table->cellAt(hit).row();
            QStringList cells;
            for (int col = 0; col < table->columns(); ++col) {
                const auto cell = table->cellAt(row, col);
                auto text = cell.firstCursorPosition();
                text.setPosition(cell.lastCursorPosition().position(), QTextCursor::KeepAnchor);
                cells << text.selectedText().simplified();
            }
            summary = cells.join(" · ");
            from = table->cellAt(row, table->columns() - 1).lastCursorPosition().position() + 1;
        } else {
            const int offset = hit.selectionStart() - block.position();
            if (offset > 28) summary = "…" + block.text().mid(offset - 20).simplified();
        }

        auto* result = new QListWidgetItem(chapters.tabText(index) + "  ·  " + summary, &results);
        result->setToolTip(result->text());
        result->setData(Chapter, index);
        result->setData(Start, hit.selectionStart());
        result->setData(End, hit.selectionEnd());
    }
}
} // namespace

void addManualSearch(QVBoxLayout& layout, QTabWidget& chapters) {
    auto* field = new QLineEdit;
    field->setObjectName("manualSearch");
    field->setAccessibleName(uiText("搜索手册"));
    field->setPlaceholderText(uiText("搜索菜单、工具或快捷键（Ctrl+F）"));
    field->setClearButtonEnabled(true);
    auto* results = new QListWidget;
    results->setObjectName("manualSearchResults");
    results->setAccessibleName(uiText("手册搜索结果"));
    results->setMaximumHeight(150);
    results->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    results->setTextElideMode(Qt::ElideRight);
    results->hide();
    auto* empty = new QLabel(uiText("没有找到对应说明，请换个关键词。"));
    empty->setObjectName("manualSearchEmpty");
    empty->hide();
    layout.insertWidget(0, field);
    layout.insertWidget(1, results);
    layout.insertWidget(2, empty);

    auto search = [results, empty, &chapters](const QString& text) {
        const auto query = text.trimmed();
        results->clear();
        if (!query.isEmpty()) {
            const auto pattern = searchPattern(query);
            for (int index = 0; index < chapters.count(); ++index)
                appendChapterHits(*results, chapters, index, pattern);
        }
        const bool found = results->count() > 0;
        results->setVisible(found);
        empty->setVisible(!query.isEmpty() && !found);
        if (found) results->setCurrentRow(0);
    };
    QObject::connect(field, &QLineEdit::textChanged, results, search);
    auto* lastChapter = qobject_cast<QTextBrowser*>(chapters.widget(chapters.count() - 1));
    QObject::connect(lastChapter, &QTextBrowser::sourceChanged, results, [field, search] { search(field->text()); });
    auto jump = [&chapters](QListWidgetItem* result) {
        if (!result) return;
        const int index = result->data(Chapter).toInt();
        chapters.setCurrentIndex(index);
        auto* page = qobject_cast<QTextBrowser*>(chapters.widget(index));
        QTextCursor cursor(page->document());
        cursor.setPosition(result->data(Start).toInt());
        cursor.setPosition(result->data(End).toInt(), QTextCursor::KeepAnchor);
        page->setTextCursor(cursor);
        page->ensureCursorVisible();
        page->setFocus();
    };
    QObject::connect(results, &QListWidget::itemClicked, &chapters, jump);
    QObject::connect(results, &QListWidget::itemActivated, &chapters, jump);
    QObject::connect(field, &QLineEdit::returnPressed, results, [results, jump] { jump(results->currentItem()); });
    auto* find = new QShortcut(QKeySequence::Find, field);
    QObject::connect(find, &QShortcut::activated, field, [field] {
        field->setFocus();
        field->selectAll();
    });
    field->setFocus();
}
} // namespace gams
