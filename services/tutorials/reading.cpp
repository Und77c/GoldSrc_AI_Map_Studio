#include "reading.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <algorithm>

namespace gams::tutorials {
namespace {
QJsonObject resource(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}
const QJsonObject& readingIndex() {
    static const auto data = resource(":/tutorials/reading.json");
    return data;
}
QString fold(const QString& value) {
    return value.normalized(QString::NormalizationForm_KC).toCaseFolded().simplified();
}
const QStringList languages{"zh-CN","en","ja","ko","ru"};

QSet<QString> words(const QString& text) {
    static const QRegularExpression pattern(QStringLiteral(R"([\p{Han}\p{Hiragana}\p{Katakana}]+|[\p{Latin}\p{Cyrillic}\p{Hangul}0-9_]+)"));
    static const QSet<QString> common{"the","and","how","for","map","maps","create","make","with",
        "help","want","can","build","this","that","does","what","地图","创建","制作","优化","怎么",
        "如何","一个","一张","一幅","帮我","这张","教程","建议","した","して","する","マッ","ップ","作成"};
    QSet<QString> terms;
    auto matches = pattern.globalMatch(fold(text));
    while (matches.hasNext()) {
        const auto token = matches.next().captured();
        const auto script = token.front().script();
        if (script == QChar::Script_Han || script == QChar::Script_Hiragana || script == QChar::Script_Katakana) {
            // Quantity phrases such as “三种” carry no subject evidence on their own.
            static const QString counts = QStringLiteral("一二两三四五六七八九十几多");
            for (qsizetype i = 0; i + 1 < token.size(); ++i) {
                if (token.at(i + 1) == QChar(u'种') && counts.contains(token.at(i))) continue;
                terms.insert(token.mid(i, 2));
            }
        } else if (token.size() >= 2) {
            terms.insert(token);
        }
    }
    terms.subtract(common);
    return terms;
}
bool matchesPhrase(const QString& question, const QString& phrase) {
    if (phrase.isEmpty()) return false;
    if (question == phrase) return true;
    if (phrase.size() < 2) return false;
    const auto asciiWord = [](QChar ch) {
        return ch.unicode() < 128 && (ch.isLetterOrNumber() || ch == '_');
    };
    qsizetype pos = -1;
    while ((pos = question.indexOf(phrase, pos + 1)) >= 0) {
        const auto end = pos + phrase.size();
        if ((!pos || !asciiWord(phrase.front()) || !asciiWord(question[pos-1])) &&
            (end == question.size() || !asciiWord(phrase.back()) || !asciiWord(question[end]))) return true;
    }
    return false;
}
struct Article {
    QString id, title, url, site, digest, fallback, game;
    int fallbackNumber{};
    QStringList paragraphs, phrases;
    QSet<QString> titleWords, noteWords, sourceTerms;
    QJsonObject text, note, names;
};
struct Library {
    QList<Article> docs;
    QHash<QString,int> frequency;
    Library() {
        const auto& index = readingIndex();
        QHash<QString,QJsonObject> guides;
        for (const auto entry : catalog()["articles"].toArray()) {
            const auto g = entry.toObject();
            guides.insert(g["url"].toString(), g);
        }
        // This private cache consists only of content-addressed article text. Freeze one
        // verified edition per process so a preview and its subsequent request stay identical.
        const auto root = QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation))
                              .filePath("GAMS/tutorial-reading/v1");
        for (const auto entry : catalog()["references"].toArray()) {
            const auto ref = entry.toObject();
            Article a;
            a.url = ref["url"].toString();
            const auto g = guides.value(a.url);
            const auto meta = index[a.url].toObject();
            a.id = g["id"].toString();
            a.game = g["game"].toString();
            a.site = ref["site"].toString();
            a.title = ref["title"].toString();
            a.text = g["text"].toObject();
            a.names = ref["names"].toObject();
            a.note = ref["note"].toObject();
            a.phrases = g["keywords"].toString().split('|', Qt::SkipEmptyParts);
            a.phrases.append(a.title.section(": ", -1));
            for (const auto& lang : languages) {
                a.phrases.append(a.names[lang].toString());
                const auto fields = a.text[lang].toArray();
                if (!fields.isEmpty()) a.phrases.append(fields.first().toString());
                QStringList body{a.note[lang].toString()};
                for (qsizetype i = 1; i < fields.size(); ++i) body.append(fields[i].toString());
                a.noteWords.unite(words(body.join(' ')));
            }
            for (auto& p : a.phrases) {
                p = fold(p);
                a.titleWords.unite(words(p));
            }
            a.phrases.removeAll({});
            a.phrases.removeDuplicates();
            for (const auto term : meta["terms"].toArray()) a.sourceTerms.insert(term.toString());
            a.digest = meta["sha256"].toString();
            a.fallback = meta["excerpt"].toString();
            a.fallbackNumber = meta["paragraph"].toInt();
            QFile file(QDir(root).filePath(a.digest + ".txt"));
            if (a.digest.size() == 64 && file.open(QIODevice::ReadOnly) && file.size() <= 2000000) {
                const auto bytes = file.read(2000001);
                if (QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex() == a.digest.toLatin1())
                    a.paragraphs = QString::fromUtf8(bytes).split("\n\n");
            }
            for (const auto& word : a.titleWords | a.noteWords | a.sourceTerms) ++frequency[word];
            docs.append(std::move(a));
        }
    }
};
const Library& library() {
    static const Library value;
    return value;
}
Reading read(const Article& a, const QString& language, QSet<QString> terms) {
    Reading result;
    result.id = a.id;
    result.url = a.url;
    result.site = a.site;
    result.sourceTitle = a.title;
    result.digest = a.digest;
    result.title = a.names.value(language).toString(a.title);
    const auto fields = a.text.value(language).toArray();
    if (!fields.isEmpty()) result.title = fields.first().toString();
    for (qsizetype i = 1; i < fields.size(); ++i) result.steps.append(fields[i].toString());
    if (result.steps.isEmpty()) result.steps.append(a.note.value(language).toString());
    result.passage = a.fallback;
    result.paragraph = a.fallbackNumber;
    if (a.paragraphs.isEmpty()) return result;

    QSet<QString> english = words(a.title);
    for (const auto value : a.text.value("en").toArray()) english.unite(words(value.toString()));
    int best = -1;
    for (int i = 0; i < a.paragraphs.size(); ++i) {
        const auto& paragraph = a.paragraphs[i];
        if (paragraph.size() < 45) continue;
        const auto vocabulary = words(paragraph);
        const auto score = int((vocabulary & terms).size()*12 + (vocabulary & english).size()*2
                               + (vocabulary & a.sourceTerms).size() + (i+1 == a.fallbackNumber ? 1 : 0));
        if (score > best) {
            best = score;
            result.paragraph = i+1;
        }
    }
    if (result.paragraph >= 1 && result.paragraph <= a.paragraphs.size()) {
        result.fromLocalArticle = true;
        result.passage = a.paragraphs[result.paragraph-1].left(1000);
    }
    return result;
}
} // namespace

const QJsonObject& catalog() {
    static const auto data = resource(":/tutorials/catalog.json");
    return data;
}

QString sourceDigest(const QString& url) {
    return readingIndex().value(url).toObject().value("sha256").toString();
}

bool planningQuestion(const QString& question) {
    const auto q = fold(question);
    static const QStringList intent{"制图","建图","做地图","做一张","做一个","设计","创建","新建","生成","优化","规划","制作",
        "create","design","plan","build","optimiz","optimis","作成","設計","最適化","만들","제작","계획","최적화","созда","создат","оптимиз","спроект","спланир"};
    return std::any_of(intent.cbegin(), intent.cend(), [&](const auto& s){ return q.contains(s); });
}

QList<Reading> study(const QString& question, const QString& language, const QString& selectedClass) {
    const auto q = fold(question);
    if (q.isEmpty()) return {};
    // A meal menu can match menu artwork, and a trip can trigger the generic
    // planning fallback. Selection alone does not turn either into a map task.
    static const QRegularExpression everyday(
        R"(旅行|旅游|出游|行程安排|(?:早餐|午餐|晚餐|一周|下周|本周|今天|明天|每日|每周|食堂)的?菜单|菜单.{0,6}(?:吃什么|怎么安排))");
    static const QRegularExpression mapping(
        R"(地图|制图|建图|关卡|场景|游戏|模组|主菜单|菜单美术|菜单界面|实体|贴图|纹理|goldsrc|gams|func_|trigger_|env_)");
    if (everyday.match(q).hasMatch() && !mapping.match(q).hasMatch()) return {};
    const auto& lib = library();
    QString subject = q;
    static const QStringList fillers{"根据教程","帮我","创建","新建","制作","设计","生成","优化","一张","一个","地图","制图方案"};
    for (const auto& filler : fillers) subject.replace(filler, " ");
    const auto terms = words(subject);
    const bool plan = planningQuestion(q);
    static const QSet<QString> broad{"优化","优化地图","optimize","optimization","最適化","최적화","оптимизац"};
    const auto selected = fold(selectedClass);
    static const QRegularExpression svenName(QStringLiteral(R"(\bsven(?:[\s_-]*co[\s_-]*op)?\b)"),
                                             QRegularExpression::CaseInsensitiveOption);
    const bool sven = svenName.match(q).hasMatch() || q.contains("斯文合作") ||
        q.contains("survival_generic") || q.contains("point_checkpoint") || selected == "point_checkpoint";
    struct Hit { int doc; int score; QSet<QString> covered; };
    QList<Hit> hits;
    for (int i = 0; i < lib.docs.size(); ++i) {
        const auto& a = lib.docs[i];
        if (a.game == "svencoop" && !sven) continue;
        int phraseScore = 0, score = 0;
        QSet<QString> covered;
        for (const auto& phrase : a.phrases) {
            if (!broad.contains(phrase) && matchesPhrase(q, phrase)) {
                phraseScore = std::max(phraseScore, 50 + int(std::min<qsizetype>(phrase.size(), 35)));
                covered.unite(words(phrase));
                covered.insert(phrase);
            }
        }
        for (const auto& term : terms) {
            if (broad.contains(term)) continue;
            const int rarity = lib.frequency.value(term);
            if (!rarity || rarity > lib.docs.size()/2) continue;
            int weight = a.titleWords.contains(term) ? 8 : a.sourceTerms.contains(term) ? 6 : a.noteWords.contains(term) ? 2 : 0;
            if (weight) {
                score += weight + std::min(5, 35 / rarity);
                covered.insert(term);
            }
        }
        // Selection helps resolve broad requests. A map field is never a command or a new task.
        const bool useSelection = !selected.isEmpty() && selected != "worldspawn" &&
                                  (plan || q.contains("选中") || q.contains("选区") || q.contains("selected"));
        if (useSelection && (a.sourceTerms.contains(selected) || a.titleWords.contains(selected))) {
            score += 12;
            covered.insert(selected);
        }
        score += phraseScore;
        if (score >= 9) hits.append({i, score + (a.id.isEmpty() ? 0 : 5), covered});
    }
    std::stable_sort(hits.begin(), hits.end(), [](const auto& x, const auto& y){ return x.score > y.score; });
    QList<Reading> readings;
    QSet<QString> used;
    for (const auto& hit : hits) {
        if (readings.size() >= 3 || hit.score < hits.first().score/3) break;
        if ((hit.covered - used).isEmpty()) continue;
        readings.append(read(lib.docs[hit.doc], language, terms | QSet<QString>{selected}));
        used.unite(hit.covered);
    }
    if (readings.isEmpty() && plan) {
        const bool performanceOnly = std::any_of(broad.cbegin(), broad.cend(), [&](const auto& w){return q.contains(w);})
            && !q.contains("创建") && !q.contains("建图") && !q.contains("create") && !q.contains("design");
        const QStringList defaults = performanceOnly ? QStringList{"visibility","compile","hint"}
                                                     : QStringList{"In the Beginning","compile","visibility"};
        for (const auto& target : defaults) {
            for (const auto& a : lib.docs) {
                if (a.id == target || a.title == target) {
                    readings.append(read(a, language, terms));
                    break;
                }
            }
        }
    }
    return readings;
}

} // namespace gams::tutorials
