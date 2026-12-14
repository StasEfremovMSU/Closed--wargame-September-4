#include "battle/Formation.h"
#include "battle/Officers.h"
#include "battle/Simulation.h"
#include "json.hpp"

#include <algorithm>
#include <array>
#include <bitset>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>

namespace {
using namespace battle;
using Json = nlohmann::json;
constexpr unsigned fighters = 120;
constexpr Tick second = 20;
constexpr Tick minute = 60 * second;
constexpr unsigned defaultSeedCount = 12;
constexpr uint64_t firstSeed = 20261214;
constexpr unsigned sides = 2;
constexpr uint64_t officerId = fighters * sides + 1;

struct Case {
    const char* name;
    const char* era;
    std::array<const char*, 2> profiles;
    float distance;
    unsigned columns;
    bool muskets{};
    bool phalanx{};
    bool undead{};
    float rangedDamageScale{1.f};
};

const std::array cases{
    Case{"waterloo", "07_napoleonic", {"imperial_fusiliers", "british_line"}, 50.f, 60, true},
    Case{"waterloo_damage_85", "07_napoleonic", {"imperial_fusiliers", "british_line"}, 50.f, 60, true, false, false, .85f},
    Case{"waterloo_damage_115", "07_napoleonic", {"imperial_fusiliers", "british_line"}, 50.f, 60, true, false, false, 1.15f},
    Case{"waterloo_near", "07_napoleonic", {"imperial_fusiliers", "british_line"}, 25.f, 60, true},
    Case{"waterloo_far", "07_napoleonic", {"imperial_fusiliers", "british_line"}, 75.f, 60, true},
    Case{"phalanx", "01_ancient", {"pike", "pike"}, 35.f, 11, false, true},
    Case{"knights_undead", "08_magical_medieval", {"human_veteran_heavy_lances", "undead_swords"}, 45.f, 11, false, false, true},
    Case{"knights_living", "08_magical_medieval", {"human_veteran_heavy_lances", "human_swords"}, 45.f, 11},
};

Json Module(const std::filesystem::path& data, const Case& duel) {
    std::ifstream in(data / duel.era / "module.json");
    if (!in)
        throw std::runtime_error(std::string("cannot read module ") + duel.era);
    return Json::parse(in);
}

UnitSpec Profile(const Json& p) {
    UnitSpec unit;
    unit.health = p.at("health").get<float>();
    unit.speed = p.at("speed").get<float>();
    unit.armour = p.at("armour").get<float>();
    unit.weapon = {
        p.at("damage").get<float>(), p.at("range").get<float>(),
        p.at("cooldown_ticks").get<Tick>(), p.at("windup_ticks").get<Tick>(),
        p.at("projectile_speed_mps").get<float>(), p.at("base_accuracy").get<float>()
    };
    unit.ammunition = p.value("ammunition", 0u);
    unit.kneeling_fire = p.value("kneeling_fire", false);
    if (p.value("ranged_weapon", std::string{}) == "musket") {
        unit.archer = true;
        unit.ranged_weapon = RangedWeapon::Musket;
    }
    if (p.value("cavalry_class", std::string{}) == "heavy") {
        unit.troop = UnitTroop::Mounted;
        unit.cavalry = CavalryClass::Heavy;
    }
    if (p.contains("d20")) {
        const auto& d = p.at("d20");
        unit.d20 = D20Profile{d.at("attack_bonus").get<int32_t>(), d.at("defense").get<int32_t>(),
                              d.value("magic_resistance", 10)};
    }
    return unit;
}

Scenario Setup(const Case& duel, const Json& module, unsigned placement) {
    Scenario scenario;
    auto& rules = scenario.rules;
    const auto& era = module.at("rules");
    rules.local_melee = era.at("local_melee").get<bool>();
    rules.regiment_tactics = era.at("regiment_tactics").get<bool>();
    rules.risky_volley = era.at("risky_volley").get<bool>();
    rules.ranged_cohorts = era.at("ranged_cohorts").get<unsigned>();
    rules.panic_fraction = era.at("panic_fraction").get<float>();
    rules.linear_infantry = era.value("linear_infantry", false);
    rules.mixed_rank_tactics = rules.sustained_melee = rules.controlled_arrow_aim = true;
    rules.formed_fire_on_skirmishers = rules.close_ranged_casualty_gaps = rules.individual_rout = true;
    for (unsigned side = 0; side < sides; ++side) {
        // Rotate both pike regiments with their IDs and teams intact.
        const unsigned identity = duel.phalanx ? side : side ^ placement;
        const bool east = (duel.phalanx ? side ^ placement : side) != 0;
        auto unit = Profile(module.at("archetypes").at(duel.profiles[identity]));
        if (unit.archer)
            unit.weapon.damage *= duel.rangedDamageScale;
        const bool cavalry = unit.cavalry == CavalryClass::Heavy;
        if (duel.phalanx)
            unit.troop = UnitTroop::Spearman;
        const float sign = east ? 1.f : -1.f;
        RegimentSpec regiment;
        regiment.id = {side + 1};
        regiment.team = static_cast<int32_t>(side);
        regiment.name = duel.profiles[identity];
        regiment.pose = {{sign * duel.distance / 2.f, 0, 0}, east ? Pi : 0.f};
        regiment.formation = {duel.columns, cavalry ? 1.8f : 1.1f, cavalry ? .32f : .25f,
                              FormationShape::Rectangle, cavalry ? .88f : duel.muskets || duel.phalanx ? 0.f : .37f};
        regiment.speed = unit.speed * (cavalry ? 5.2f / 6.4f : 1.f);
        regiment.rally_point = {sign * 140.f, 0, 0};
        regiment.requires_undead_leadership = duel.undead && identity == 1;
        regiment.siege_testudo = regiment.requires_undead_leadership;
        unit.raiseable_skeleton = regiment.requires_undead_leadership;
        scenario.regiments.push_back(regiment);
        unit.regiment = regiment.id;
        unit.pose = regiment.pose;
        unit.name = regiment.name;
        for (unsigned i = 0; i < fighters; ++i) {
            unit.id = {side * fighters + i + 1};
            scenario.units.push_back(unit);
        }
        if (!duel.muskets && !duel.phalanx && identity == 1) {
            UnitSpec officer;
            officer.id = {officerId};
            officer.independent_team = regiment.team;
            officer.pose = {{sign * (duel.distance / 2.f + 20.f), 0.f, 0.f}, regiment.pose.yaw};
            officer.speed = 1.f;
            officer.health = 20.f;
            officer.name = "Rear officer";
            scenario.units.push_back(officer);
            scenario.officers.push_back({{1}, officer.id, 1, .5f, .5f, .5f, 85.f});
        }
    }
    return scenario;
}

template <typename T>
using BySide = std::array<T, sides>;

struct Shot {
    Tick launch{}, resolution{};
    unsigned side{}, kills{};
    UnitId hitTarget{};
};

struct Salvo {
    uint64_t shots{}, hits{}, targets{}, kills{};
};

constexpr std::array salvoLabels{"wave_1", "cycle_1", "cycle_2", "cycle_3", "first_3_cycles"};
constexpr std::array meleeOffsets{0 * second, 10 * second, 30 * second, minute};

struct Series {
    unsigned runs{}, earlyPanic{};
    BySide<unsigned> firstPanicById{};
    unsigned simultaneousPanic{}, noPanic{};
    BySide<Tick> reload{};
    BySide<uint64_t> minuteLosses{};
    std::array<BySide<Salvo>, salvoLabels.size()> salvos{};
    std::array<BySide<uint64_t>, meleeOffsets.size()> meleeLosses{}, meleePanic{};
};

unsigned Identity(RegimentId regiment, unsigned mirror) {
    return (static_cast<unsigned>(regiment.value) - 1) ^ mirror;
}

BySide<unsigned> Losses(const World& world, unsigned mirror) {
    BySide<unsigned> losses{};
    for (const auto& unit : world.units)
        if (unit.regiment && !unit.alive)
            ++losses.at(Identity(unit.regiment, mirror));
    return losses;
}

void RecordSalvos(const std::unordered_map<uint64_t, Shot>& shots, const BySide<unsigned>& losses,
                  const BySide<unsigned>& launchedAtMinute, Series& series) {
    for (unsigned side = 0; side < sides; ++side) {
        const auto reload = series.reload[side];
        const std::array<Tick, salvoLabels.size()> start{0, 0, reload, 2 * reload, 0};
        const std::array<Tick, salvoLabels.size()> end{4, reload, 2 * reload, 3 * reload, 3 * reload};
        std::array<Salvo, salvoLabels.size()> salvos{};
        std::array<std::bitset<fighters * sides>, salvoLabels.size()> targets{};
        unsigned launched = 0;
        unsigned killed = 0;
        for (const auto& [id, shot] : shots) {
            if (shot.side != side)
                continue;
            if (shot.launch < minute) {
                ++launched;
                if (shot.resolution && shot.resolution <= minute)
                    killed += shot.kills;
            }
            for (size_t scope = 0; scope < salvos.size(); ++scope) {
                if (shot.launch < start[scope] || shot.launch >= end[scope])
                    continue;
                if (!shot.resolution)
                    throw std::runtime_error("unresolved projectile in the opening wave or cycles");
                auto& salvo = salvos[scope];
                ++salvo.shots;
                if (shot.hitTarget) {
                    ++salvo.hits;
                    targets[scope].set(shot.hitTarget.value - 1);
                }
                salvo.kills += shot.kills;
            }
        }
        if (launched != launchedAtMinute[side] || killed != losses[side ^ 1])
            throw std::runtime_error("first-minute projectile events disagree with battle state");
        for (size_t scope = 0; scope < salvos.size(); ++scope) {
            const auto& salvo = salvos[scope];
            if (!salvo.shots)
                throw std::runtime_error("missing wave or reload cycle");
            auto& total = series.salvos[scope][side];
            total.shots += salvo.shots;
            total.hits += salvo.hits;
            total.targets += targets[scope].count();
            total.kills += salvo.kills;
        }
        series.minuteLosses[side] += losses[side];
    }
}

void Run(const Case& duel, const Json& module, uint64_t seed, unsigned placement, Series& series) {
    const auto scenario = Setup(duel, module, placement);
    const unsigned mirror = duel.phalanx ? 0u : placement;
    auto made = CreateWorld(scenario, seed);
    if (!made)
        throw std::runtime_error("CreateWorld rejected scenario: " +
            (made.diagnostics.empty() ? std::string{} : made.diagnostics.front().message));
    auto& world = made.value;
    for (const auto& regiment : world.regiments) {
        const unsigned side = Identity(regiment.id, mirror);
        if (duel.muskets) {
            const auto& unit = scenario.units.at((side ^ mirror) * fighters);
            const auto& weapon = unit.ranged_attack ? *unit.ranged_attack : unit.weapon;
            if (unit.ranged_weapon != RangedWeapon::Musket || weapon.cooldown_ticks < 4 ||
                weapon.cooldown_ticks > minute / 3)
                throw std::runtime_error("musket profile must supply three complete cycles in one minute");
            series.reload[side] = weapon.cooldown_ticks;
        }
        Order order;
        order.recipient = regiment.id;
        order.type = duel.phalanx || (!duel.muskets && side == 0) ? OrderType::Attack : OrderType::HoldLine;
        order.player_direct = true;
        order.priority = PlayerOrderPriority;
        if (IsAttacking(order.type))
            order.target_regiment = {3 - regiment.id.value};
        order.point = regiment.pose.position;
        if (SubmitOrder(world, order) != Status::Ok)
            throw std::runtime_error("order rejected");
    }

    std::unordered_map<uint64_t, Shot> shots;
    BySide<unsigned> launched{}, launchedAtMinute{}, minuteLosses{};
    unsigned impacts = 0;
    Tick firstContact = 0;
    Tick firstPanic = 0;
    BySide<bool> firstPanicking{};
    size_t checkpoint = 0;
    const FlatNavigationService nav;
    for (Tick tick = 1; tick <= 90 * second; ++tick) {
        if (world.outcome == BattleOutcome::Running) {
            if (!Step(world, {}, {}, nav))
                throw std::runtime_error("Step failed");
            for (const auto& event : world.events) {
                if (event.kind == EventKind::CommandRejected)
                    throw std::runtime_error("order failed: " + event.reason);
                if (duel.muskets) {
                    if (event.kind == EventKind::AttackLaunched && event.projectile && event.regiment) {
                        const unsigned side = Identity(event.regiment, mirror);
                        ++launched.at(side);
                        if (!shots.emplace(event.id.value, Shot{event.tick, 0, side}).second)
                            throw std::runtime_error("duplicate projectile event");
                    } else if (auto shot = shots.find(event.cause.value); shot != shots.end()) {
                        if (event.kind == EventKind::Hit || event.kind == EventKind::Miss) {
                            if (shot->second.resolution)
                                throw std::runtime_error("projectile resolved twice");
                            shot->second.resolution = event.tick;
                            if (event.kind == EventKind::Hit)
                                shot->second.hitTarget = event.target;
                        }
                        shot->second.kills += event.kind == EventKind::Died;
                    }
                } else if (!event.projectile && (event.kind == EventKind::CavalryImpact || event.kind == EventKind::Hit)) {
                    const auto* source = FindUnit(world, event.source);
                    const auto* target = FindUnit(world, event.target);
                    if (source && source->regiment) {
                        if (target && target->regiment && target->regiment != source->regiment && !firstContact)
                            firstContact = tick;
                        if (event.kind == EventKind::CavalryImpact && Identity(source->regiment, mirror) == 0)
                            ++impacts;
                    }
                }
            }
        }
        if (duel.muskets) {
            if (tick == minute) {
                minuteLosses = Losses(world, mirror);
                launchedAtMinute = launched;
            }
            if (tick == 70 * second) {
                RecordSalvos(shots, minuteLosses, launchedAtMinute, series);
                ++series.runs;
                return;
            }
            continue;
        }

        if (!firstPanic && std::ranges::any_of(world.regiments, [](const auto& r) { return r.panic; })) {
            firstPanic = tick;
            if (duel.phalanx)
                for (const auto& regiment : world.regiments)
                    firstPanicking.at(Identity(regiment.id, 0)) = regiment.panic;
        }
        if (duel.undead) {
            const auto* officer = FindUnit(world, {officerId});
            const auto& regiment = world.regiments.at(1 ^ mirror);
            if (!officer || !officer->alive ||
                (!regiment.units.empty() && !GetStaffEffects(world, regiment).has_leadership))
                throw std::runtime_error("undead lost the rear leader or his coverage");
        }
        if (!firstContact || tick != firstContact + meleeOffsets[checkpoint])
            continue;
        const auto losses = Losses(world, mirror);
        for (const auto& regiment : world.regiments) {
            const auto side = Identity(regiment.id, mirror);
            series.meleeLosses[checkpoint][side] += losses[side];
            series.meleePanic[checkpoint][side] += regiment.panic;
        }
        if (++checkpoint == meleeOffsets.size()) {
            if (!duel.phalanx && !impacts)
                throw std::runtime_error("no charge impacts");
            if (duel.phalanx) {
                const auto [id1Panicked, id2Panicked] = firstPanicking;
                series.firstPanicById[0] += id1Panicked && !id2Panicked;
                series.firstPanicById[1] += id2Panicked && !id1Panicked;
                series.simultaneousPanic += id1Panicked && id2Panicked;
                series.noPanic += !id1Panicked && !id2Panicked;
            }
            series.earlyPanic += firstPanic && firstPanic <= firstContact + 10 * second;
            ++series.runs;
            return;
        }
    }
    throw std::runtime_error("missing contact or incomplete contact minute");
}

void Print(const Case& duel, const Series& series, bool rotated = false) {
    const auto mean = [&](uint64_t total) { return static_cast<double>(total) / series.runs; };
    std::cout << duel.name << " (" << series.runs << " runs, " << duel.distance << " m";
    if (duel.phalanx)
        std::cout << (rotated ? ", rotated 180 degrees, ID 1 east / ID 2 west" : ", ID 1 west / ID 2 east");
    std::cout << ")\n";
    if (duel.muskets) {
        std::cout << "  reload ticks " << series.reload[0] << " / " << series.reload[1] << '\n';
        for (size_t scope = 0; scope < salvoLabels.size(); ++scope) {
            std::cout << "  " << salvoLabels[scope] << " (shots, hits, targets, deaths inflicted)";
            for (const auto& salvo : series.salvos[scope])
                std::cout << "  [" << mean(salvo.shots) << ", " << mean(salvo.hits)
                          << ", " << mean(salvo.targets) << ", " << mean(salvo.kills) << ']';
            std::cout << '\n';
        }
        std::cout << "  losses at 60 s " << mean(series.minuteLosses[0]) << " / "
                  << mean(series.minuteLosses[1]) << '\n';
    } else {
        for (size_t i = 0; i < meleeOffsets.size(); ++i)
            std::cout << "  contact +" << meleeOffsets[i] / second << " s, losses "
                      << mean(series.meleeLosses[i][0]) << " / " << mean(series.meleeLosses[i][1])
                      << ", regimental panic counts " << series.meleePanic[i][0] << " / "
                      << series.meleePanic[i][1] << '\n';
        std::cout << "  runs with panic through contact +10 s " << series.earlyPanic << '\n';
        if (duel.phalanx)
            std::cout << "  first regimental panic through contact +60 s: ID 1 " << series.firstPanicById[0]
                      << ", ID 2 " << series.firstPanicById[1] << ", simultaneous " << series.simultaneousPanic
                      << ", none " << series.noPanic << '\n';
    }
}

void Check(const std::array<Series, cases.size()>& results, const Series& rotatedPhalanx) {
    const auto& [baseline, lower, higher, near, far, phalanx, undead, living] = results;
    const auto increasing = [](uint64_t low, uint64_t base, uint64_t high, std::string_view metric) {
        if (!(low < base && base < high))
            throw std::runtime_error("Waterloo " + std::string(metric) + " must rise from -15% through +15% damage");
    };
    for (unsigned side = 0; side < sides; ++side) {
        increasing(lower.salvos.front()[side].kills, baseline.salvos.front()[side].kills,
                   higher.salvos.front()[side].kills, "wave_1 deaths");
        increasing(lower.salvos.back()[side].kills, baseline.salvos.back()[side].kills,
                   higher.salvos.back()[side].kills, "first_3_cycles deaths");
        increasing(lower.minuteLosses[side], baseline.minuteLosses[side], higher.minuteLosses[side],
                   "losses at 60 s");
    }
    for (const auto* pikes : {&phalanx, &rotatedPhalanx}) {
        if (pikes->earlyPanic * uint64_t{10} > pikes->runs ||
            pikes->meleeLosses[1][0] + pikes->meleeLosses[1][1] < pikes->runs)
            throw std::runtime_error("phalanx first 10 s lack sustained contact or exceed 10% early panic");
        if (!pikes->firstPanicById[0] || !pikes->firstPanicById[1])
            throw std::runtime_error("phalanx must show each regiment panicking first in both orientations");
    }
    const auto& [knightsLost, undeadLost] = undead.meleeLosses.back();
    if (!knightsLost || undeadLost < 8 * knightsLost || undeadLost > 12 * knightsLost)
        throw std::runtime_error("undead losses per knight lost must be in [8, 12] at contact +60 s");
    if (undead.meleePanic.back()[1] * uint64_t{10} > undead.runs)
        throw std::runtime_error("led undead panic at contact +60 s exceeds 10%");
}
} // namespace

int main(int argc, char** argv) try {
    if (argc < 2 || argc > 3)
        throw std::runtime_error("usage: battle_balance_duels <era directory> [seed count]");
    unsigned seedCount = defaultSeedCount;
    if (argc == 3) {
        const std::string_view token(argv[2]);
        const auto end = token.data() + token.size();
        const auto parsed = std::from_chars(token.data(), end, seedCount);
        if (parsed.ec != std::errc{} || parsed.ptr != end || !seedCount ||
            seedCount > std::numeric_limits<unsigned>::max() / sides)
            throw std::runtime_error("seed count must be a positive integer with room for both placements");
    }
    std::array<Series, cases.size()> results{};
    Series rotatedPhalanx;
    for (size_t i = 0; i < cases.size(); ++i) {
        const auto& duel = cases[i];
        const auto module = Module(argv[1], duel);
        for (uint64_t offset = 0; offset < seedCount; ++offset)
            for (unsigned placement = 0; placement < sides; ++placement) {
                try {
                    auto& series = duel.phalanx && placement ? rotatedPhalanx : results[i];
                    Run(duel, module, firstSeed + offset, placement, series);
                } catch (const std::exception& error) {
                    throw std::runtime_error(std::string(duel.name) + ", seed " +
                        std::to_string(firstSeed + offset) + ", placement " + std::to_string(placement) + ": " + error.what());
                }
            }
        if (results[i].runs != seedCount * (duel.phalanx ? 1 : sides) ||
            (duel.phalanx && rotatedPhalanx.runs != seedCount))
            throw std::runtime_error(std::string("incomplete series: ") + duel.name);
    }
    std::cout << std::fixed << std::setprecision(2) << "Seeds " << firstSeed << " to "
              << firstSeed + seedCount - 1 << ", both placements\n";
    for (size_t i = 0; i < cases.size(); ++i) {
        Print(cases[i], results[i]);
        if (cases[i].phalanx)
            Print(cases[i], rotatedPhalanx, true);
    }
    std::cout.flush();
    if (!std::cout)
        throw std::runtime_error("could not write complete benchmark report");
    if (seedCount >= defaultSeedCount)
        Check(results, rotatedPhalanx);
    std::cout << (seedCount >= defaultSeedCount ? "Series checks passed." : "Smoke run: series thresholds skipped.") << std::endl;
    return std::cout ? 0 : 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
