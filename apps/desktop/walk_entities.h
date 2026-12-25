#pragma once
#include "walk_lighting.h"
#include "view_bvh.h"
#include <memory>
#include <span>
#include <QHash>
#include <QMap>
#include <QtMath>

namespace gams {
// An empty block index selects the linear sweep over the same collision geometry.
struct CollisionWorld {
    const BrushScene& scene;
    std::span<const ViewBounds> blocks{};
    int stride{};
};
WalkerStep movePlayer(const CollisionWorld&, WalkerState&, QVector3D& origin, QVector3D& velocity,
                      QVector3D direction, bool jump, float dt, bool slow = false, int maxSpeed = 0,
                      int airAcceleration = BrushScene::defaultAirAcceleration, bool duck = false,
                      QVector3D push = {}, float gravityScale = 1);

// One F5 session owns its moving geometry. The draft and its editor scene stay at rest.
class WalkEntities {
  public:
    // Only immutable worldspawn geometry is reusable. Each entry still
    // builds fresh triggers, lighting, player state and point entities.
    class WorldCache {
        friend class WalkEntities;
        QList<SceneBrush> brushes;
        std::vector<ViewBounds> blocks;
      public:
        // Safe on a shared, immutable brush list. Check the owner against
        // the current document on entry, never on the worker thread.
        bool prepare(const QList<SceneBrush>& source);
        void invalidateIfChanged(const BrushScene& scene) {
            if (!brushes.isEmpty() && !brushes.isSharedWith(scene.brushes)) *this = {};
        }
    };
    WalkEntities(const MapDraft&, const BrushScene&, const QString& radPath = {},
                 WalkGame game = WalkGame::CounterStrike, WorldCache* cache = nullptr);
    WalkLighting& lighting() { return *lights; }
    bool canCacheWorld() const { return doors.isEmpty() && walls.isEmpty() && !lights->hasSurfaceLighting(); }
    const BrushScene& scene() const { return solids; }
    bool blocksSpawn(QVector3D origin) const;
    float initialFallLimit(float originZ) const;
    struct JumpMeasurement {
        QPointF origin;
        float takeoffSpeed{};
        double distance{};
        bool landed{};
    };
    const std::optional<JumpMeasurement>& lastJump() const { return jumpMeasurement; }
    const WalkerState& walker() const { return player; }
    bool climbing() const { return ladderIndex>=0; }
    int waterLevel() const { return immersion; }
    bool swimming() const { return immersion >= 2; }
    int health() const { return qCeil(hitPoints); }
    int airSeconds() const { return qCeil(breath); }
    struct Arrival {
        QVector3D feet;
        float yaw{}, pitch{};
    };
    const std::optional<Arrival>& lastTeleport() const { return arrival; }
    void resetWalker(bool crouched) {
        player = WalkerState{player.game};
        player.hull.crouched = crouched;
        if (crouched) player.viewOffset = WalkerState::crouchViewOffset;
        jumpMeasurement.reset();
        arrival.reset();
        teleportLocked = false;
        ladderIndex = -1;
        ladderDetach = 0;
        immersion = 0;
        gravityScale = 1;
        hitPoints = 100;
        waterJump = 0;
        breath = 12;
        drownTime = 0;
        drownDebt = 0;
        nextBurn = 0;
        for (auto& zone : zones) zone.inside = false;
        for (auto& button : buttons) button.touching = false;
    }
    bool use(QVector3D eye, QString* feedback = nullptr, QVector3D forward = {});
    bool advance(QVector3D& eye, QVector3D& velocity, QVector3D direction, bool jump, float dt,
                 bool slow = false, int maxSpeed = 0,
                 int airAcceleration = BrushScene::defaultAirAcceleration, bool wantCrouch = false,
                 QVector3D viewForward = {});

  private:
    enum class Motion { Closed, Opening, Open, Closing };
    struct Door {
        QList<int> members;
        QVector3D direction;
        std::optional<QVector3D> hinge;
        bool twoWay{}, reverseSwing{};
        bool touchOpen{}, toggle{};
        int entity{};
        QString target, onClose;
        float delay{};
        float radius{};
        float travel{}, speed{}, wait{}, distance{}, remaining{};
        Motion motion{Motion::Closed};
    };
    struct Zone {
        int entity;
        QList<SceneBrush> volumes;
        QString target;
        bool once{}, inside{}, spent{};
        std::optional<Arrival> destination;
        QVector3D push;
        bool disabled{};
        float wait{}, delay{};
        double nextUse{};
        std::optional<float> damage, gravity;
        bool targetOnce{};
    };
    struct Relay {
        int entity;
        QString target;
        float delay{};
        bool once{}, spent{};
        std::optional<bool> enabled;
    };
    struct Manager {
        int entity{};
        QList<QPair<QString, float>> outputs;
        double busyUntil{};
        bool threaded{};
    };
    struct MultiSource {
        QString output;
        QHash<int, bool> inputs;
    };
    struct Counter {
        int entity;
        QString output;
        int required{}, received{};
        float delay{};
    };
    BrushScene solids;
    // Consecutive groups preserve the original order for simultaneous contacts.
    static constexpr int blockSize = 16;
    std::vector<ViewBounds> collisionBlocks;
    WalkerStep advancePlayer(QVector3D& origin, QVector3D& velocity, QVector3D direction, bool jump,
                             float dt, bool slow, int maxSpeed, int airAcceleration, bool duck,
                             QVector3D viewForward);
    WalkerState player;
    std::optional<JumpMeasurement> jumpMeasurement;
    std::unique_ptr<WalkLighting> lights;
    QList<SceneBrush> rest;
    QList<Door> doors;
    QMultiHash<QString, int> namedDoors;
    QHash<int,int> useDoors;
    void operateDoor(Door&);
    QMultiHash<QString, Relay> namedRelays;
    QMultiHash<QString, Manager> namedManagers;
    QMultiHash<QString, MultiSource> namedMultiSources;
    QMultiHash<QString, Counter> namedCounters;
    struct TimedSignal {
        QString target;
        int caller{};
        QList<int> path;
        std::optional<bool> enabled;
    };
    QMultiMap<double, TimedSignal> pendingSignals;
    double previewTime{};
    struct Button {
        QString target;
        float delay{}, wait{};
        double nextUse{};
        QList<int> touchPanels;
        bool touching{};
    };
    QHash<int, Button> buttons;
    QList<Zone> zones;
    QMultiHash<QString,int> namedZones;
    struct Liquid { SceneBrush volume; int contents; };
    QList<Liquid> liquids;
    struct Belt { QList<int> panels; QVector3D speed; QString name; };
    QList<Belt> belts;
    struct Wall {
        QList<int> panels;
        bool enabled{}, visible{true};
    };
    QMultiHash<QString,Wall> walls;
    bool updateWalls(std::optional<QVector3D> origin);
    int contents{};
    double nextBurn{};
    int immersion{};
    float gravityScale{1}, hitPoints{100}, waterJump{}, breath{12}, drownTime{}, drownDebt{};
    QVector3D waterJumpPush;
    void sampleWater(QVector3D origin);
    void updateBreath(float dt);
    bool press(int id, QString* feedback = nullptr);
    bool fire(const QString& target, int caller, float delay, QString* feedback = nullptr);
    QList<SceneBrush> ladders;
    int ladderIndex{-1};
    QVector3D ladderOut;
    float ladderDetach{};
    std::optional<Arrival> arrival;
    bool teleportLocked{};
    QVector3D pushVelocity;
    bool operateTargets(const QString& target, std::optional<bool> enabled = {});
    bool toggleMultiSources(const QString& target, int caller, QString* feedback = nullptr);
    bool fireRelays(const QString& target, const QList<int>& managerPath = {});
    bool startManagers(const QString& target, const QList<int>& managerPath = {});
    bool schedule(TimedSignal signal, float delay);
    bool deliver(const TimedSignal& signal, QString* feedback = nullptr);
    bool advanceDoors(QVector3D eye, float dt);
    bool wouldSwingTowardWalker(const Door&, QVector3D eye) const;
    bool moveDoor(const Door&, float distance, QVector3D eye);
    void touch(QVector3D& eye, QVector3D& velocity, bool beforeMove);
};
} // namespace gams
