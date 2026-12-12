#pragma once
#include "Scenario.h"
#include <array>
#include <cstddef>
#include <span>

namespace battle {
enum class MarchTerrain { River, OpenField, StoneWalls, StirlingBridge, Cannae, Peipus, Hill,
                          Waterloo, Sekigahara, Agincourt, Pavia, Poltava, Nagashino,
                          Gaugamela, Zama, Kalka, Dorylaeum, Grunwald, Crecy, Breitenfeld, Lutzen,
                          Kawanakajima, Narva, Lesnaya, Austerlitz, Borodino,
                          Thermopylae, Issus, Alesia, Chaeronea, Hydaspes, Granicus,
                          Fraustadt, Kliszow, Bouvines, Hastings, Patay, Bosworth, Castillon,
                          Jena, Marengo, Wachau, Nordlingen, Rocroi, Mikatagahara, Okehazama,
                          AntiqueFortress, Palaepaphos, EasternDaykan, ThirdOutpost, SinenaBridge };
enum class MarchPosture { TravelColumn, BattleLine };

struct MarchCrossing {
    float y, half_width;
    bool ford;
};

struct MarchField {
    int32_t width_m{120};
    int32_t height_m{76};

    constexpr float HalfWidth() const { return width_m * .5f; }
    constexpr float HalfHeight() const { return height_m * .5f; }
    bool operator==(const MarchField &) const = default;
};

inline constexpr float MarchRiverHalfWidth = 5.f;
inline constexpr float SinenaBridgeHalfLength = 60.f;
inline constexpr float SinenaBridgeHalfWidth = 15.f;
struct SinenaWatchtower {
    Vec3 center;
    float radius_m;
    float deck_m;
};
// Positive X approaches the bridge from the south. The north towers are taller and narrower.
inline constexpr std::array<SinenaWatchtower, 4> SinenaWatchtowers{{
    {{62.f, -14.f, 0.f}, 4.f, 11.f}, {{62.f, 14.f, 0.f}, 4.f, 11.f},
    {{-62.f, -14.f, 0.f}, 3.f, 15.f}, {{-62.f, 14.f, 0.f}, 3.f, 15.f},
}};
inline constexpr float MarchCrossingBankX(MarchTerrain terrain) {
    return terrain == MarchTerrain::SinenaBridge ? SinenaBridgeHalfLength : MarchRiverHalfWidth;
}
inline constexpr float MarchHalfWidth = MarchField{}.HalfWidth();
inline constexpr float MarchHalfHeight = MarchField{}.HalfHeight();
inline constexpr std::array<MarchCrossing, 3> MarchCrossings{
    {{-24, 4, false}, {0, 4, true}, {24, 4, false}}};

struct MarchRegiment {
    RegimentId id;
    int32_t team;
    Pose pose;
    std::optional<Vec3> waypoint;
    std::vector<Pose> route;
    std::size_t next_waypoint{};
    FormationSpec formation{}; // The battle line to use after deployment.
    UnitTroop troop{};
    MarchPosture posture{MarchPosture::TravelColumn};
    float deployment_seconds{};
    float fatigue{};
    struct CrossingOrder {
        std::size_t area{};
        uint64_t sequence{};
        float exit_side{};
    };
    std::optional<CrossingOrder> crossing_order;
    uint32_t figure_count{1};
    bool fixed_frontage{}; // Siege batteries keep the deployment line during a march.

    FormationSpec ActiveFormation() const;
    // Time needed to become battle-ready if contact starts now.
    float DeploymentSeconds() const;
};

struct MarchEncounter {
    RegimentId first, second;
    Vec3 center;
};

std::vector<Obstacle> MarchObstacles(MarchTerrain = MarchTerrain::River, MarchField field = {});
std::vector<Obstacle> MarchTerrainAreas(MarchTerrain = MarchTerrain::River, MarchField field = {});
std::vector<Obstacle> MarchPalaepaphosHouses(MarchField field);
enum class MarchFortressLotKind { Road, TiledHouse, SlateHouse, Keep, Curtain, RoundTower };
struct MarchFortressLot {
    MarchFortressLotKind kind;
    Obstacle bounds;
    float yaw_degrees{};
};
std::vector<MarchFortressLot> MarchFortressLots(MarchTerrain, MarchField);
bool MarchUsesDetailedTerrain(MarchTerrain);
bool MarchHasWaterCrossings(MarchTerrain);
std::span<const MarchCrossing> MarchCrossingsFor(MarchTerrain);
std::optional<TerrainHill> MarchHill(MarchTerrain, MarchField field = {});
constexpr bool MarchHasFortress(MarchTerrain terrain) {
    return terrain == MarchTerrain::AntiqueFortress || terrain == MarchTerrain::Palaepaphos ||
           terrain == MarchTerrain::EasternDaykan || terrain == MarchTerrain::ThirdOutpost;
}
MarchFortress MarchFortressLayout(MarchField field = {}, MarchTerrain terrain = MarchTerrain::AntiqueFortress);
std::array<Obstacle, 4> MarchFortressWalls(const MarchFortress &);
std::vector<SiegeSegmentSpec> MarchFortressSegments(const MarchFortress &);
Obstacle MarchFortressGatehouse(const MarchFortress &);
std::array<Obstacle, 2> MarchFortressGatePiers(const MarchFortress &);
struct PalaepaphosCourt {
    Vec3 center;
    float scale;
    std::optional<Vec3> StairLanding(const Obstacle &) const;
    std::array<Vec3, 3> Passage() const { return {Point(-2.5f, 0.f), Point(2.5f, 0.f), Point(2.5f, 8.5f)}; }
    std::array<Vec3, 3> ExitPassage() const { return {Point(2.5f, 0.f), Point(-2.5f, 0.f), Point(-2.5f, -8.5f)}; }
    // Module coordinates in metres: along the wall, then inward from the gate.
    Vec3 Point(float along, float inward) const { return center + Vec3{inward * scale, along * scale, 0.f}; }
};
std::optional<PalaepaphosCourt> MarchPalaepaphosCourt(const MarchFortress &);
std::optional<PalaepaphosCourt> ActivePalaepaphosCourt(const MarchFortress &, std::span<const Obstacle>);

float MarchFortressTowerHalfWidth(const MarchFortress &);
float MarchFortressTowerWalkHeight(const MarchFortress &);
float MarchRoundTowerGalleryRadius(const MarchFortress &);
float MarchFortressGateWalkHeight(const MarchFortress &);
std::array<Vec3, 4> MarchFortressTowers(const MarchFortress &);
enum class MarchFortressDeckKind { Rampart, Passage, SquareTower, RoundTower, Gatehouse, Keep };
struct MarchFortressDeck {
    MarchFortressDeckKind kind;
    Vec3 center;
    Vec3 half_extent;
    float outward_yaw;
};
// Deck coordinates are in metres at the full size of each authored map.
std::span<const MarchFortressDeck> MarchAuxiliaryFortressDecks(const MarchFortress &);
bool InDaykanOuterCurtain(const MarchFortress &, Vec3, float clearance = 0.f);
// Courtyard first, then the outer town square when present.
std::vector<Vec3> MarchFortressRallyFlags(const MarchFortress &);
bool MarchStartWalkable(const MarchRegiment &, MarchTerrain, bool regiment_tactics, MarchField field = {});

class MarchMission {
  public:
    explicit MarchMission(std::vector<MarchRegiment>, MarchTerrain = MarchTerrain::River,
                          bool regiment_tactics = false, MarchField field = {});
    const std::vector<MarchRegiment> &Regiments() const;
    bool EnemyFound() const;
    bool IsRedoubtAt(Vec3) const;
    const std::optional<MarchEncounter> &Encounter() const;
    std::optional<std::vector<Pose>> PreviewWaypoint(RegimentId, Vec3) const;
    bool SetWaypoint(RegimentId, Vec3);
    std::optional<std::vector<Pose>> PreviewCrossing(RegimentId, Vec3 deployment_point) const;
    bool QueueCrossing(RegimentId, Vec3 deployment_point);
    std::size_t CrossingQueuePosition(RegimentId) const;
    void ResumeMarch() { awaiting_order_ = false; }
    bool SetPosture(RegimentId, MarchPosture);
    void Step(float dt);

  private:
    struct CrossingPlan {
        std::size_t area{};
        std::vector<Pose> route;
    };
    std::optional<CrossingPlan> PlanCrossing(const MarchRegiment &, Vec3) const;
    void AssignCrossing(MarchRegiment &, CrossingPlan);
    void ScheduleEnemyCrossings();
    void CheckForContact();

    std::vector<MarchRegiment> regiments_;
    MarchTerrain terrain_;
    MarchField field_;
    std::vector<Obstacle> terrain_areas_;
    std::optional<MarchEncounter> encounter_;
    double elapsed_{};
    bool enemy_found_{};
    bool awaiting_order_{};
    bool regiment_tactics_{};
    uint64_t crossing_sequence_{};
};
} // namespace battle
