#pragma once
#include "ui_language.h"
#include "brush_scene.h"
#include <QDir>
#include <QKeySequence>
#include <QSet>
#include <QSettings>
#include <QStringList>
#include <array>
#include <algorithm>
#include <span>

namespace gams {
struct WalkControls {
    enum Action { Forward, Back, Left, Right, Jump, Slow, Use, Crouch, Count };
    static constexpr std::array<const char*, Count> ids{"forward", "back", "left", "right", "jump", "slow", "use", "crouch"};
    static constexpr std::array<const char*, Count> labels{"前进", "后退", "左移", "右移", "跳跃", "慢走", "使用", "蹲伏"};
    static constexpr std::array<int, 6> speeds{210, 220, 230, 240, 250, 260};
    static constexpr std::array<int, 2> halfLifeSpeeds{270, BrushScene::halfLifeWalkSpeed};
    static constexpr auto speedSetting = "editor/navigation/walkMaxSpeed";
    static constexpr auto halfLifeSpeedSetting = "editor/navigation/halfLifeMaxSpeed";
    WalkGame game = WalkGame::CounterStrike;
    int maxSpeed = BrushScene::defaultWalkSpeed;
    static constexpr auto airAccelerationSetting = "editor/navigation/walkAirAcceleration";
    int airAcceleration = BrushScene::defaultAirAcceleration;

    // Settings already store Qt keyboard keys as positive integers.
    static constexpr int wheelUp = -101, wheelDown = -102;
    using Bindings = std::array<QList<int>, Count>;
    inline static const Bindings defaults{{
        {Qt::Key_W}, {Qt::Key_S}, {Qt::Key_A}, {Qt::Key_D}, {Qt::Key_Space, wheelUp},
        {Qt::Key_Shift}, {Qt::Key_E}, {Qt::Key_Control, wheelDown}}};
    static constexpr int bindingVersion = 2;
    Bindings keys = defaults;
    static constexpr int mouseKey(Qt::MouseButton button) { return -int(button); }
    struct MouseChoice { int key; const char* label; };
    static constexpr MouseChoice mouseChoices[] = {
        {-int(Qt::LeftButton), "鼠标左键"}, {-int(Qt::RightButton), "鼠标右键"},
        {-int(Qt::MiddleButton), "鼠标中键"}, {-int(Qt::BackButton), "鼠标侧键 1"},
        {-int(Qt::ForwardButton), "鼠标侧键 2"}, {wheelUp, "滚轮向上"}, {wheelDown, "滚轮向下"}};

    static QList<int> choices() {
        QList<int> result{Qt::Key_Up, Qt::Key_Down, Qt::Key_Left, Qt::Key_Right,
                          Qt::Key_Space, Qt::Key_Shift, Qt::Key_Control};
        for (const auto& choice : mouseChoices) result.append(choice.key);
        for (int k = Qt::Key_A; k <= Qt::Key_Z; ++k) result.append(k);
        for (int k = Qt::Key_0; k <= Qt::Key_9; ++k) result.append(k);
        return result;
    }
    static QString keyName(int key) {
        for (const auto& choice : mouseChoices)
            if (key == choice.key) return uiText(choice.label);
        if (key == Qt::Key_Shift) return "Shift";
        if (key == Qt::Key_Control) return "Ctrl";
        if (key == Qt::Key_Space) return uiText("空格");
        return QKeySequence(key).toString(QKeySequence::NativeText);
    }
    static QString names(const QList<int>& inputs) {
        QStringList parts;
        for (int input : inputs) parts.append(keyName(input));
        return parts.isEmpty() ? uiText("未绑定") : parts.join(" / ");
    }
    static WalkGame gameFor(const QString& profile, const QString& modDir) {
        const auto name = profile.simplified().toLower();
        const auto mod = QDir::cleanPath(QDir::fromNativeSeparators(modDir.trimmed())).section('/', -1).toLower();
        if (name == "counter-strike" || name.startsWith("counter-strike ") || name == "cs" || name == "cs 1.6" ||
            name == "cstrike" || mod == "cstrike" || mod == "czero" || mod == "czeror")
            return WalkGame::CounterStrike;
        return WalkGame::HalfLife;
    }
    static std::span<const int> speedChoices(WalkGame game) {
        if (game == WalkGame::HalfLife) return halfLifeSpeeds;
        return speeds;
    }
    static const char* speedKey(WalkGame game) {
        return game == WalkGame::HalfLife ? halfLifeSpeedSetting : speedSetting;
    }
    static int savedSpeed(const QSettings& settings, WalkGame game) {
        const int speed = settings.value(speedKey(game)).toInt();
        const auto values = speedChoices(game);
        if (std::ranges::find(values, speed) != values.end()) return speed;
        return game == WalkGame::HalfLife ? BrushScene::halfLifeWalkSpeed : BrushScene::defaultWalkSpeed;
    }
    static WalkControls load(const QSettings& settings) {
        WalkControls result;
        result.game = gameFor(settings.value("editor/game/profile", "Counter-Strike").toString(),
                              settings.value("editor/game/resources").toMap().value("modDir").toString());
        result.maxSpeed = savedSpeed(settings, result.game);
        if (settings.value(airAccelerationSetting).toInt() == 100) result.airAcceleration = 100;
        const auto saved = settings.value("editor/navigation/walkKeys").toMap();
        const auto allowed = choices();
        QSet<int> used;
        bool legacyJump = false, legacyCrouch = false;
        for (int i = 0; i < Count; ++i) {
            const auto value = saved.value(ids[i], defaults[i].first());
            const bool list = value.typeId() == QMetaType::QVariantList || value.typeId() == QMetaType::QStringList;
            if (i == Jump) legacyJump = !list;
            if (i == Crouch) legacyCrouch = !list;
            auto values = list ? value.toList() : QVariantList{value};
            if (i == Jump && !saved.contains(ids[i])) values.clear();
            if (i == Crouch && !saved.contains(ids[i]) && used.contains(Qt::Key_Control)) {
                values.clear();
                const auto free = std::find_if(allowed.begin(), allowed.end(), [&](int k) { return !used.contains(k); });
                if (!used.contains(Qt::Key_C)) values.append(int(Qt::Key_C));
                else if (free != allowed.end()) values.append(*free);
            }
            result.keys[i].clear();
            for (const auto& entry : values) {
                const int key = entry.toInt();
                if (!allowed.contains(key) || used.contains(key)) {
                    result.keys = defaults;
                    return result;
                }
                result.keys[i].append(key);
                used.insert(key);
            }
        }
        // Upgrade single-key profiles after reserving every existing assignment.
        if (legacyJump)
            for (int key : defaults[Jump])
                if (!used.contains(key)) result.keys[Jump].append(key);
        if (legacyCrouch && !used.contains(wheelDown)) result.keys[Crouch].append(wheelDown);
        // Move the former factory pairing once. A later explicit rebind must round-trip.
        if (saved.value("_version").toInt() < bindingVersion &&
            result.keys[Jump] == QList<int>{Qt::Key_Space, wheelUp, wheelDown} &&
            result.keys[Crouch] == QList<int>{Qt::Key_Control}) {
            result.keys[Jump].removeOne(wheelDown);
            result.keys[Crouch].append(wheelDown);
        }
        return result;
    }
};
} // namespace gams
