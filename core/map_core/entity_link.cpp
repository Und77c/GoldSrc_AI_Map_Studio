#include "entity_link.h"
#include <cmath>

namespace gams {
namespace {
const QStringList brushSources{"func_button",  "func_rot_button",  "button_target",
                               "trigger_once", "trigger_multiple", "trigger_hurt"};
Error invalid(QString message) { return {"map.connect", std::move(message), "MAP"}; }

bool managerProperty(const QString& key) {
    static const QSet<QString> properties{"classname", "origin", "targetname", "spawnflags", "angles", "angle",
        "wait", "target", "globalname", "model", "message", "health", "speed", "renderamt", "rendercolor",
        "renderfx", "rendermode", "skin", "effects", "scale", "framerate", "frame", "_minlight"};
    return properties.contains(key.toLower());
}

// Find the existing field even if its value is empty. Replacing it keeps its ID and comments.
Result<int> fieldRow(const MapDraft& d, int id, const QString& key) {
    const auto& pairs = d.document().entities()[d.rowOfEntity(id)].pairs;
    int found = -1;
    for (int i = 0; i < pairs.size(); ++i) {
        if (d.display(pairs[i].key) != key)
            continue;
        if (found >= 0)
            return invalid(QString("该实体有多个 %1 字段，请先在实体属性中合并。").arg(key));
        found = i;
    }
    return found;
}
} // namespace
QString managerOutputTarget(const QString& key) {
    return managerProperty(key) ? QString{} : key.section('#', 0, 0);
}
QList<ManagerOutput> managerOutputs(const MapDraft& d, int manager) {
    QList<ManagerOutput> outputs;
    const auto row = d.rowOfEntity(manager);
    if (row < 0 || d.firstValue(manager, "classname") != "multi_manager")
        return outputs;
    const auto& pairs = d.document().entities()[row].pairs;
    for (int i = 0; i < pairs.size(); ++i) {
        const QString key = d.display(pairs[i].key);
        const auto target = managerOutputTarget(key);
        if (!target.isEmpty())
            outputs.append(ManagerOutput{i, key, target, d.display(pairs[i].value)});
    }
    return outputs;
}
const QStringList& bindableBrushClasses() {
    static const QStringList classes = QStringList{"func_wall", "func_door", "func_illusionary", "func_door_rotating"} + brushSources;
    return classes;
}
const QStringList& pointTriggerClasses() {
    static const QStringList classes{"trigger_relay", "trigger_auto", "trigger_counter", "multi_manager", "multisource"};
    return classes;
}
int triggerCounterCount(const QString& value) {
    if (value.trimmed().isEmpty())
        return defaultCounterCount;
    bool ok;
    const int count = value.toInt(&ok);
    if (!ok || count < 0)
        return 0;
    return count == 0 ? defaultCounterCount : count;
}
Result<bool> setTriggerCounterCount(MapDraft& d, quint64 revision, int id, int count) {
    if (revision != d.revision() || !d.editable(id) || d.firstValue(id, "classname") != "trigger_counter" ||
        !d.document().entities()[d.rowOfEntity(id)].brushes.isEmpty())
        return invalid("请重新选择当前草稿的 trigger_counter。");
    if (count < 1)
        return invalid("触发次数必须是正整数。");
    const auto row = fieldRow(d, id, "count");
    if (!row)
        return row.error();
    if (count == triggerCounterCount(d.firstValue(id, "count")))
        return false;
    if (row.value() < 0)
        return d.apply(revision, {{PairAction::Append, id, 0, "count", QString::number(count)}});
    return d.apply(revision, {{PairAction::Set, id, d.pairId(id, row.value()), "count", QString::number(count)}});
}
std::optional<double> triggerAutoDelay(const QString& value) {
    if (value.trimmed().isEmpty())
        return 0.0;
    bool ok;
    const double seconds = value.toDouble(&ok);
    if (!ok || !std::isfinite(seconds) || seconds < 0)
        return {};
    return seconds;
}
Result<bool> setTriggerAutoDelay(MapDraft& d, quint64 revision, int id, const QString& value) {
    if (revision != d.revision() || !d.editable(id) || d.firstValue(id, "classname") != "trigger_auto" ||
        !d.document().entities()[d.rowOfEntity(id)].brushes.isEmpty())
        return invalid("请重新选择当前草稿的 trigger_auto。");
    const auto delay = value.trimmed();
    const auto seconds = triggerAutoDelay(delay);
    if (delay.isEmpty() || !seconds)
        return invalid("请输入大于或等于 0 的秒数，例如 2 或 0.5。");
    const auto row = fieldRow(d, id, "delay");
    if (!row)
        return row.error();
    if (seconds == triggerAutoDelay(d.firstValue(id, "delay")))
        return false;
    if (row.value() < 0)
        return d.apply(revision, {{PairAction::Append, id, 0, "delay", delay}});
    return d.apply(revision, {{PairAction::Set, id, d.pairId(id, row.value()), "delay", delay}});
}
bool DoorConnection::validFor(const MapDraft& d) const {
    if (source == door || !d.editable(door))
        return false;
    const auto& to = d.document().entities()[d.rowOfEntity(door)];
    return to.region == MapRegion::Known && accepts(d, source, d.firstValue(door, "classname"), !to.brushes.isEmpty());
}
bool DoorConnection::accepts(const MapDraft& d, int source, const QString& destination, bool solid) {
    if (!d.editable(source)) return false;
    const auto& from = d.document().entities()[d.rowOfEntity(source)];
    if (from.region != MapRegion::Known) return false;
    const auto type = d.firstValue(source, "classname");
    if (((type == "trigger_auto" || type == "trigger_relay") && destination == "multi_manager") ||
        (type == "multi_manager" && (destination == "trigger_relay" || destination == "multi_manager" ||
                                     destination == "multisource")))
        return from.brushes.isEmpty() && !solid;
    if (destination == "trigger_counter" || destination == "trigger_relay" ||
        destination == "multi_manager" || destination == "multisource")
        return !solid && !from.brushes.isEmpty() && brushSources.contains(type);
    if (!solid || (destination != "func_door" && destination != "func_door_rotating"))
        return false;
    return from.brushes.isEmpty() ? pointTriggerClasses().contains(type) : brushSources.contains(type);
}
Result<ConnectionPlan> DoorConnection::plan(const MapDraft& d, quint64 expectedRevision,
                                             std::optional<QString> managerDelay) const {
    if (expectedRevision != d.revision() || !validFor(d))
        return invalid("请按信号方向选择实体，例如按钮 → 计数器，或计数器 → 门。");
    auto input = fieldRow(d, door, "targetname");
    if (!input)
        return input.error();
    auto name = d.firstValue(door, "targetname");
    const bool generate = name.trimmed().isEmpty();
    QSet<QString> occupied;
    for (int row = 0; row < d.document().entities().size(); ++row) {
        for (const auto& p : d.document().entities()[row].pairs) {
            const auto key = d.display(p.key), value = d.display(p.value);
            if (generate) {
                // Include unresolved references and multi_manager outputs (stored as keys).
                occupied.insert(value.toCaseFolded());
                occupied.insert(key.section('#', 0, 0).toCaseFolded());
            } else if (d.entityIdAt(row) != door && key == "targetname" && value == name) {
                return invalid(QString("另一个实体也叫「%1」。请给目标实体单独命名后再连接。").arg(name));
            }
        }
    }
    if (generate) {
        int suffix = 1;
        const auto type = d.firstValue(door, "classname");
        QString prefix = "door_";
        if (type == "multi_manager")
            prefix = "manager_";
        else if (type == "trigger_counter")
            prefix = "counter_";
        else if (type == "trigger_relay")
            prefix = "relay_";
        else if (type == "multisource")
            prefix = "multisource_";
        do {
            name = prefix + QString::number(suffix++);
        } while (occupied.contains(name));
    }
    QList<PairEdit> edits;
    auto assign = [&](int id, int row, const QString& key) {
        if (row < 0)
            edits.append({PairAction::Append, id, 0, key, name});
        else if (d.firstValue(id, key) != name)
            edits.append({PairAction::Set, id, d.pairId(id, row), key, name});
    };
    if (generate)
        assign(door, input.value(), "targetname");
    if (d.firstValue(source, "classname") == "multi_manager") {
        if (name.contains('#'))
            return invalid("目标名称中的 # 用于区分重复输出，请先修改目标名称。");
        const auto outputs = managerOutputs(d, source);
        const ManagerOutput* existing = nullptr;
        for (int i = 0; i < outputs.size(); ++i) {
            const auto& output = outputs[i];
            if (output.target == name) {
                if (i >= maxManagerOutputs)
                    return invalid("这条输出排在前 16 条之后，请先在管理器属性中整理输出。");
                if (existing)
                    return invalid("此目标已有多条定时输出，请在管理器的实体属性中选择要修改的条目。");
                existing = &output;
            }
        }
        if (!existing && outputs.size() >= maxManagerOutputs)
            return invalid("GoldSrc 的一个 multi_manager 最多执行 16 条输出。");
        const auto delay = managerDelay.value_or(existing ? existing->delay : QStringLiteral("0")).trimmed();
        bool ok;
        const auto seconds = delay.toFloat(&ok);
        if (!ok || !std::isfinite(seconds) || seconds < 0)
            return invalid("请输入大于或等于 0 的有限秒数，例如 1.5。");
        if (!existing) {
            // A suffix keeps a door named e.g. "origin" distinct from the entity property.
            const auto key = managerProperty(name) ? name + "#1" : name;
            edits.append({PairAction::Append, source, 0, key, delay});
        } else if (existing->delay != delay) {
            edits.append({PairAction::Set, source, d.pairId(source, existing->row), existing->key, delay});
        }
    } else {
        auto output = fieldRow(d, source, "target");
        if (!output)
            return output.error();
        assign(source, output.value(), "target");
    }
    return ConnectionPlan{name, std::move(edits)};
}
Result<QString> DoorConnection::apply(MapDraft& d, quint64 expectedRevision, std::optional<QString> managerDelay) const {
    const auto proposed = plan(d, expectedRevision, std::move(managerDelay));
    if (!proposed) return proposed.error();
    auto result = d.apply(expectedRevision, proposed.value().changes);
    if (!result)
        return result.error();
    return proposed.value().name;
}

Result<bool> MapDraft::removeGraphEntity(quint64 expected, int id, bool keepBrushes,
                                         const QList<PairEdit>& references) {
    return removeGraphEntities(expected, {id}, keepBrushes, references);
}

PointFields pointCreationFields(const QString& type, const QString& origin) {
    PointFields fields{{"classname", type}, {"origin", origin}};
    if (type == "trigger_relay" || type == "trigger_auto")
        fields.emplaceBack("delay", "0");
    if (type == "trigger_counter")
        fields.emplaceBack("count", QString::number(defaultCounterCount));
    return fields;
}

Result<int> MapDraft::createGraphEntity(quint64 expected, const QString& type, const QString& origin,
                                        const BrushKeys& brushes, std::optional<int> sender) {
    if (expected != revision() || type.trimmed().isEmpty() || type.compare("worldspawn", Qt::CaseInsensitive) == 0)
        return invalid("请重新选择当前草稿中的实体类型。");
    const bool solid = !brushes.isEmpty();
    if (solid != bindableBrushClasses().contains(type.toLower()))
        return invalid("固体实体需要绑定已有的世界固体。");
    if (sender) {
        if (!DoorConnection::accepts(*this, *sender, type, solid))
            return invalid("这两个实体不能按此方向连接。");
        if (firstValue(*sender, "classname") != "multi_manager" && !firstValue(*sender, "target").isEmpty())
            return invalid("请先断开原连接。");
    }
    auto staged = forkForBrushEdit();
    int id;
    if (solid) {
        for (const auto& key : brushes)
            if (firstValue(key.first, "classname") != "worldspawn")
                return invalid("请选择世界固体。");
        auto result = staged->convertBrushes(brushes, type);
        if (!result) return result.error();
        id = result.value().cbegin()->first;
    } else {
        const auto coordinates = origin.simplified().split(' ');
        if (coordinates.size() != 3) return invalid("请输入三个坐标。");
        for (const auto& component : coordinates) {
            bool ok = false;
            const auto value = component.toFloat(&ok);
            if (!ok || !std::isfinite(value)) return invalid("坐标无效。");
        }
        auto result = staged->createPoint(expected, pointCreationFields(type, coordinates.join(' ')));
        if (!result) return result.error();
        id = result.value();
    }
    if (sender) {
        const auto linked = DoorConnection{*sender, id}.apply(*staged, staged->revision());
        if (!linked) return linked.error();
    }
    nextEntityId_ = staged->nextEntityId_;
    publish(std::move(staged->current_), staged->nextId_, solid ? "convert_brush" : "create_point");
    return id;
}
} // namespace gams
