#include "bundled_fields.h"
#include <algorithm>
#include <utility>

namespace gams {
namespace {
bool equalOptions(const FgdField& a, const FgdField& b) {
    return std::equal(a.options.cbegin(), a.options.cend(), b.options.cbegin(), b.options.cend(),
                      [](const auto& x, const auto& y) {
                          return x.value == y.value && x.label == y.label && x.checked == y.checked;
                      });
}

bool mergeFlags(const QString& game, const QString& entity, FgdField& current, const FgdField& incoming) {
    // A counter receives signals, not touch events. Tripmines use their own arming flag.
    if ((entity == "trigger_counter" && incoming.origin == "Trigger") ||
        (entity == "monster_tripmine" && incoming.origin == "Monster"))
        return true;

    auto options = current.options;
    for (const auto& item : incoming.options) {
        const auto match = std::find_if(options.begin(), options.end(), [&](const auto& opt) {
            return opt.value == item.value;
        });
        if (match == options.end()) {
            options.append(item);
        } else if (match->label != item.label || match->checked != item.checked) {
            if (game == "dod" && entity == "monster_allied_barney" && item.value == "2048" &&
                incoming.origin == "TalkMonster") {
                // This bit reverses the default player relationship. Barney starts friendly.
                *match = item;
            } else if (current.origin.toLower() != entity ||
                       !(entity == "trigger_push" || entity == "monster_generic" ||
                         entity == "monster_apache" || entity == "monster_op4loader" ||
                         (game == "cs-cz-ds" && (entity == "func_button" || entity == "monstermaker")) ||
                         (game == "thdm" && match->label == "TH_NOZAP"))) {
                return false;
            }
        }
    }
    // Keep the entity's own controls first, then append inherited controls.
    current.options = std::move(options);
    return true;
}

bool selectField(const QString& game, const QString& entity, FgdField& a, const FgdField& b) {
    const auto key = a.key.toLower();
    if (key == "spawnflags" && a.type == "flags" && b.type == "flags")
        return mergeFlags(game, entity, a, b);
    if (a.type == b.type && a.defaultValue == b.defaultValue && equalOptions(a, b) &&
        a.label.compare(b.label, Qt::CaseInsensitive) == 0)
        return true;

    // The same OP4 class lists 100 and 50. Neither is a reliable implicit value.
    if (game == "op4" && entity == "func_plat" && key == "speed" && a.origin == b.origin) {
        a.defaultValue.reset();
        return true;
    }
    if (game == "cs-cz-ds") {
        if (key == "target" && (a.origin == "Breakable" || b.origin == "Breakable")) {
            if (b.origin == "Breakable") a = b;
            return true;
        }
        if (key == "skin" && b.origin == "Func2") return a.type == "choices";
        if (key == "netname" && b.origin == "Netname") return a.type == b.type;
    }
    if (game == "tfc" && a.origin == "Door2" && (key == "message" || key == "health"))
        return true;
    if (game == "half-life" && a.origin == "Breakable" && key == "delay") return true;

    // Class-specific settings take priority over the generic templates in these FGDs.
    if (a.origin.toLower() != entity || a.origin == b.origin) return false;
    if (game == "cs-cz-ds")
        return key == "skin" || key == "health" || key == "lightmultiplier" || key == "delay" ||
               key == "target" || key == "netname" || key == "style";
    if (game == "half-life") return key == "zhlt_noclip" || key == "_minlight" || key == "body";
    if (game == "spirit")
        return key == "model" || key == "health" || key == "rendercolor" || key == "targetname";
    if (game == "dod") return entity == "aiscripted_sequence" && key == "target";
    if (game == "thdm") return key == "target" || key == "targetname";
    if (game == "tfc") return key == "health" || key == "count";
    return false;
}
} // namespace

void addHLToolsFields(QMap<QString, FgdClass>& classes) {
    // Extend only the bundled game classes. Keep explicit game fields and user FGDs intact.
    const auto& catalog = std::as_const(classes);
    const auto model = catalog.constFind("hltoolsmodel");
    if (model == catalog.cend() || !isBundledHLTools(model->sourceFile)) return;
    for (auto it = classes.begin(); it != classes.end(); ++it) {
        if (!it->sourceFile.startsWith(":/fgd/")) continue;
        QString base;
        if (it.key() == "worldspawn") base = "hltoolsworld";
        else if (it->kind == "solidclass") base = "hltoolsmodel";
        else if (it.key() == "light_environment") base = "hltoolssky";
        else if (it.key() == "light" || it.key() == "light_spot") base = "hltoolsemitter";
        else continue;
        const auto extra = catalog.constFind(base);
        if (extra == catalog.cend() || !isBundledHLTools(extra->sourceFile)) continue;
        for (auto f = extra->fields.cbegin(); f != extra->fields.cend(); ++f) {
            // Old ZHLT flags offer 1/3/5 and omit the HLTools face-only combination (2 | 8).
            if (!it->fields.contains(f.key()) || f.key() == "zhlt_lightflags")
                it->fields.insert(f.key(), f.value());
        }
    }
}

bool reconcileBundledField(const FgdClass& owner, FgdField& current, const FgdField& incoming) {
    if (!owner.sourceFile.startsWith(":/fgd/") || current.ambiguous || incoming.ambiguous) return false;
    const auto game = owner.sourceFile.section('/', -1).chopped(4);
    if (!selectField(game, owner.name.toLower(), current, incoming)) return false;
    current.reconciled = true;
    return true;
}
} // namespace gams
