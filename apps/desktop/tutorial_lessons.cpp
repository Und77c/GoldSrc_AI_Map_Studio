#include "tutorial_lessons.h"
#include "ui_language.h"
#include "services/tutorials/reading.h"
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QFile>
#include <QGridLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTextBrowser>
#include <QUrl>

namespace gams {
namespace {
struct Lesson {
    QString id, site, title, original, url, keywords, exercise, question, explanation;
    QStringList steps, operations, options;
    int correct;
};

QStringList strings(const QJsonValue& field) {
    QStringList values;
    for (const auto& v : field.toArray()) values << v.toString();
    return values;
}

// Keep attribution and practice steps in the shared catalog. The companion file
// contains only our exercises, questions and links to local editor operations.
const QList<Lesson>& lessons() {
    static const auto all = [] {
        QHash<QString, QJsonObject> articles;
        for (const auto& v : tutorials::catalog()["articles"].toArray()) {
            const auto a = v.toObject();
            articles.insert(a["id"].toString(), a);
        }
        QFile file(":/tutorials/lessons.zh-CN.json");
        QList<Lesson> result;
        if (!file.open(QIODevice::ReadOnly)) return result;
        for (const auto& v : QJsonDocument::fromJson(file.readAll()).array()) {
            const auto data = v.toObject();
            const auto id = data["id"].toString();
            const auto article = articles.value(id);
            const auto site = article["site"].toString();
            auto steps = strings(article["text"].toObject()["zh-CN"]);
            const auto options = strings(data["options"]);
            const auto correct = data["correct"].toInt(-1);
            if (steps.size() < 2 || options.size() != 2 || correct < 0 || correct > 1 ||
                (site != "TWHL" && site != "THE303")) continue;
            const auto title = steps.takeFirst();
            result.append({id, site, title, article["title"].toString(), article["url"].toString(),
                           article["keywords"].toString(), data["exercise"].toString(), data["question"].toString(),
                           data["explain"].toString(), steps, strings(data["operations"]), options, correct});
        }
        return result;
    }();
    return all;
}

const Lesson* current(QListWidget* topics) {
    auto* item = topics->currentItem();
    return item ? &lessons().at(item->data(Qt::UserRole).toInt()) : nullptr;
}

// Original diagrams use the same names and values as the exercises. They are
// illustrations, never a rendering or analysis of the user's current map.
QImage lessonDiagram(const QString& id, QFont font) {
    static const QStringList supported{"convex", "wad", "door", "compile", "sequence", "light", "toggle", "animation"};
    if (!supported.contains(id)) return {};
    QImage image(960, 176, QImage::Format_ARGB32_Premultiplied);
    image.fill(QColor("#12283a"));
    QPainter p(&image);
    p.scale(2, 2);
    p.setRenderHint(QPainter::Antialiasing);
    font.setPixelSize(14);
    p.setFont(font);
    const QColor blue("#60d9fd"), gold("#ffcb7d"), white("#edf7ff"), green("#80ecc3");
    const auto caption = [&](int x, int y, int w, const QString& s, QColor color) {
        p.setPen(color);
        p.drawText(QRect(x,y,w,22), Qt::AlignCenter, s);
    };
    if (id == "convex") {
        for (int x : {22, 291}) {
            p.fillRect(x, 10, 34, 66, blue);
            p.fillRect(x+34, 52, 55, 24, x == 22 ? blue : green);
        }
        p.setPen(QPen(gold, 2, Qt::DashLine));
        p.drawLine(43, 16, 102, 62);
        p.setPen(QPen(QColor("#12283a"), 2));
        p.drawLine(325, 52, 325, 76);
        caption(113, 21, 110, "连线穿过缺口", gold);
        caption(113, 44, 110, "一块做不成", white);
        caption(387, 21, 84, "沿内角切开", green);
        caption(387, 44, 84, "分成两块", white);
    } else if (id == "wad") {
        for (int x : {21, 259}) {
            for (int side = 0; side < 2; ++side) {
                const int left = x + side*99;
                p.save();
                p.setClipRect(left, 9, 99, 48);
                for (int row = -1; row < 4; ++row)
                    for (int col = -1; col < 4; ++col)
                        p.fillRect(left + col*33 + (row%2)*16, 9 + row*16 + (side && x==21 ? 8 : 0),
                                   31, 14, x==21 ? gold : blue);
                p.restore();
            }
            p.setPen(QPen(white, 1, Qt::DashLine));
            p.drawLine(x+98, 6, x+98, 59);
            caption(x, 60, 198, x==21 ? "拼接处错开" : "砖缝连续", white);
        }
    } else {
        using Pair = QPair<QString, QString>;
        static const QHash<QString, QList<Pair>> strips{
            {"door", {{"按钮 · 发信号", "target = hall_door"}, {"门 · 收信号", "targetname = hall_door"}}},
            {"compile", {{"CSG", "处理固体"}, {"BSP", "组织空间"}, {"VIS", "计算可见性"}, {"RAD", "计算光照"}}},
            {"sequence", {{"0 秒", "按下按钮"}, {"1 秒", "灯亮"}, {"3 秒", "门开"}}},
            {"light", {{"红", "255"}, {"绿", "240"}, {"蓝", "200"}, {"亮度", "150"}}},
            {"toggle", {{"外观 A", "+0panel"}, {"外观 B", "+Apanel"}}},
            {"animation", {{"第 1 帧", "+0lamp"}, {"第 2 帧", "+1lamp"}, {"第 3 帧", "+2lamp"}}}
        };
        const auto cells = strips.value(id);
        const int width = 480 / int(cells.size());
        for (int i = 0; i < cells.size(); ++i) {
            const int x = width*i;
            p.fillRect(x+14, 12, width-28, 64, QColor("#1f4056"));
            caption(x, 20, width, cells[i].first, i == cells.size()-1 ? green : blue);
            caption(x, 44, width, cells[i].second, white);
            if (i && id != "light") caption(x-14, 32, 28, id == "toggle" ? "↔" : "→", gold);
        }
    }
    return image;
}

QLabel* label() {
    auto* text = new QLabel;
    text->setTextFormat(Qt::PlainText);
    text->setWordWrap(true);
    return text;
}
} // namespace

QPushButton* relatedLessonButton(QDialog* parent) {
    auto* button = new QPushButton(parent);
    button->setObjectName("relatedLesson");
    button->setAutoDefault(false);
    button->setMinimumHeight(30);
    QObject::connect(button, &QPushButton::clicked, parent, [parent, button] {
        const auto id = button->property("lessonId").toString();
        if (!id.isEmpty()) showTutorialLessons(parent, id);
    });
    return button;
}

void setRelatedLesson(QPushButton* button, const QString& topic) {
    for (const auto& item : lessons()) {
        if (item.id != topic && !item.operations.contains(topic)) continue;
        button->setText("延伸阅读　" + item.site + " · " + item.title);
        button->setProperty("lessonId", item.id);
        button->show();
        return;
    }
    button->setProperty("lessonId", {});
    button->hide();
}

void showTutorialLessons(QWidget* parent, const QString& initial) {
    if (uiLanguage() != "zh-CN") return;
    auto* dialog = new QDialog(parent);
    dialog->setObjectName("sourceLessons");
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle("制图教程 · THE303 与 TWHL");
    dialog->resize(880, 640);
    auto font = dialog->font();
    if (font.pointSizeF() > 0) font.setPointSizeF(font.pointSizeF() + 1);
    dialog->setFont(font);
    auto* grid = new QGridLayout(dialog);
    grid->setContentsMargins(18, 18, 18, 18);
    grid->setSpacing(10);
    auto* site = new QComboBox;
    site->setAccessibleName("按教程来源筛选");
    site->addItems({"全部教程", "THE303", "TWHL"});
    auto* search = new QLineEdit;
    search->setAccessibleName("搜索制图教程");
    search->setClearButtonEnabled(true);
    search->setPlaceholderText("搜铁丝网、按钮、灯光、LEAK 或实体名");
    auto* topics = new QListWidget;
    topics->setAccessibleName("教程目录");
    topics->setStyleSheet("QListWidget::item { padding: 8px 4px; }"
                          "QListWidget::item:selected { background: #2266be; color: white; }");
    auto* page = new QTextBrowser;
    page->setAccessibleName("教程和练习");
    page->document()->setDocumentMargin(16);
    page->document()->setDefaultStyleSheet(
        "h2 { margin: 8px 0; } h3 { margin: 10px 0 4px; } p { margin: 8px 0; }");
    auto* question = label();
    auto* feedback = label();
    feedback->setObjectName("lessonFeedback");
    feedback->setMinimumHeight(dialog->fontMetrics().lineSpacing() * 2);
    auto* original = new QPushButton("在浏览器打开原文");
    original->setObjectName("lessonOriginal");
    auto* close = new QPushButton("返回");
    auto* a = new QPushButton;
    auto* b = new QPushButton;
    a->setObjectName("quizA");
    b->setObjectName("quizB");
    for (auto* button : {a, b, original, close}) {
        button->setMinimumHeight(32);
        button->setAutoDefault(false);
    }
    grid->addWidget(site, 0, 0);
    grid->addWidget(search, 0, 1, 1, 2);
    grid->addWidget(topics, 1, 0, 4, 1);
    grid->addWidget(page, 1, 1, 1, 2);
    grid->addWidget(question, 2, 1, 1, 2);
    grid->addWidget(a, 3, 1);
    grid->addWidget(b, 3, 2);
    grid->addWidget(feedback, 4, 1, 1, 2);
    grid->addWidget(close, 5, 0);
    grid->addWidget(original, 5, 2);
    grid->setColumnStretch(1, 1);
    grid->setColumnStretch(2, 1);
    grid->setRowStretch(1, 1);

    const auto display = [=] {
        const auto* item = current(topics);
        feedback->clear();
        question->clear();
        original->setEnabled(item);
        original->setToolTip(item ? item->url : QString{});
        a->setVisible(item);
        b->setVisible(item);
        if (!item) {
            page->setHtml("<h3>没有找到教程</h3><p>试试更短的词，或把来源切回「全部教程」。</p>");
            return;
        }
        auto html = QString("<b>%1</b>　%2<h2>%3</h2>")
                        .arg(item->site, item->original.toHtmlEscaped(), item->title.toHtmlEscaped());
        const auto diagram = lessonDiagram(item->id, page->font());
        if (!diagram.isNull()) {
            const auto url = QUrl("diagram:" + item->id);
            page->document()->addResource(QTextDocument::ImageResource, url, diagram);
            html += "<img width='480' height='88' src='" + url.toString() + "'>";
        }
        int n = 0;
        for (const auto& step : item->steps)
            html += QString("<p><b>%1.</b>　%2</p>").arg(++n).arg(step.toHtmlEscaped());
        html += "<h3>动手试试</h3><p>" + item->exercise.toHtmlEscaped() + "</p>";
        html += "<p><small>GAMS 中文练习　·　原文索引 SHA-256 " +
                tutorials::sourceDigest(item->url).left(12) + "</small></p>";
        page->setHtml(html);
        question->setText("想一想　" + item->question);
        a->setText("A　" + item->options[0]);
        b->setText("B　" + item->options[1]);
    };
    const auto filter = [=](const QString& preferred) {
        const QSignalBlocker hold(topics);
        topics->clear();
        int row = 0;
        const auto query = search->text().trimmed();
        for (int i = 0; i < lessons().size(); ++i) {
            const auto& item = lessons().at(i);
            if (site->currentIndex() && site->currentText() != item.site) continue;
            const auto text = QStringList{item.title, item.site, item.original, item.keywords,
                                          item.steps.join(' '), item.operations.join(' ')}.join(' ');
            if (!text.contains(query, Qt::CaseInsensitive)) continue;
            if (item.id == preferred) row = topics->count();
            auto* entry = new QListWidgetItem(item.title, topics);
            entry->setToolTip(item.site + " · " + item.original);
            entry->setData(Qt::UserRole, i);
        }
        if (topics->count()) topics->setCurrentRow(row);
        display();
    };
    const auto answer = [topics, feedback](int choice) {
        const auto* item = current(topics);
        if (!item) return;
        feedback->setText((choice == item->correct ? QString("答对了。") : QString("再试一次。")) + item->explanation);
    };
    QObject::connect(a, &QPushButton::clicked, dialog, [answer] { answer(0); });
    QObject::connect(b, &QPushButton::clicked, dialog, [answer] { answer(1); });
    QObject::connect(topics, &QListWidget::currentRowChanged, dialog, display);
    QObject::connect(search, &QLineEdit::textChanged, dialog, [filter] { filter({}); });
    QObject::connect(site, &QComboBox::currentIndexChanged, dialog, [filter] { filter({}); });
    QObject::connect(close, &QPushButton::clicked, dialog, &QDialog::reject);
    QObject::connect(original, &QPushButton::clicked, dialog, [topics, feedback] {
        const auto* item = current(topics);
        if (!item) return;
        const QUrl url(item->url);
        if (url.scheme() != "https" || (url.host() != "twhl.info" && url.host() != "www.the303.org") ||
            !QDesktopServices::openUrl(url))
            feedback->setText("无法打开原文。可将鼠标停在原文按钮上查看网址。");
    });
    filter(initial);
    search->setFocus();
    dialog->open();
}
} // namespace gams
