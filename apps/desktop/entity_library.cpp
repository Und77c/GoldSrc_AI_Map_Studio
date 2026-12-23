#include "entity_library.h"
#include "core/map_core/entity_link.h"
#include "core/map_core/entity_index.h"
#include "ui_language.h"
#include <QRegularExpression>
#include <QStandardPaths>

namespace gams {
QString defaultShapeLibraryDirectory() {
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath("shape-library");
}

ShapeLibrary entityKitLibrary(const QString& shapeLibraryDirectory) {
    const QDir root(shapeLibraryDirectory.isEmpty() ? defaultShapeLibraryDirectory() : shapeLibraryDirectory);
    return ShapeLibrary{QDir(root.filePath("entities"))};
}

namespace {
const QByteArray world = "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n";
Error invalid(QString why) { return {"kit.invalid", std::move(why), "MAP"}; }
using Fields = QList<QPair<QByteArray, QByteArray>>;
using Position = std::array<double, 3>;
constexpr int bases[] = {10, 10, 6, 10, 6}; // tenths through tens of minutes

struct Template {
    QByteArray bytes = world;
    int points{};
    std::optional<Error> error;

    void entity(const QByteArray& type, const Fields& fields, QByteArray body = {}) {
        bytes += "{\n\"classname\" \"" + type + "\"\n";
        for (const auto& [key, value] : fields)
            bytes += '"' + key + "\" \"" + value + "\"\n";
        if (body.isEmpty()) {
            // Spread logic over a small service panel, away from the visible digits.
            const auto x = (points % 16 - 8) * 8, z = (points / 16) * 8;
            body = "\"origin\" \"" + QByteArray::number(x) + " 32 " + QByteArray::number(z) + "\"\n";
            ++points;
        }
        bytes += body + "}\n";
    }

    void box(const QByteArray& type, const Fields& fields, Position low, Position high,
             const QString& texture) {
        MapDraft draft(MapDocument::parse(world).value());
        const auto result = draft.addBox(low, high, texture);
        if (!result) {
            error = result.error();
            return;
        }
        const auto& doc = draft.document();
        entity(type, fields, doc.view(doc.entities().first().brushes.first().span).toByteArray() + '\n');
    }

    void buttons() {
        const QByteArray names[] = {"start", "stop", "reset"};
        for (int i = 0; i < 3; ++i) {
            const auto& name = names[i];
            const double x = (i - 1) * 64;
            box("func_button",
                {{"targetname", name + "_button"},
                 {"target", name},
                 {"spawnflags", "1"},
                 {"wait", "1"},
                 {"speed", "100"}},
                {x, -8, 0}, {x + 32, 0, 32}, "GAMS_" + QString::fromLatin1(name.toUpper()));
        }
    }

    void relay(QByteArray name, QByteArray target, bool on = true, QByteArray delay = "0") {
        Fields fields{{"targetname", name}, {"triggerstate", on ? "1" : "0"}, {"delay", delay}};
        if (!target.isEmpty())
            fields.append({"target", target});
        entity("trigger_relay", fields);
    }

    void controller() {
        // Shutdown disconnects both pending events. Wait out the previous 0.1 s pulse before rearming.
        auto route = [&](QByteArray event, QByteArray relayName, QByteArray dest = {}) {
            Fields fields{{"targetname", event}, {"target", relayName}};
            if (!dest.isEmpty())
                fields.append({"m_iszNewTarget", dest});
            entity("trigger_changetarget", fields);
        };
        entity("multi_manager", {{"targetname", "reset"}, {"stop", "0"}, {"clear", "0.01"}});
        route("stop", "loop");
        route("stop", "launch");
        route("start", "loop");
        route("start", "launch", "run");
        relay("start", "clear");
        relay("start", "launch", true, "0.12");
        relay("launch", {});
        route("run", "loop", "step");
        relay("run", "step");
        relay("loop", {});
        relay("step", "loop", true, "0.1");
        relay("step", "count0");
        for (int i = 0; i < 5; ++i) {
            const auto place = QByteArray::number(i);
            const auto count = "count" + place;
            const auto zero = "zero" + place;
            const auto display = "d" + place + "_";
            entity("game_counter_set", {{"targetname", zero}, {"target", count}, {"frags", "0"}});
            relay("clear", zero);
            for (int n = 1; n <= bases[i]; ++n) {
                const auto current = QByteArray::number(n % bases[i]);
                const auto show = "show" + place + "_" + current;
                entity("game_counter",
                       {{"targetname", count}, {"health", QByteArray::number(n)}, {"target", show}});
                relay(show, display + QByteArray::number(n - 1), false);
                relay(show, display + current);
                relay("clear", display + current, current == "0");
                if (n == bases[i]) {
                    // Reset only after all same-name counters received the carry.
                    relay(show, zero, true, "0.04");
                    if (i < 4)
                        relay(show, "count" + QByteArray::number(i + 1));
                }
            }
        }
    }

    void digits(const KitOptions& options) {
        const auto pattern = options.pattern.isEmpty() ? digitPattern(options.sprites) : options.pattern;
        static const QRegularExpression sprite(R"(\Asprites/(?:[A-Za-z0-9_-]+/)*[A-Za-z0-9_-]+\.spr\z)");
        for (int i = 0; i < 5; ++i) {
            // Align front faces to 32 x 64 texture boundaries. Leave a gap between groups.
            constexpr int positions[] = {96, 32, 0, -64, -96};
            const double x = positions[i];
            for (int n = 0; n < bases[i]; ++n) {
                const auto asset = QString(pattern).replace('#', QString::number(n));
                if (pattern.count('#') != 1 ||
                    (options.sprites ? asset.size() > 63 || !sprite.match(asset).hasMatch()
                                     : !validBrushTexture(asset))) {
                    error = invalid(
                        uiText("保留一个 # 代表数字。纹理名最多 15 个字符，SPR 使用 sprites/ 下的相对路径。"));
                    return;
                }
                const auto name = "d" + QByteArray::number(i) + "_" + QByteArray::number(n);
                if (options.sprites) {
                    entity("env_sprite",
                           {{"targetname", name},
                            {"model", asset.toLatin1()},
                            {"scale", "1"},
                            {"framerate", "0"},
                            {"renderamt", "255"},
                            {"spawnflags", n ? "0" : "1"}},
                           "\"origin\" \"" + QByteArray::number(int(x) + 16) + " -2 96\"\n");
                } else {
                    box("func_wall_toggle", {{"targetname", name}, {"spawnflags", n ? "1" : "0"}}, {x, -4, 64},
                        {x + 32, 0, 128}, asset);
                }
            }
        }
    }
};

QSet<QByteArray> definedNames(const MapDocument& doc) {
    QSet<QByteArray> result;
    for (const auto& owner : doc.entities())
        for (const auto& p : owner.pairs) {
            const auto key = doc.view(p.key).toByteArray().toLower();
            if (key == "targetname" || key == "globalstate" || key == "globalname") {
                const auto value = doc.view(p.value).toByteArray();
                if (!value.isEmpty())
                    result.insert(value);
            }
        }
    return result;
}

// Built-ins share public ports across separate placements. Saved sets keep external references intact.
Result<PreparedKit> bindKit(const MapDocument& destination, const QByteArray& bytes,
                            const KitOptions& options, bool strip = false, const FgdCatalog* catalog = nullptr) {
    auto parsed = MapDocument::parse(bytes);
    if (!parsed)
        return parsed.error();
    const auto& doc = parsed.value();
    auto names = definedNames(doc);
    auto occupied = strip ? QSet<QByteArray>{} : definedNames(destination);
    if (catalog || options.kit == EntityKit::Saved) {
        auto includeCustom = [&](const MapDocument& document, QSet<QByteArray>& set, bool references) {
            MapDraft draft(document);
            for (int row = 0; row < document.entities().size(); ++row) {
                const int id = draft.entityIdAt(row);
                const auto cls = draft.firstValue(id, "classname");
                for (const auto& p : document.entities()[row].pairs) {
                    const auto key = draft.display(p.key);
                    const auto role = EntityIndex::role(key,draft.display(p.value),catalog ? catalog->field(cls,key) : nullptr);
                    if (role == EntityIndex::Definition || (references && (role == EntityIndex::Reference ||
                        (cls=="trigger_changetarget" && key.compare("m_iszNewTarget",Qt::CaseInsensitive)==0) ||
                        (key=="netname" && cls.startsWith("func_door")) ||
                        (key=="message" && (cls=="path_corner" || cls=="path_track")))))
                        set.insert(document.view(p.value).toByteArray());
                }
                if (references)
                    for (const auto& output : managerOutputs(draft,id))
                        set.insert(document.view(document.entities()[row].pairs[output.row].key).toByteArray().split('#').first());
            }
        };
        if (catalog) includeCustom(doc,names,false);
        // A saved group must not activate an unrelated, previously dangling
        // output. Built-in timer parts intentionally share named ports.
        if (!strip) includeCustom(destination,occupied,options.kit==EntityKit::Saved);
    }
    auto prefix = options.prefix.toLatin1();
    MapReplacements changes;
    QByteArray stem;
    // Only undo the library's own prefix on internal names. External ports
    // stay literal, including the timer's separately placed components.
    QSet<QByteArray> reserved = names;
    QList<QPair<MapSpan,bool>> fields;
    auto collect = [&](MapSpan span, bool output = false) {
        fields.append({span,output});
        if (strip || options.kit==EntityKit::Saved) {
            const auto raw = doc.view(span).toByteArray();
            const auto name = output ? raw.split('#').first() : raw;
            if (strip) reserved.insert(name);
            else if (!names.contains(name)) occupied.insert(name);
        }
    };
    auto replace = [&](MapSpan span, bool output) {
        auto value = doc.view(span).toByteArray();
        auto name = output ? value.split('#').first() : value;
        if (name.isEmpty() || (options.kit == EntityKit::Saved && !names.contains(name))) return;
        if (strip) {
            if (name.startsWith(stem) && name.size() > stem.size() && !reserved.contains(name.mid(stem.size())))
                changes.insert(span.begin, {span, value.mid(stem.size())});
        } else changes.insert(span.begin, {span, stem + value});
    };
    MapDraft source(doc);
    for (int row = 1; row < doc.entities().size(); ++row) {
        const auto& pairs = doc.entities()[row].pairs;
        const int id = source.entityIdAt(row);
        const auto cls = source.firstValue(id, "classname");
        for (const auto& p : pairs) {
            const auto key = doc.view(p.key).toByteArray().toLower();
            if (key == "targetname" || key == "target" || key == "master" || key == "killtarget" ||
                key == "m_isznewtarget" || key == "globalstate" || key == "globalname" ||
                (key == "netname" && cls.startsWith("func_door")) ||
                (key == "message" && (cls == "path_corner" || cls == "path_track")) ||
                (catalog && EntityIndex::role(source.display(p.key), source.display(p.value),
                                               catalog->field(cls,source.display(p.key))) != EntityIndex::None))
                collect(p.value);
        }
        for (const auto& output : managerOutputs(source, id))
            collect(pairs[output.row].key, true);
    }
    for (int suffix = 2; std::any_of(names.cbegin(), names.cend(),
                                     [&](const auto& name) { return occupied.contains(prefix + "_" + name); });
         ++suffix)
        prefix = options.prefix.toLatin1() + "_" + QByteArray::number(suffix);
    stem = prefix + "_";
    for (const auto& [span, output] : fields) replace(span, output);
    auto rewritten = rewriteMapSpans(bytes, 0, changes);
    if (!rewritten)
        return rewritten.error();
    auto clip = BrushClipboard::readAssembly(rewritten.value());
    if (!clip)
        return clip.error();
    return PreparedKit{clip.value(), QString::fromLatin1(prefix), int(doc.entities().size()) - 1};
}
} // namespace

Result<BrushClipboard> kitForStorage(const BrushClipboard& clip, const QString& prefix, const FgdCatalog& catalog) {
    const auto doc = MapDocument::parse(clip.bytes());
    if (!doc) return doc.error();
    const auto stored = bindKit(doc.value(), clip.bytes(), {EntityKit::Saved,prefix}, true, &catalog);
    if (!stored) return stored.error();
    return stored.value().clip;
}

Result<BrushClipboard> captureKit(const MapDraft& draft, const BrushKeys& keys, const QSet<int>& points) {
    auto bytes = world;
    if (!keys.isEmpty()) {
        auto clip = BrushClipboard::capture(draft, keys);
        if (!clip)
            return clip.error();
        bytes = clip.value().bytes();
    }
    const auto& doc = draft.document();
    int found = 0;
    for (int row = 0; row < doc.entities().size(); ++row) {
        const auto id = draft.entityIdAt(row);
        if (!points.contains(id))
            continue;
        const auto& e = doc.entities()[row];
        if (!draft.editable(id) || !e.brushes.isEmpty() || draft.firstValue(id, "classname") == "worldspawn")
            return invalid(uiText("草稿已改变，请重新选择固体。"));
        bytes += doc.view(e.span).toByteArray() + '\n';
        ++found;
    }
    if (found != points.size())
        return invalid(uiText("草稿已改变，请重新选择固体。"));
    return BrushClipboard::readAssembly(bytes);
}

Result<PreparedKit> prepareKit(const MapDocument& destination, const KitOptions& options,
                               const QByteArray& saved, const FgdCatalog* catalog) {
    static const QRegularExpression valid(R"(\A[A-Za-z0-9_]{1,24}\z)");
    if (!valid.match(options.prefix).hasMatch())
        return invalid(uiText("前缀可用 1–24 个英文字母、数字或下划线。"));
    if (options.kit == EntityKit::Saved)
        return bindKit(destination, saved, options, false, catalog);
    Template t;
    if (options.kit == EntityKit::Timer || options.kit == EntityKit::Buttons)
        t.buttons();
    if (options.kit == EntityKit::Timer || options.kit == EntityKit::Controller)
        t.controller();
    if (options.kit == EntityKit::Timer || options.kit == EntityKit::Display)
        t.digits(options);
    if (options.kit == EntityKit::Healing) {
        if (options.healing < 1 || options.healing > 10000)
            return invalid(uiText("加血量"));
        t.box("trigger_multiple", {{"target", "heal"}, {"wait", "1"}}, {-32, -32, 0}, {32, 32, 8},
              "AAATRIGGER");
        t.box("func_door",
              {{"targetname", "heal"},
               {"dmg", QByteArray::number(-options.healing)},
               {"angles", "90 0 0"},
               {"speed", "10000"},
               {"wait", "0.1"},
               {"lip", "-32"},
               {"rendermode", "2"},
               {"renderamt", "0"}},
              {-32, -32, 80}, {32, 32, 88}, "AAATRIGGER");
    }
    if (t.error)
        return *t.error;
    return bindKit(destination, t.bytes, options);
}
} // namespace gams
