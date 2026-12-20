#include "RegimentBattleCrisis.h"

#include "battle/FortressSiege.h"
#include "battle/Magic.h"
#include "battle/Spatial.h"

#include <limits>
#include <map>
#include <set>
#include <tuple>

namespace RegimentBattleCrisis {
namespace {
using namespace battle;

constexpr Tick SampleInterval = 5;
constexpr Tick MaxEvidenceGap = 2 * SampleInterval;
constexpr Tick DangerTime = 20;
constexpr Tick OutcomeTime = 60;
constexpr Tick DisplayTime = 80;
constexpr Tick CooldownTime = 400;
constexpr float LevelTolerance = 1.15f;
constexpr float FlankRange = 7.f;
constexpr float DistressRange = 12.f;
constexpr float CavalryRange = 18.f;
constexpr float CrossingRange = 20.f;
constexpr float BreachRange = 14.f;

struct Key {
    Kind kind;
    RegimentId regiment;
    size_t site{};
    auto operator<=>(const Key &) const = default;
};

Key CooldownSubject(const Key &key) {
    return key.site ? Key{key.kind, {}, key.site} : Key{Kind::Distress, key.regiment};
}

using Candidates = std::map<Key, Result>;

bool IsVisible(const RegimentVisible &visible, RegimentId id) {
    return !visible || visible(id);
}

bool IsLive(const UnitState &unit) {
    return unit.alive && unit.control != ControlMode::Dead && unit.health > 0;
}

bool IsGrounded(const UnitState &unit, const RegimentState &regiment) {
    return Finite(unit.pose.position) && !unit.jump_started_tick && !unit.fortress_descending &&
           (!regiment.flight_capable || regiment.flight_altitude == FlightAltitude::Ground) &&
           (!unit.time_skiff || unit.pose.position.z <= .2f);
}

bool IsCavalry(const UnitState &unit) {
    return unit.troop == UnitTroop::Mounted && unit.platform == BattlePlatform::None &&
           EffectiveMonsterKind(unit) == MonsterKind::None;
}

float DistanceXY(Vec3 first, Vec3 second) {
    return std::hypot(first.x - second.x, first.y - second.y);
}

bool SameLevel(Vec3 first, Vec3 second) {
    return std::abs(first.z - second.z) <= LevelTolerance;
}

bool CanReach(const World &world, Vec3 first, Vec3 second) {
    return SameLevel(first, second) && FortressMeleePath(world, first, second);
}

struct RegimentSample {
    std::vector<size_t> troops, guns;
    size_t living{}, livingGuns{};
};

// Use the center and four edges of the actual fighters. Detached figures can
// contribute local evidence without moving the test to a notional formation center.
struct FormationSample {
    Vec3 center;
    std::vector<size_t> anchors;
};

FormationSample SampleFormation(const World &world, const RegimentState &regiment,
                                const std::vector<size_t> &units) {
    FormationSample sample;
    for (size_t i : units)
        sample.center = sample.center + world.units[i].pose.position;
    sample.center = sample.center * (1.f / float(units.size()));
    const Vec3 front = Forward(regiment.pose.yaw);
    const Vec3 right = Right(regiment.pose.yaw);
    std::array<float, 5> best;
    best.fill(std::numeric_limits<float>::max());
    std::array<size_t, 5> samples{};
    for (size_t i : units) {
        const auto offset = world.units[i].pose.position - sample.center;
        const float longitudinal = Dot(front, offset);
        const float lateral = Dot(right, offset);
        const std::array scores{Dot(offset, offset), longitudinal, -longitudinal, lateral, -lateral};
        for (size_t side = 0; side < scores.size(); ++side) {
            if (scores[side] < best[side]) {
                best[side] = scores[side];
                samples[side] = i;
            }
        }
    }
    std::ranges::sort(samples);
    const auto duplicate = std::unique(samples.begin(), samples.end());
    sample.anchors.assign(samples.begin(), duplicate);
    return sample;
}

FlankSide AttackSide(const RegimentState &regiment, Vec3 center, Vec3 enemy) {
    const Vec3 direction = enemy - center;
    const float forward = Dot(Forward(regiment.pose.yaw), direction);
    const float side = Dot(Right(regiment.pose.yaw), direction);
    if (std::abs(side) < 1.f || std::abs(side) <= std::abs(forward) * .8f)
        return FlankSide::Unknown;
    return side < 0.f ? FlankSide::Left : FlankSide::Right;
}

struct Site {
    const Obstacle &area;
    Vec3 center;
    bool acrossX;
    bool open;
    bool groundOnly;
    SiegeContact siegeContact;

    // Crossings extend in the direction of travel. Wall segments extend along
    // the wall, so their approaches run along the short axis.
    static Site Make(const Obstacle &area, bool crossing, bool open, bool groundOnly, float z,
                     SiegeContact contact = SiegeContact::None) {
        return {area, {(area.min_x + area.max_x) * .5f, (area.min_y + area.max_y) * .5f, z},
                crossing || area.max_x - area.min_x < area.max_y - area.min_y, open, groundOnly, contact};
    }

    bool Contains(Vec3 point, float alongApproach, float alongEdge) const {
        const float x = acrossX ? alongApproach : alongEdge;
        const float y = acrossX ? alongEdge : alongApproach;
        return point.x >= area.min_x - x && point.x <= area.max_x + x &&
               point.y >= area.min_y - y && point.y <= area.max_y + y;
    }

    float ApproachCoordinate(Vec3 point) const {
        return acrossX ? point.x - center.x : point.y - center.y;
    }

    bool InvolvesOpening(Vec3 first, Vec3 second) const {
        if (Contains(first, 0.f, 0.f) || Contains(second, 0.f, 0.f))
            return true;
        const Vec3 delta = second - first;
        const Pose contact{(first + second) * .5f, std::atan2(delta.y, delta.x)};
        return TerrainAreaOverlaps(area, contact, DistanceXY(first, second) * .5f, 0.f);
    }

    Vec3 CrossingDestination(Vec3 first, Vec3 second) const {
        const auto middle = (first + second) * .5f;
        return {std::clamp(middle.x, area.min_x, area.max_x),
                std::clamp(middle.y, area.min_y, area.max_y), first.z};
    }

    void Query(const SpatialIndex &index, float approach, float edge, std::vector<size_t> &units) const {
        const float halfX = (area.max_x - area.min_x) * .5f + (acrossX ? approach : edge);
        const float halfY = (area.max_y - area.min_y) * .5f + (acrossX ? edge : approach);
        const Vec3 axis = halfX >= halfY ? Vec3{halfX, 0, 0} : Vec3{0, halfY, 0};
        index.QuerySegmentPayloadsInto(center - axis, center + axis, std::min(halfX, halfY), units);
    }
};

struct SiteEvidence {
    bool friendly{}, originalFriendly{}, hostile{};
};

class BattlefieldSample {
public:
    BattlefieldSample(const World &world, int32_t team, const RegimentVisible &visible)
        : world_(world), team_(team) {
        std::map<RegimentId, const RegimentState *> regiments;
        for (const auto &regiment : world.regiments)
            if (IsVisible(visible, regiment.id) && !IsInTimeCorridor(world, regiment.id))
                regiments.emplace(regiment.id, &regiment);

        std::vector<UnitPosition> friendly, enemies, cavalry;
        // Reduce dense formations to real witnesses for neighborhood queries.
        // Fine Z bins preserve the distinction between adjacent fortification levels.
        std::set<std::tuple<float, float, float, bool>> enemyCells;
        for (size_t i = 0; i < world.units.size(); ++i) {
            const auto &unit = world.units[i];
            const auto found = regiments.find(unit.regiment);
            if (found == regiments.end() || !IsLive(unit))
                continue;
            const auto &regiment = *found->second;
            const auto position = unit.pose.position;
            const bool ally = regiment.team == team_;
            const bool gun = IsSiegeEngine(unit.platform);
            if (ally) {
                auto &sample = regiments_[regiment.id];
                ++sample.living;
                sample.livingGuns += gun;
                if (IsGrounded(unit, regiment)) {
                    sample.troops.push_back(i);
                    if (gun)
                        sample.guns.push_back(i);
                    friendly.push_back({unit.id, position, regiment.team, i});
                }
            } else if (IsGrounded(unit, regiment) && !regiment.panic && !regiment.individual_routing) {
                const bool mounted = IsCavalry(unit);
                const auto cell = std::tuple{std::floor(position.x * .5f), std::floor(position.y * .5f),
                                              std::floor(position.z * 2.f), mounted};
                if (enemyCells.insert(cell).second) {
                    enemies.push_back({unit.id, position, regiment.team, i});
                    if (mounted)
                        cavalry.push_back(enemies.back());
                }
            }
        }
        friendly_.Rebuild(friendly);
        hostile_.Rebuild(enemies);
        cavalry_.Rebuild(cavalry);
    }

    Candidates Detect() const {
        Candidates result;
        VisitSites([&](Kind kind, size_t index, const Site &site) {
            DetectSite(kind, index, site, result);
        });
        for (const auto &regiment : world_.regiments) {
            const auto sample = regiments_.find(regiment.id);
            if (sample == regiments_.end() || sample->second.troops.empty())
                continue;
            if (!sample->second.guns.empty())
                DetectArtillery(regiment, sample->second.guns, result);
            DetectField(regiment, sample->second.troops, result);
        }
        return result;
    }

    State Outcome(const Key &key, Vec3 position) const {
        const auto sample = regiments_.find(key.regiment);
        if (!key.site) {
            if (sample == regiments_.end() || !sample->second.living)
                return IsInTimeCorridor(world_, key.regiment) ? State::Ended : State::Lost;
            if (key.kind == Kind::Artillery)
                return !sample->second.livingGuns ? State::Lost :
                       sample->second.guns.empty() ? State::Ended : State::Relieved;
            const auto *regiment = FindRegiment(world_, key.regiment);
            if (regiment->individual_routing || (regiment->panic && regiment->cannot_rally))
                return State::Lost;
            return sample->second.troops.empty() || regiment->panic ? State::Ended : State::Relieved;
        }

        State outcome = State::Ended;
        VisitSites([&](Kind kind, size_t index, const Site &site) {
            if (kind != key.kind || index != key.site)
                return;
            const auto evidence = Occupancy(site, key, position.z);
            if (evidence.hostile && !evidence.friendly)
                outcome = State::Lost;
            else if (evidence.originalFriendly && !evidence.hostile)
                outcome = State::Relieved;
        });
        return outcome;
    }

private:
    template <class Visit>
    void VisitSites(Visit visit) const {
        size_t crossing = 0;
        for (const auto &area : world_.scenario.obstacles)
            if (TerrainIsCrossing(area))
                visit(Kind::Crossing, ++crossing, Site::Make(area, true, true, false, 0.f));

        const auto &fort = world_.scenario.fortress;
        if (!fort || fort->defending_team != team_)
            return;
        for (size_t i = 0; i < world_.siege_segments.size() && i < world_.scenario.siege_segments.size(); ++i) {
            const auto &segment = world_.scenario.siege_segments[i];
            const bool open = !world_.siege_segments[i].remaining_hits;
            const bool wall = segment.kind == SiegeSegmentKind::Wall;
            if (open || wall) {
                const auto contact = !open ? SiegeContact::WallWalk :
                                     wall ? SiegeContact::BreachedWall : SiegeContact::OpenGate;
                visit(Kind::Breach, i + 1, Site::Make(segment.bounds, false, open, open, fort->center.z, contact));
            }
        }
    }

    void DetectSite(Kind kind, size_t index, const Site &site, Candidates &result) const {
        const bool crossing = kind == Kind::Crossing;
        const float approach = site.open ? 6.f : .45f;
        const float across = crossing ? 1.f : .2f;
        const float range = crossing ? CrossingRange : BreachRange;
        std::vector<size_t> enemies;
        site.Query(hostile_, approach, across, enemies);
        if (!std::ranges::any_of(enemies, [&](size_t i) {
                return AtSite(site, world_.units[i].pose.position, approach, across);
            }))
            return;

        std::vector<size_t> friends;
        site.Query(friendly_, approach, across, friends);
        // Probe each occupied part of the site without comparing all the individual soldiers.
        // Include whether the sample occupies the opening so a fighter beside it cannot mask one inside.
        std::set<std::tuple<RegimentId, float, float, float, bool>> cells;
        for (size_t i : friends) {
            const auto &unit = world_.units[i];
            const Key key{kind, unit.regiment, index};
            const Vec3 point = unit.pose.position;
            if (result.contains(key) || !AtSite(site, point, approach, across) ||
                FindRegiment(world_, key.regiment)->panic)
                continue;
            const auto cell = std::tuple{unit.regiment, std::floor(point.x), std::floor(point.y),
                                         std::floor(point.z * 2.f), site.Contains(point, 0.f, 0.f)};
            if (!cells.insert(cell).second)
                continue;

            hostile_.QueryRadiusPayloadsInto(point, std::hypot(range, LevelTolerance), enemies);
            for (size_t j : enemies) {
                const Vec3 foe = world_.units[j].pose.position;
                if (!AtSite(site, foe, approach, across) || DistanceXY(point, foe) > range ||
                    (site.open && !site.InvolvesOpening(point, foe)) || !CanReach(world_, point, foe))
                    continue;
                const Vec3 destination = crossing ? site.CrossingDestination(point, foe) :
                                                    Vec3{site.center.x, site.center.y, point.z};
                result.emplace(key, Result{kind, State::Active, key.regiment, destination, FlankSide::Unknown, true,
                                           site.siegeContact});
                break;
            }
        }
    }

    bool AtSite(const Site &site, Vec3 point, float approach, float across) const {
        if (!site.Contains(point, approach, across))
            return false;
        if (site.groundOnly)
            return SameLevel(point, site.center);
        // On an intact wall only actual figures on the walk can establish a breach.
        return site.open || point.z > site.center.z + LevelTolerance;
    }

    SiteEvidence Occupancy(const Site &site, const Key &key, float level) const {
        std::vector<size_t> units;
        const float approach = site.open ? 6.f : .45f;
        const float edge = key.kind == Kind::Crossing ? 1.f : .2f;
        site.Query(friendly_, approach, edge, units);
        SiteEvidence evidence;
        for (size_t i : units) {
            const auto &unit = world_.units[i];
            if (!SameLevel(unit.pose.position, {0, 0, level}) ||
                !AtSite(site, unit.pose.position, approach, edge) ||
                FindRegiment(world_, unit.regiment)->panic)
                continue;
            evidence.friendly = true;
            evidence.originalFriendly |= unit.regiment == key.regiment;
        }

        site.Query(hostile_, .45f, .2f, units);
        for (size_t i : units) {
            const auto point = world_.units[i].pose.position;
            if (!SameLevel(point, {0, 0, level}) || !AtSite(site, point, .45f, .2f))
                continue;
            if (key.kind == Kind::Breach && site.groundOnly &&
                site.ApproachCoordinate(point) * site.ApproachCoordinate(world_.scenario.fortress->center) <= 0.f)
                continue;
            evidence.hostile = true;
            break;
        }
        return evidence;
    }

    bool Screened(Vec3 gun, Vec3 rider) const {
        const auto delta = rider - gun;
        const float lengthSquared = delta.x * delta.x + delta.y * delta.y;
        if (lengthSquared < 4.f)
            return false;
        std::vector<size_t> units;
        friendly_.QuerySegmentPayloadsInto(gun, rider, 2.5f, units);
        int guards = 0;
        for (size_t i : units) {
            const auto &unit = world_.units[i];
            const auto point = unit.pose.position;
            if (unit.troop == UnitTroop::Mounted || IsSiegeEngine(unit.platform) || !SameLevel(point, gun))
                continue;
            const float progress = Dot(point - gun, Vec3{delta.x, delta.y, 0.f}) / lengthSquared;
            const auto *regiment = FindRegiment(world_, unit.regiment);
            if (progress > .15f && progress < .85f && !regiment->panic && !regiment->individual_routing &&
                ++guards >= 2)
                return true;
        }
        return false;
    }

    void DetectArtillery(const RegimentState &regiment, const std::vector<size_t> &guns, Candidates &result) const {
        const auto formation = SampleFormation(world_, regiment, guns);
        std::vector<size_t> enemies;
        for (size_t i : formation.anchors) {
            const auto point = world_.units[i].pose.position;
            cavalry_.QueryRadiusPayloadsInto(point, CavalryRange, enemies);
            for (size_t j : enemies) {
                const auto rider = world_.units[j].pose.position;
                if (!CanReach(world_, point, rider) ||
                    TerrainForbidsCharge(rider, point, world_.scenario.obstacles) || Screened(point, rider))
                    continue;
                result.emplace(Key{Kind::Artillery, regiment.id},
                               Result{Kind::Artillery, State::Active, regiment.id, point, FlankSide::Unknown, true});
                return;
            }
        }
    }

    void DetectField(const RegimentState &regiment, const std::vector<size_t> &troops, Candidates &result) const {
        const bool recentFire = regiment.last_hostile_shot_tick && regiment.last_hostile_shot_tick <= world_.tick &&
                                world_.tick - regiment.last_hostile_shot_tick <= DangerTime &&
                                regiment.artillery_pressure >= .35f;
        const bool distressed = regiment.panic || regiment.morale <= .45f ||
                                ((regiment.disordered || regiment.melee_engaged || recentFire) &&
                                 regiment.cohesion <= .60f);
        const bool canBeFlanked = !regiment.wall_detachment && !HasOutwardRanks(regiment.formation.shape) && !regiment.panic;
        if (!distressed && !canBeFlanked)
            return;

        const auto formation = SampleFormation(world_, regiment, troops);
        std::vector<size_t> enemies;
        bool foundDistress = false;
        bool foundFlank = false;
        for (size_t i : formation.anchors) {
            const auto point = world_.units[i].pose.position;
            hostile_.QueryRadiusPayloadsInto(point, distressed ? DistressRange : FlankRange, enemies);
            for (size_t j : enemies) {
                const auto foe = world_.units[j].pose.position;
                if (!CanReach(world_, point, foe))
                    continue;
                if (distressed && !foundDistress) {
                    result.emplace(Key{Kind::Distress, regiment.id},
                                   Result{Kind::Distress, State::Active, regiment.id, point, FlankSide::Unknown, true});
                    foundDistress = true;
                }
                if (canBeFlanked && !foundFlank && DistanceXY(point, foe) <= FlankRange) {
                    const auto flank = AttackSide(regiment, formation.center, foe);
                    if (flank != FlankSide::Unknown) {
                        result.emplace(Key{Kind::Flank, regiment.id},
                                       Result{Kind::Flank, State::Active, regiment.id, point, flank, true});
                        foundFlank = true;
                    }
                }
                if ((foundDistress || !distressed) && (foundFlank || !canBeFlanked))
                    return;
            }
        }
    }

    const World &world_;
    int32_t team_;
    std::map<RegimentId, RegimentSample> regiments_;
    SpatialIndex friendly_, hostile_, cavalry_;
};
} // namespace

struct Observer::History {
    std::optional<int32_t> team;
    Tick lastTick{}, lastSample{};
    bool sampled{};
    std::map<Key, Tick> danger, cooldown;
    std::optional<Key> current;
    std::optional<Result> result;
    std::optional<State> ending;
    Tick endingSince{}, outcomeSince{};
};

Observer::Observer() : history_(std::make_unique<History>()) {}
Observer::~Observer() = default;

void Observer::Reset() {
    *history_ = {};
}

std::optional<Result> Observer::Revalidate(const World &world, int32_t team, const RegimentVisible &visible) const {
    const auto &history = *history_;
    if (world.outcome != BattleOutcome::Running || history.team != team || world.tick < history.lastTick ||
        !history.current || !history.result || history.result->state != State::Active || !history.result->actionable)
        return {};
    const auto candidates = BattlefieldSample(world, team, visible).Detect();
    const auto current = candidates.find(*history.current);
    return current != candidates.end() ? std::optional{current->second} : std::nullopt;
}

std::optional<Result> Observer::Update(const World &world, int32_t team, const RegimentVisible &visible) {
    auto &history = *history_;
    if (world.outcome != BattleOutcome::Running || team < 0) {
        Reset();
        return {};
    }
    if (history.team != team || world.tick < history.lastTick)
        Reset();
    history.team = team;
    history.lastTick = world.tick;

    if (history.current) {
        const auto id = history.current->regiment;
        const auto *regiment = FindRegiment(world, id);
        if (!regiment || regiment->team != team || !IsVisible(visible, id)) {
            if (history.result->state == State::Active)
                history.cooldown[CooldownSubject(*history.current)] = world.tick;
            history.danger.erase(*history.current);
            history.current.reset();
            history.result.reset();
            history.ending.reset();
        }
    }
    if (history.sampled && world.tick - history.lastSample < SampleInterval)
        return history.result;
    if (history.sampled && world.tick - history.lastSample > MaxEvidenceGap) {
        history.danger.clear();
        history.ending.reset();
    }
    history.sampled = true;
    history.lastSample = world.tick;

    const BattlefieldSample sample(world, team, visible);
    const auto candidates = sample.Detect();
    std::erase_if(history.cooldown, [&](const auto &entry) {
        return world.tick - entry.second >= CooldownTime;
    });
    std::erase_if(history.danger, [&](const auto &entry) {
        return !candidates.contains(entry.first);
    });

    std::optional<Key> next;
    for (const auto &[key, candidate] : candidates) {
        if (history.cooldown.contains(CooldownSubject(key))) {
            history.danger.erase(key);
            continue;
        }
        const auto entered = history.danger.try_emplace(key, world.tick).first->second;
        if (!next && world.tick - entered >= DangerTime)
            next = key;
    }

    if (history.current && history.result->state == State::Active) {
        const auto ongoing = candidates.find(*history.current);
        if (ongoing != candidates.end()) {
            history.result = ongoing->second;
            history.ending.reset();
        } else {
            history.result->actionable = false;
            const auto ending = sample.Outcome(*history.current, history.result->position);
            if (history.ending != ending) {
                history.ending = ending;
                history.endingSince = world.tick;
            } else if (world.tick - history.endingSince >= OutcomeTime) {
                history.result->state = ending;
                history.outcomeSince = world.tick;
                history.cooldown[CooldownSubject(*history.current)] = world.tick;
                std::erase_if(history.danger, [&](const auto &entry) {
                    return CooldownSubject(entry.first) == CooldownSubject(*history.current);
                });
            }
        }
        return history.result;
    }

    if (history.current && world.tick - history.outcomeSince < DisplayTime)
        return history.result;
    history.current = next;
    history.result = next ? std::optional{candidates.at(*next)} : std::nullopt;
    history.ending.reset();
    return history.result;
}

} // namespace RegimentBattleCrisis
