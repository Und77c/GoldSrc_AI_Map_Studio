#include "catalog.h"
#include "bundled_fields.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <cmath>

namespace gams {
namespace {
struct Token {
    QString text;
    int line{};
    bool quoted{};
};
constexpr int maxTokens = 400000;
constexpr int maxBytes = 8 * 1024 * 1024;
Error problem(QString message, const QString& file, int line) {
    return {"fgd.import", std::move(message), QString("%1, line %2").arg(file).arg(line)};
}
Result<QList<Token>> lex(const QString& s, const QString& file) {
    QList<Token> tokens;
    const QString symbols = "@()[]=:,+";
    qsizetype i = 0;
    int line = 1;
    while (i < s.size()) {
        const auto c = s[i];
        if (c.isSpace()) {
            line += c == '\n' || (c == '\r' && (i + 1 == s.size() || s[i + 1] != '\n'));
            ++i;
            continue;
        }
        if (QStringView(s).sliced(i).startsWith(u"//")) {
            while (i < s.size() && s[i] != '\n' && s[i] != '\r')
                ++i;
            continue;
        }
        const auto start = i++;
        if (c == '"') {
            const auto end = s.indexOf('"', i);
            if (end < 0)
                return problem("Unclosed quoted string", file, line);
            const auto value = s.mid(i, end - i);
            tokens.append({value, line, true});
            line += int(value.count('\n'));
            i = end + 1;
        } else if (symbols.contains(c)) {
            tokens.append({QString(c), line});
        } else {
            while (i < s.size() && !s[i].isSpace() && !symbols.contains(s[i]) && s[i] != '"' &&
                   !QStringView(s).sliced(i).startsWith(u"//"))
                ++i;
            tokens.append({s.mid(start, i - start), line});
        }
        if (tokens.size() > maxTokens)
            return problem("FGD token limit exceeded", file, line);
    }
    return tokens;
}
std::optional<FgdBounds> parseSize(const QStringList& values) {
    if (values.size() != 3 && values.size() != 6) return {};
    FgdBounds bounds;
    for (int axis = 0; axis < 3; ++axis) {
        bool ok;
        const float value = values[axis].toFloat(&ok);
        if (!ok || !std::isfinite(value)) return {};
        if (values.size() == 3) {
            bounds.low[axis] = -value * .5f;
            bounds.high[axis] = value * .5f;
        } else {
            bounds.low[axis] = value;
            bounds.high[axis] = values[axis + 3].toFloat(&ok);
        }
        if (!ok || !std::isfinite(bounds.high[axis]) || bounds.low[axis] > bounds.high[axis]) return {};
    }
    return bounds;
}
class Cursor {
  public:
    explicit Cursor(const QList<Token>& tokens) : tokens_(tokens) {}
    bool done() const { return pos_ == tokens_.size(); }
    bool at(QStringView s) const { return !done() && !tokens_[pos_].quoted && tokens_[pos_].text == s; }
    bool take(QStringView s) {
        if (!at(s))
            return false;
        ++pos_;
        return true;
    }
    QString pop() { return done() ? QString() : tokens_[pos_++].text; }
    bool scalar() const {
        return !done() && (tokens_[pos_].quoted || !QString("@()[]=:,+").contains(tokens_[pos_].text));
    }
    int line() const { return done() ? (tokens_.empty() ? 1 : tokens_.last().line) : tokens_[pos_].line; }
    bool readString(QString& text) {
        text = pop();
        while (take(u"+")) {
            if (!scalar()) return false;
            text += pop();
        }
        return true;
    }

  private:
    const QList<Token>& tokens_;
    qsizetype pos_{};
};
} // namespace

class FgdReader {
  public:
    FgdCatalog catalog;
    QString root;
    const FgdCatalog* captions{};
    Result<bool> file(const QString& path) {
        QFileInfo info(path);
        const auto canonical = info.canonicalFilePath();
        const auto relative = QDir(root).relativeFilePath(canonical);
        if (canonical.isEmpty() || relative == ".." || relative.startsWith("../") ||
            QDir::isAbsolutePath(relative))
            return problem("Missing file or include outside the selected directory", path, 1);
        if (active.contains(canonical))
            return problem("Circular @include", path, 1);
        if (seen.contains(canonical))
            return true;
        if (active.size() >= 32 || seen.size() >= 128)
            return problem("FGD include limit exceeded", path, 1);
        seen.insert(canonical);
        active.insert(canonical);
        QFile input(canonical);
        if (!input.open(QIODevice::ReadOnly) || input.size() > maxBytes - totalBytes)
            return problem("Unable to read FGD within import budget", path, 1);
        auto data = input.read(maxBytes - totalBytes + 1);
        if (input.error() != QFile::NoError || data.size() > maxBytes - totalBytes)
            return problem("FGD read failed or exceeded size limit", path, 1);
        totalBytes += data.size();
        auto result =
            parse(data.isValidUtf8() ? QString::fromUtf8(data) : QString::fromLatin1(data), canonical);
        active.remove(canonical);
        return result;
    }
    Result<bool> parse(const QString& source, const QString& path) {
        auto tokens = lex(source, path);
        if (!tokens)
            return tokens.error();
        Cursor c(tokens.value());
        auto fail = [&](QString message) { return problem(message, path, c.line()); };
        while (!c.done()) {
            if (!c.take(u"@"))
                return fail("Expected @class or @include");
            auto kind = c.pop().toLower();
            if (kind == "include") {
                if (root.isEmpty() || !c.scalar())
                    return fail("Relative @include requires a file import");
                auto result = file(QFileInfo(path).dir().filePath(c.pop()));
                if (!result)
                    return result.error();
                continue;
            }
            if (kind != "pointclass" && kind != "solidclass" && kind != "baseclass") {
                catalog.diagnostics_ << "Unsupported FGD directive @" + kind;
                while (!c.done() && !c.at(u"@"))
                    c.pop();
                continue;
            }
            FgdClass cls;
            cls.kind = kind;
            if (!root.isEmpty()) cls.sourceFile = path;
            while (!c.done() && !c.take(u"=")) {
                if (!c.scalar())
                    return fail("Invalid class header");
                const auto helper = c.pop().toLower();
                if (!c.take(u"("))
                    continue;
                int depth = 1;
                QStringList values;
                const bool visual = helper == "studio" || helper == "sprite" || helper == "iconsprite";
                if (visual) {
                    // Empty studio()/sprite() use the entity's model field.
                    const QString asset = c.scalar() ? c.pop() : QString{};
                    cls.visual = FgdVisual{asset, root.isEmpty() ? QString{} : QFileInfo(path).path(), helper};
                }
                while (depth && !c.done()) {
                    if (c.take(u"("))
                        ++depth;
                    else if (c.take(u")"))
                        --depth;
                    else if (c.take(u","))
                        continue;
                    else if (helper == "base" && c.scalar())
                        cls.bases << c.pop().toLower();
                    else if (c.at(u"@"))
                        return fail("Unclosed class helper");
                    else if ((helper == "size" || helper == "color") && values.size() < 7)
                        values << c.pop();
                    else
                        c.pop();
                }
                if (depth)
                    return fail("Unclosed class helper");
                if (helper == "size")
                    cls.bounds = parseSize(values);
                if (helper == "color" && values.size()==3) {
                    std::array<int,3> rgb{};
                    bool valid = true;
                    for (int axis=0; axis<3; ++axis) {
                        bool ok{};
                        rgb[axis] = values.at(axis).toInt(&ok);
                        valid &= ok && rgb[axis]>=0 && rgb[axis]<=255;
                    }
                    if (valid) cls.color = rgb;
                }
            }
            if (!c.scalar())
                return fail("Missing classname");
            cls.name = c.pop();
            if (c.take(u":") && c.scalar() && !c.readString(cls.description))
                return fail("Expected class description after +");
            const FgdClass* translated = nullptr;
            if (captions) {
                const auto found = captions->classes().constFind(cls.name.toLower());
                if (found != captions->classes().cend() && found->kind == kind) {
                    translated = &found.value();
                    cls.description = translated->description;
                }
            }
            if (!c.take(u"["))
                return fail("Missing class field list");
            while (!c.take(u"]")) {
                FgdField f;
                if (!c.scalar())
                    return fail("Expected field name or closing bracket");
                f.key = c.pop();
                if (!c.take(u"(") || !c.scalar())
                    return fail("Expected field type for " + f.key);
                f.type = c.pop().toLower();
                f.origin = cls.name;
                f.sourceFile = cls.sourceFile;
                if (!c.take(u")"))
                    return fail("Unclosed field type");
                int part = 0;
                while (c.take(u":")) {
                    if (c.scalar()) {
                        QString value;
                        if (!c.readString(value)) return fail("Expected field text after +");
                        if (part == 0)
                            f.label = value;
                        if (part == 1)
                            f.defaultValue = value;
                        if (part == 2)
                            f.helpText = value;
                    }
                    ++part;
                }
                if (c.take(u"=")) {
                    if (!c.take(u"["))
                        return fail("Expected option list");
                    while (!c.take(u"]")) {
                        FgdOption option;
                        if (!c.scalar())
                            return fail("Expected option value");
                        option.value = c.pop();
                        if (!c.take(u":") || !c.scalar())
                            return fail("Expected option label");
                        if (!c.readString(option.label)) return fail("Expected option label after +");
                        if (c.take(u":")) {
                            if (!c.scalar())
                                return fail("Expected flag default");
                            option.checked = c.pop() == "1";
                        }
                        f.options.append(option);
                    }
                }
                auto key = f.key.toLower();
                if (translated) {
                    const auto field = translated->fields.constFind(key);
                    if (field != translated->fields.cend() && field->type == f.type) {
                        f.label = field->label;
                        if (!field->helpText.isEmpty()) f.helpText = field->helpText;
                        for (auto& option : f.options)
                            for (const auto& caption : field->options)
                                if (option.value == caption.value) { option.label = caption.label; break; }
                    }
                }
                if (cls.fields.contains(key)) {
                    if (reconcileBundledField(cls, cls.fields[key], f)) continue;
                    f.ambiguous = true;
                    catalog.diagnostics_ << "Duplicate field " + cls.name + "." + f.key;
                }
                cls.fields.insert(key, f);
            }
            const ClassKey key{cls.name.toLower(), kind == "baseclass"};
            auto existing = definitions.find(key);
            if (existing != definitions.end() && existing->sourceFile.startsWith(":/fgd/") &&
                isBundledHLTools(path) && (key.first == "info_compile_parameters" || key.first == "info_texlights")) {
                // Legacy game FGDs describe ZHLT options. Keep their editor icon, not the legacy keys.
                cls.visual = existing->visual;
                cls.bounds = existing->bounds;
                existing.value() = cls;
            } else if (existing != definitions.end())
                catalog.diagnostics_ << "Duplicate class " + cls.name + " (first definition retained)";
            else
                definitions.insert(key, cls);
        }
        return true;
    }
    Result<FgdCatalog> finish() {
        for (auto it = definitions.cbegin(); it != definitions.cend(); ++it) {
            if (!resolve(it.key(), 0))
                return problem("FGD inheritance expansion limit exceeded", it->name, 1);
            const auto& name = it.key().first;
            if (it->kind != "baseclass" || !catalog.classes_.contains(name))
                catalog.classes_.insert(name, it.value());
        }
        addHLToolsFields(catalog.classes_);
        return catalog;
    }

  private:
    // A base (e.g. Light) can share a name with a placeable class (light).
    using ClassKey = QPair<QString, bool>; // normalized name, is base class
    QMap<ClassKey, FgdClass> definitions;
    QSet<QString> active, seen;
    QSet<ClassKey> resolving, resolved, invalid;
    qsizetype totalBytes{}, expanded{};
    bool resolve(const ClassKey& key, int depth) {
        const auto& name = key.first;
        if (resolved.contains(key))
            return true;
        if (depth > 128)
            return false;
        if (resolving.contains(key)) {
            invalid.insert(key);
            catalog.diagnostics_ << "Circular inheritance at " + name;
            return true;
        }
        resolving.insert(key);
        auto& cls = definitions[key];
        auto fields = cls.fields;
        auto bounds = cls.bounds;
        auto visual = cls.visual;
        auto color = cls.color;
        for (const auto& baseName : cls.bases) {
            ClassKey base{baseName, true};
            if (!definitions.contains(base)) base.second = false;
            if (!definitions.contains(base)) {
                catalog.diagnostics_ << name + " has unknown base " + baseName;
                continue;
            }
            if (!resolve(base, depth + 1))
                return false;
            if (invalid.contains(base)) {
                invalid.insert(key);
                continue;
            }
            const auto parent = definitions.constFind(base);
            if (!bounds) bounds = parent->bounds;
            if (!visual) visual = parent->visual;
            if (!color) color = parent->color;
            const auto& inherited = parent->fields;
            for (auto it = inherited.cbegin(); it != inherited.cend(); ++it) {
                if (++expanded > 1000000)
                    return false;
                if (!fields.contains(it.key()))
                    fields.insert(it.key(), it.value());
                else if (cls.fields.contains(it.key()) || fields[it.key()].origin != it->origin || it->ambiguous) {
                    if (cls.sourceFile == parent->sourceFile &&
                        reconcileBundledField(cls, fields[it.key()], it.value()))
                        continue;
                    fields[it.key()].ambiguous = true;
                    catalog.diagnostics_ << "Duplicate inherited field " + name + "." + it.key();
                }
            }
        }
        if (!invalid.contains(key)) {
            cls.fields = std::move(fields);
            cls.bounds = bounds;
            cls.visual = visual;
            cls.color = color;
        }
        resolving.remove(key);
        resolved.insert(key);
        return true;
    }
};
Result<FgdCatalog> FgdCatalog::parse(const QString& source) {
    if (source.size() > maxBytes)
        return problem("FGD size limit exceeded", "FGD", 1);
    FgdReader reader;
    auto result = reader.parse(source, "FGD");
    return result ? reader.finish() : Result<FgdCatalog>(result.error());
}
Result<FgdCatalog> FgdCatalog::read(const QString& path) {
    return readFiles({path});
}
Result<FgdCatalog> FgdCatalog::readFiles(const QStringList& paths, const QMap<QString, QString>& captionFiles) {
    FgdReader reader;
    for (const auto& path : paths) {
        std::optional<FgdCatalog> captions;
        const auto file = captionFiles.constFind(path);
        if (file != captionFiles.cend()) {
            auto translated = read(file.value());
            if (!translated) return translated.error();
            captions = translated.value();
        }
        reader.captions = captions ? &*captions : nullptr;
        reader.root = QFileInfo(path).canonicalPath();
        auto parsed = reader.file(path);
        if (!parsed) return parsed.error();
    }
    return reader.finish();
}
const FgdField* FgdCatalog::field(const QString& classname, const QString& key) const {
    auto cls = classes_.constFind(classname.toLower());
    if (cls == classes_.cend())
        return nullptr;
    auto f = cls->fields.constFind(key.toLower());
    return f == cls->fields.cend() ? nullptr : &f.value();
}
QString FgdField::description(bool chinese) const {
    QStringList parts;
    if (!label.isEmpty())
        parts << label;
    if (defaultValue)
        parts << (chinese ? QStringLiteral("FGD 默认值：") : QStringLiteral("FGD default: ")) + *defaultValue;
    for (const auto& o : options)
        parts << o.value + " = " + o.label + (o.checked ? (chinese ? "（默认勾选）" : " (default on)") : "");
    return parts.join(" | ");
}
QString FgdField::hint(const QString& value) const {
    if (ambiguous)
        return "Conflicting definitions; raw string";
    if (type == "choices") {
        for (const auto& o : options)
            if (o.value == value)
                return {};
        return "Value is outside the FGD choices";
    }
    bool ok = true;
    if (type == "integer" || type == "flags") {
        auto bits = value.toLongLong(&ok);
        if (ok && type == "flags") {
            qint64 known = 0;
            for (const auto& o : options)
                known |= o.value.toLongLong();
            if (bits & ~known)
                return "Contains unlisted flag bits";
        }
    } else if (type == "float" || type == "angle") {
        const auto n = value.toDouble(&ok);
        ok = ok && std::isfinite(n);
    } else if (key.compare("origin", Qt::CaseInsensitive) == 0 || type == "origin" || type == "vector") {
        auto xyz = value.simplified().split(' ', Qt::SkipEmptyParts);
        if (xyz.size() != 3)
            return "Expected three coordinates";
        for (const auto& component : xyz) {
            const auto number = component.toDouble(&ok);
            if (!ok || !std::isfinite(number))
                return "Expected three finite coordinates";
        }
    }
    return ok ? QString() : "Invalid " + type + " value";
}
} // namespace gams
