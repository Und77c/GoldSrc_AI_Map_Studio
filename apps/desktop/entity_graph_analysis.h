#pragma once
#include "ui_language.h"
#include <QHash>
#include <QSet>
#include <QStringList>
#include <algorithm>
#include <cmath>
#include <queue>

namespace gams::graph_tools {
// Use the graph's existing name indexes. Rows are valid for one snapshot only.
inline bool signalLink(const auto& link) {
    return link.timed || link.key.compare("target", Qt::CaseInsensitive) == 0;
}
inline bool kills(const auto& link) {
    return !link.timed && link.key.compare("killtarget", Qt::CaseInsensitive) == 0;
}
inline double seconds(const QString& text) {
    bool ok{};
    const auto value = text.toFloat(&ok);
    return ok && std::isfinite(value) && value >= 0 ? value : -1.;
}
inline QString wireText(const auto& node, const auto& edge) {
    if (edge.master) return QStringLiteral("master");
    if (kills(edge)) return QStringLiteral("× killtarget");
    if (!signalLink(edge)) return edge.key;
    if (edge.timed) return edge.rawValue + " s";
    return node.delay.isEmpty() ? QStringLiteral("target") : node.delay + " s";
}

enum Direction { All, Up, Down, Path };
struct Route {
    QSet<int> rows;
    QHash<int,int> previous;
    bool accepts(int from, int to) const {
        return rows.contains(from) && rows.contains(to) &&
               (previous.isEmpty() || previous.value(to,-1) == from);
    }
};
inline Route route(const auto& graph, int start, Direction direction, int end = -1) {
    Route result;
    if (direction == All || start < 0 || start >= graph.entities.size()) return result;
    QList<int> queue{start};
    QHash<int,int> parents{{start,-1}};
    QSet<QString> expanded;
    for (int i = 0; i < queue.size(); ++i) {
        const int row = queue.at(i);
        if (direction == Path && row == end) {
            for (int r = end; r >= 0; r = parents.value(r)) {
                result.rows.insert(r);
                result.previous.insert(r,parents.value(r));
            }
            return result;
        }
        auto visit = [&](int next) {
            if (parents.contains(next)) return;
            parents.insert(next,row);
            queue.append(next);
        };
        const auto& node = graph.entities.at(row);
        if (direction == Up) {
            for (const auto& name : node.names) {
                if (expanded.contains(name)) continue;
                expanded.insert(name);
                for (const auto& edge : graph.senders.value(name)) visit(edge.row);
            }
        } else {
            for (const auto& edge : node.outgoing) {
                if (edge.dynamic() || expanded.contains(edge.name)) continue;
                expanded.insert(edge.name);
                for (int target : graph.owners.value(edge.name)) visit(target);
            }
        }
    }
    if (direction != Path) result.rows = QSet<int>(queue.begin(),queue.end());
    return result;
}

struct Issue {
    enum Level { Error, Warning, Info } level;
    int row;
    QString text;
};
inline QList<Issue> inspect(const auto& graph) {
    QList<Issue> result;
    // A shared name is one extra vertex. This keeps cycle detection linear
    // even with thousands of senders and receivers using the same name.
    QList<QList<int>> arcs(graph.entities.size());
    QHash<QString,int> hubs;
    QSet<int> incoming;
    for (int r = 0; r < graph.entities.size(); ++r) {
        const auto& node = graph.entities.at(r);
        if (!node.delay.isEmpty() && node.type != "multi_manager" && seconds(node.delay) < 0)
            result.append({Issue::Error,r,uiText("无效延迟") + " · delay = " + node.delay});
        for (const auto& edge : node.outgoing) {
            if (edge.timed && seconds(edge.rawValue) < 0)
                result.append({Issue::Error,r,uiText("无效延迟") + " · " + edge.key + " = " + edge.rawValue});
            if (edge.dynamic()) {
                result.append({Issue::Info,r,uiText("动态目标") + " · " + edge.name});
                continue;
            }
            const auto targets = graph.owners.value(edge.name);
            if (targets.isEmpty()) {
                const bool outside = graph.external && graph.external->contains(edge.name);
                result.append({outside ? Issue::Info : Issue::Error,r,
                    (outside ? uiText("组合外目标") : uiText("缺失目标")) + " · " + edge.name});
                continue;
            }
            if (targets.size() > 1)
                result.append({Issue::Warning,r,uiText("同名 %1 项").arg(targets.size()) + " · " + edge.name});
            if (!signalLink(edge)) continue;
            if (!hubs.contains(edge.name)) {
                hubs.insert(edge.name,int(arcs.size()));
                arcs.append(targets);
                for (int target : targets) incoming.insert(target);
            }
            arcs[r].append(hubs.value(edge.name));
        }
    }
    // Iterative depth-first search. Report a feedback edge, never every
    // downstream entity that happens to be reachable from the cycle.
    QList<int> state(arcs.size(),0);
    struct Frame { int vertex, next; };
    for (int r = 0; r < graph.entities.size(); ++r) {
        const auto& node = graph.entities.at(r);
        if (!incoming.contains(r) && !node.names.isEmpty() && node.type != "worldspawn")
            result.append({Issue::Info,r,uiText("未找到静态触发来源")});
        if (state[r]) continue;
        QList<Frame> stack{{r,0}};
        state[r] = 1;
        while (!stack.isEmpty()) {
            auto& top = stack.last();
            const int v = top.vertex;
            if (top.next == arcs.at(v).size()) {
                state[v] = 2;
                stack.removeLast();
                continue;
            }
            const int to = arcs.at(v).at(top.next++);
            if (state[to] == 1)
                result.append({Issue::Warning,v < graph.entities.size() ? v : to,uiText("可能循环触发")});
            if (state[to]) continue;
            state[to] = 1;
            stack.append({to,0});
        }
    }
    std::stable_sort(result.begin(),result.end(),[](const auto& a, const auto& b) { return a.level < b.level; });
    return result;
}

struct Event {
    double time{};
    int row{}, from{-1};
    quint64 pair{};
    QString note;
    int order{}, parent{-1}, depth{};
    bool operator<(const Event& other) const {
        return time == other.time ? order > other.order : time > other.time;
    }
};
inline QList<Event> simulate(const auto& graph, int start) {
    QList<Event> result;
    if (start < 0 || start >= graph.entities.size()) return result;
    std::priority_queue<Event> pending;
    pending.push({0,start});
    constexpr int limit = 2048;
    int count = 1;
    bool truncated = false;
    while (!pending.empty()) {
        auto event = pending.top();
        pending.pop();
        const auto& node = graph.entities.at(event.row);
        if (!event.note.isEmpty()) { result.append(event); continue; }
        for (int i = event.parent; i >= 0; i = result.at(i).parent) {
            if (result.at(i).row == event.row) {
                event.note = uiText("遇到回路，停止此分支");
                break;
            }
        }
        if (event.depth >= 128) event.note = uiText("达到深度上限");
        if (node.type == "multisource" || node.type == "trigger_counter" ||
            std::any_of(node.outgoing.cbegin(),node.outgoing.cend(),[](const auto& e) { return e.master; }))
            event.note = uiText("条件未知，停止此分支");
        const int parent = int(result.size());
        result.append(event);
        if (!event.note.isEmpty()) continue;
        for (const auto& edge : node.outgoing) {
            if (count >= limit) { truncated = true; break; }
            auto stop = [&](QString reason) {
                pending.push({event.time,event.row,event.row,edge.pair,reason + " · " + edge.name,
                              count++,parent,event.depth+1});
            };
            if (!signalLink(edge)) {
                stop(kills(edge) ? uiText("不模拟删除") : uiText("非触发引用"));
                continue;
            }
            if (edge.dynamic()) { stop(uiText("动态目标")); continue; }
            const auto targets = graph.owners.value(edge.name);
            if (targets.isEmpty()) { stop(uiText("图内未找到目标")); continue; }
            const auto delay = edge.timed ? seconds(edge.rawValue) : node.delay.isEmpty() ? 0. : seconds(node.delay);
            if (delay < 0 || !std::isfinite(event.time+delay)) { stop(uiText("无效延迟")); continue; }
            for (int next : targets) {
                if (count >= limit) { truncated = true; break; }
                pending.push({event.time+delay,next,event.row,edge.pair,{},count++,parent,event.depth+1});
            }
        }
    }
    if (truncated) result.append({result.last().time,start,-1,0,uiText("达到事件上限，已截断")});
    return result;
}
} // namespace gams::graph_tools
