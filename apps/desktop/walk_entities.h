#pragma once
#include "walk_lighting.h"
#include "view_bvh.h"
#include <memory>
#include <QHash>
#include <QMap>

namespace gams {
// One F5 session owns its moving geometry. The draft and its editor scene stay at rest.
class WalkEntities {
  public:
    WalkEntities(const MapDraft&, const BrushScene&, const QString& radPath = {}, WalkGame game = WalkGame::CounterStrike);
    WalkLighting& lighting() { return *lights; }
    bool canCacheWorld() const { return doors.isEmpty() && !lights->hasSurfaceLighting(); }
    const BrushScene& scene() const { return solids; }
    struct JumpMeasurement {
        QPointF origin;
        float takeoffSpeed{};
        double distance{};
        bool landed{};
    };
    const std::optional<JumpMeasurement>& lastJump() const { return jumpMeasurement; }
    const WalkerState& walker() const { return player; }
    void resetWalker(bool crouched) {
        player = WalkerState{player.game};
        player.hull.crouched = crouched;
        if (crouched) player.viewOffset = WalkerState::crouchViewOffset;
        jumpMeasurement.reset();
    }
    bool use(QVector3D eye, QString* feedback = nullptr);
    bool advance(QVector3D& eye, QVector3D& velocity, QVector3D direction, bool jump, float dt,
                 bool slow = false, int maxSpeed = 0,
                 int airAcceleration = BrushScene::defaultAirAcceleration, bool wantCrouch = false);

  private:
    enum class Motion { Closed, Opening, Open, Closing };
    struct Door {
        QList<int> members;
        QVector3D direction;
        std::optional<QVector3D> hinge;
        bool twoWay{}, reverseSwing{};
        float radius{};
        float travel{}, speed{}, wait{}, distance{}, remaining{};
        Motion motion{Motion::Closed};
    };
    struct Zone {
        int entity;
        QList<SceneBrush> volumes;
        QString target;
        bool once{}, inside{}, spent{};
    };
    struct Relay {
        QString target;
        float delay{};
        bool once{}, spent{};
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
        QString output;
        int required{}, received{};
        float delay{};
    };
    BrushScene solids;
    // Consecutive groups preserve the original order for simultaneous contacts.
    static constexpr int blockSize = 16;
    std::vector<ViewBounds> collisionBlocks;
    WalkerStep advancePlayer(QVector3D& origin, QVector3D& velocity, QVector3D direction, bool jump,
                             float dt, bool slow, int maxSpeed, int airAcceleration, bool duck);
    WalkerState player;
    std::optional<JumpMeasurement> jumpMeasurement;
    std::unique_ptr<WalkLighting> lights;
    QList<SceneBrush> rest;
    QList<Door> doors;
    QMultiHash<QString, int> namedDoors;
    QMultiHash<QString, Relay> namedRelays;
    QMultiHash<QString, Manager> namedManagers;
    QMultiHash<QString, MultiSource> namedMultiSources;
    QMultiHash<QString, Counter> namedCounters;
    enum class SignalKind { Door, DoorOrManager, ManagerOutput };
    struct TimedSignal {
        QString target;
        SignalKind kind;
        QList<int> managerPath;
    };
    QMultiMap<double, TimedSignal> pendingSignals;
    double previewTime{};
    QHash<int, QString> buttonTargets;
    QList<Zone> zones;
    bool activate(const QString& target, int caller, QString* feedback = nullptr);
    bool operateDoorsAndLights(const QString& target);
    bool toggleMultiSources(const QString& target, int caller, QString* feedback = nullptr);
    bool fireRelays(const QString& target, const QList<int>& managerPath = {});
    bool startManagers(const QString& target, const QList<int>& managerPath = {});
    bool schedule(TimedSignal signal, float delay);
    bool deliver(const TimedSignal& signal);
    bool advanceDoors(QVector3D eye, float dt);
    bool wouldSwingTowardWalker(const Door&, QVector3D eye) const;
    bool moveDoor(const Door&, float distance, QVector3D eye);
    void touch(QVector3D eye);
};
} // namespace gams
