#include "TestSupport.h"
#include "battle/Formation.h"
#include "battle/FieldPotential.h"
#include "battle/Snapshot.h"
#include "battle/command/Services.h"
#include "doctest.h"
#include <array>
using namespace battle;
namespace c = battle::command;
namespace {
Scenario BridgeheadFlank(bool blocked, bool full_regiment = false) {
    Scenario scenario;
    scenario.rules.local_melee = true;
    // The main lines meet on the approach to the bridge. Its impassable sides are
    // behind the enemy; the other blue regiment is on the open right bank.
    const float east_edge = blocked ? 12.f : 5.f;
    scenario.obstacles = {{-5.f, 4.f, east_edge, 18.f}, {-5.f, -18.f, east_edge, -4.f}};
    if (full_regiment)
        scenario.obstacles = {{-5.f, -38.f, 5.f, -28.f}, {-5.f, -20.f, 5.f, -4.f},
                              {-5.f, 4.f, 5.f, 20.f}, {-5.f, 28.f, 5.f, 38.f}};
    auto regiment = [&](uint64_t id, int team, Pose pose) {
        RegimentSpec spec;
        spec.id = {id};
        spec.team = team;
        spec.pose = pose;
        spec.formation = {full_regiment ? 7u : 4u, 1.1f, .25f};
        spec.rally_point = team == 0 ? Vec3{24, 0, 0} : Vec3{-24, 0, 0};
        spec.speed = 3.f;
        scenario.regiments.push_back(spec);
        const uint64_t count = full_regiment ? 50 : 12;
        for (uint64_t j = 1; j <= count; ++j) {
            UnitSpec unit;
            unit.id = {id * 100 + j};
            unit.regiment = spec.id;
            unit.pose = pose;
            unit.health = 100.f;
            unit.speed = 3.5f;
            unit.weapon = {id == 3 ? 4.f : .02f, 1.65f, 10, 1};
            scenario.units.push_back(unit);
        }
    };
    if (full_regiment) {
        regiment(1, 0, {{-13.5f, 24.f, 0}, 0});
        regiment(2, 1, {{-4.2f, 24.f, 0}, Pi});
        regiment(3, 0, {{-16.5f, 12.f, 0}, 0});
    } else {
        regiment(1, 0, {{9.3f, 0, 0}, Pi});
        regiment(2, 1, {{5.f, 0, 0}, 0});
        regiment(3, 0, {{15.f, -8.f, 0}, Pi});
    }

    auto &setup = scenario.command_setup.emplace();
    scenario.officers = {{{1}, {101}, 2}, {{2}, {301}, 2}, {{3}, {102}, 1}};
    c::CommandNode group;
    group.id = {10};
    group.level = c::Level::Group;
    group.commander = {3};
    group.children = {{11}, {12}};
    setup.hierarchy.nodes.push_back(group);
    for (uint64_t i = 1; i <= 2; ++i) {
        c::CommandNode child;
        child.id = {10 + i};
        child.parent = group.id;
        child.level = c::Level::Regiment;
        child.commander = {i};
        child.regiment = {i == 1 ? 1u : 3u};
        setup.hierarchy.nodes.push_back(child);
    }
    for (uint64_t i = 1; i <= 3; ++i) {
        c::OfficerProfile profile;
        profile.officer = {i};
        profile.command_radius_m = 60;
        setup.hierarchy.officers.push_back(profile);
    }
    c::CommandTask task;
    task.id = {1};
    task.recipient = group.id;
    task.action = c::TaskKind::Attack;
    task.intent.target_regiment = {2};
    task.intent.objective_position = scenario.regiments[1].pose.position;
    task.authority.initiative = c::InitiativePolicy::WithinIntent;
    task.authority.may_pursue = true;
    task.authority.pursuit_limit_m = 30.f;
    task.status = c::TaskStatus::Active;
    setup.missions.push_back(task);
    return scenario;
}
} // namespace

TEST_CASE("runtime.bridgehead_uses_an_open_regiment_flank_and_commits_to_the_attack") {
    bool full_regiment = false;
    SUBCASE("small formations on the east bank") {}
    SUBCASE("full regiments at the north bridge") { full_regiment = true; }
    const auto scenario = BridgeheadFlank(false, full_regiment);
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    const GridNavigationService nav(scenario.obstacles, 1.f, 81, 77, {-40, -38, 0});
    bool lead_pins = false, flank_task = false, flank_hit = false;
    for (int i = 0; i < 290 && !flank_hit; ++i) {
        REQUIRE(Step(world, {}, {}, nav));
        const auto &lead = world.regiments[0];
        const auto &flanker = world.regiments[2];
        lead_pins |= lead.melee_engaged && lead.ai_target == RegimentId{2};
        const auto &group_orders = world.command_state->nodes.front().sent_tasks;
        flank_task |= std::any_of(group_orders.begin(), group_orders.end(), [](const auto &task) {
            return task.recipient.value == 12 && task.action == c::TaskKind::Flank &&
                   task.intent.target_regiment == RegimentId{2};
        });
        CHECK_FALSE(RectanglesOverlap(lead.pose, Footprint(lead), flanker.pose, Footprint(flanker)));
        for (const auto &event : world.events)
            if (event.kind == EventKind::Hit && !event.projectile &&
                event.source.value >= 301 && event.source.value < 400 &&
                event.target.value >= 201 && event.target.value < 300)
                flank_hit |= flanker.pose.position.y < (full_regiment ? 21.5f : -2.5f) &&
                             flanker.ai_action == OrderType::Attack &&
                             flanker.ai_target == RegimentId{2} &&
                             event.aspect != AttackAspect::Front;
    }
    CHECK(lead_pins);
    CHECK(flank_task);
    CHECK(flank_hit);
    CHECK(Restore(Capture(world)));
}

TEST_CASE("runtime.bridgehead_keeps_support_when_flanks_are_closed_to_the_formation") {
    const auto scenario = BridgeheadFlank(true);
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    const GridNavigationService nav(scenario.obstacles, 1.f, 61, 35, {-30, -17, 0});
    bool supports = false, lead_pins = false;
    for (int i = 0; i < 110; ++i) {
        REQUIRE(Step(world, {}, {}, nav));
        lead_pins |= world.regiments[0].melee_engaged &&
                     world.regiments[0].ai_target == RegimentId{2};
        for (const auto &task : world.command_state->nodes.front().sent_tasks)
            if (task.recipient.value == 12) {
                CHECK(task.action != c::TaskKind::Flank);
                supports |= task.action == c::TaskKind::Support &&
                            task.intent.target_regiment == RegimentId{1};
            }
    }
    CHECK(lead_pins);
    CHECK(supports);
}

TEST_CASE("runtime.a_lost_flank_order_does_not_hold_the_wing_on_a_nonexistent_delivery") {
    const auto scenario = BridgeheadFlank(false);
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    const GridNavigationService navigation(scenario.obstacles, 1.f, 81, 77, {-40, -38, 0});
    auto &commands = *world.command_state;
    auto &group = commands.nodes.front();
    const auto wing_assignment = [&] {
        return std::ranges::find(group.sent_tasks, c::NodeId{12}, &c::CommandTask::recipient);
    };
    for (int tick = 0; tick < 160; ++tick) {
        REQUIRE(Step(world, {}, {}, navigation));
        const auto order = wing_assignment();
        if (order == group.sent_tasks.end() || order->action != c::TaskKind::Flank)
            continue;
        const auto lost_id = order->id;
        auto message = std::ranges::find_if(commands.communications.messages, [&](const auto &envelope) {
            const auto *task = std::get_if<c::CommandTask>(&envelope.payload);
            return task && task->id == lost_id &&
                (envelope.status == c::DeliveryStatus::Queued || envelope.status == c::DeliveryStatus::InTransit);
        });
        REQUIRE(message != commands.communications.messages.end());
        message->status = c::DeliveryStatus::Lost;
        group.schedule.next_think_tick = world.tick;
        REQUIRE(Step(world, {}, {}, navigation));
        const auto replacement = wing_assignment();
        REQUIRE(replacement != group.sent_tasks.end());
        CHECK(replacement->id != lost_id);
        const auto &wing = commands.nodes.back();
        CHECK(wing.memory.active_task != lost_id);
        return;
    }
    FAIL("the open bridgehead did not send a flank order");
}

namespace {
Scenario OpenField() {
    auto scenario = BridgeheadFlank(false);
    scenario.rules.tactical_command = true;
    scenario.obstacles.clear();
    scenario.regiments[0].pose = {{4.3f, 0, 0}, Pi};
    scenario.regiments[1].pose = {{0, 0, 0}, 0};
    scenario.regiments[2].pose = {{-6.f, -11.f, 0}, Pi / 2.f};
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
    scenario.command_setup->missions.front().intent.objective_position = {0, 0, 0};
    return scenario;
}

void AddFieldRegiment(Scenario &scenario, RegimentId source, RegimentId id, Pose pose) {
    auto regiment = scenario.regiments[source.value - 1];
    regiment.id = id;
    regiment.pose = pose;
    scenario.regiments.push_back(regiment);
    const auto existing = scenario.units.size();
    for (size_t i = 0; i < existing; ++i)
        if (scenario.units[i].regiment == source) {
            auto unit = scenario.units[i];
            unit.id = {id.value * 100 + unit.id.value % 100};
            unit.regiment = id;
            unit.pose = pose;
            scenario.units.push_back(unit);
        }
}

c::KnownContact Sight(const World &world, RegimentId id) {
    const auto *seen = FindRegiment(world, id);
    REQUIRE(seen);
    c::KnownContact contact;
    contact.regiment = id;
    contact.team = seen->team;
    contact.allegiance = c::Allegiance::Enemy;
    contact.estimated_pose = seen->pose;
    contact.estimated_strength = float(seen->units.size());
    contact.observed_tick = world.tick;
    contact.confidence = 1.f;
    return contact;
}

const FieldCandidate &FieldOption(const FieldPotential &potential, FieldSector sector) {
    const auto candidate = std::ranges::find(potential.candidates, sector, &FieldCandidate::sector);
    REQUIRE(candidate != potential.candidates.end());
    return *candidate;
}
} // namespace

TEST_CASE("runtime.field_attack_sectors_prefers_the_open_rear") {
    const auto scenario = OpenField();
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    const GridNavigationService navigation(scenario.obstacles, 1.f, 61, 61, {-30, -30, 0});
    std::optional<Pose> ordered_approach;
    bool rear_hit = false;
    for (int tick = 0; tick < 330 && !rear_hit; ++tick) {
        REQUIRE(Step(world, {}, {}, navigation));
        for (const auto &task : world.command_state->nodes.front().sent_tasks)
            if (task.recipient == c::NodeId{12} && task.action == c::TaskKind::Flank &&
                task.intent.target_regiment == RegimentId{2}) {
                REQUIRE(task.intent.flank_waypoint);
                if (!ordered_approach) {
                    ordered_approach = task.intent.flank_waypoint;
                    CHECK(ordered_approach->position.x < -2.f);
                    CHECK(std::abs(ordered_approach->yaw) < .3f);
                    const auto overlay = InspectFieldPotential(world, navigation, RegimentId{3});
                    REQUIRE(overlay.selected);
                    CHECK(overlay.candidates[*overlay.selected].pose == *ordered_approach);
                }
            }
        for (const auto &event : world.events)
            rear_hit |= ordered_approach && event.kind == EventKind::Hit && !event.projectile &&
                        event.source.value > 300 && event.source.value < 400 &&
                        event.target.value > 200 && event.target.value < 300 &&
                        event.aspect == AttackAspect::Rear;
    }
    REQUIRE(ordered_approach);
    CHECK(rear_hit);
}

TEST_CASE("runtime.field_attack_sectors_respects_known_rear_cover_and_fog") {
    auto scenario = OpenField();
    AddFieldRegiment(scenario, {2}, {4}, {{-8.f, 0, 0}, 0});
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    const GridNavigationService navigation(scenario.obstacles, 1.f, 61, 61, {-30, -30, 0});
    auto reserve = Sight(world, {4});
    reserve.source = c::ObservationSource::Report;
    const std::array observations{Sight(world, {2}), reserve};
    FieldPotentialQuery query;
    query.mover = {3};
    query.target = {2};
    query.front_regiment = {1};
    query.front_pinned = true;
    query.observations = std::span(observations).first(1);
    const auto unseen = EvaluateFieldPotential(world, navigation, query);
    REQUIRE(unseen.selected);
    CHECK(unseen.observations.size() == 1);
    CHECK(unseen.candidates[*unseen.selected].sector == FieldSector::RearLeft);
    query.observations = observations;
    const auto reported = EvaluateFieldPotential(world, navigation, query);
    REQUIRE(reported.selected);
    CHECK(FieldOption(reported, FieldSector::RearLeft).rejection == FieldRejection::RearScreened);
    CHECK(FieldOption(reported, FieldSector::RearRight).rejection == FieldRejection::RearScreened);
    CHECK(reported.candidates[*reported.selected].sector == FieldSector::LeftFlank);
}

TEST_CASE("runtime.field_attack_sectors_handles_terrain_outward_ranks_and_rotated_lines") {
    auto scenario = OpenField();
    enum class Obstruction { River, Square, Circle, Rotated };
    auto obstruction = Obstruction::River;
    SUBCASE("a river closes the rear") {
        scenario.obstacles = {{-5.8f, -32.f, -1.6f, 32.f, false, TerrainFeature::River}};
        scenario.regiments[2].pose.position.x = 2.f;
    }
    SUBCASE("square has outward ranks") {
        obstruction = Obstruction::Square;
        scenario.regiments[1].formation.shape = FormationShape::Square;
    }
    SUBCASE("circle has outward ranks") {
        obstruction = Obstruction::Circle;
        scenario.regiments[1].formation.shape = FormationShape::Circle;
    }
    SUBCASE("the field is rotated by 17 degrees") {
        obstruction = Obstruction::Rotated;
        const float turn = 17.f * Pi / 180.f;
        for (auto &regiment : scenario.regiments) {
            auto &pose = regiment.pose;
            pose.position = Forward(turn) * pose.position.x + Right(turn) * pose.position.y;
            pose.yaw += turn;
        }
    }
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    const auto &world = created.value;
    const GridNavigationService navigation(scenario.obstacles, 1.f, 61, 61, {-30, -30, 0});
    const std::array observations{Sight(world, {2})};
    FieldPotentialQuery query;
    query.mover = {3};
    query.target = {2};
    query.front_regiment = {1};
    query.front_pinned = true;
    query.observations = observations;
    const auto potential = EvaluateFieldPotential(world, navigation, query);
    REQUIRE(potential.selected);
    const auto &selected = potential.candidates[*potential.selected];
    switch (obstruction) {
    case Obstruction::River:
        CHECK(FieldOption(potential, FieldSector::RearLeft).rejection != FieldRejection::None);
        CHECK(FieldOption(potential, FieldSector::RearRight).rejection != FieldRejection::None);
        CHECK(selected.sector != FieldSector::RearLeft);
        CHECK(selected.sector != FieldSector::RearRight);
        break;
    case Obstruction::Square:
    case Obstruction::Circle:
        CHECK(FieldOption(potential, FieldSector::RearLeft).rejection == FieldRejection::OutwardRanks);
        CHECK(FieldOption(potential, FieldSector::LeftFlank).rejection == FieldRejection::OutwardRanks);
        CHECK_FALSE(IsFieldManeuver(selected.sector));
        break;
    case Obstruction::Rotated:
        CHECK(selected.sector == FieldSector::RearLeft);
        CHECK(selected.pose.yaw == doctest::Approx(17.f * Pi / 180.f));
        CHECK_FALSE(selected.route.empty());
        break;
    }
}

TEST_CASE("runtime.field_flank_commitment_preserves_lanes_and_critical_assignments") {
    auto scenario = OpenField();
    AddFieldRegiment(scenario, {3}, {4}, {{1.f, -13.f, 0}, Pi / 2.f});
    AddFieldRegiment(scenario, {3}, {5}, {{4.5f, 8.f, 0}, Pi});
    auto &setup = *scenario.command_setup;
    for (unsigned i = 0; i < 2; ++i) {
        const c::OfficerProfile profile{.officer = {4 + i}, .command_radius_m = 60.f};
        setup.hierarchy.officers.push_back(profile);
        scenario.officers.push_back({{4 + i}, {(4 + i) * 100u + 1}, 2});
        c::CommandNode leaf;
        leaf.id = {13 + i};
        leaf.parent = {10};
        leaf.level = c::Level::Regiment;
        leaf.commander = {4 + i};
        leaf.regiment = {4 + i};
        leaf.sector_role = i == 1 ? c::SectorRole::Center : c::SectorRole::LeftFlank;
        setup.hierarchy.nodes.front().children.push_back(leaf.id);
        setup.hierarchy.nodes.push_back(leaf);
    }
    bool player_axis = false;
    SUBCASE("the wing commits once and the seam stays") {}
    SUBCASE("the player commands an attack along the front") {
        player_axis = true;
        setup.missions.front().priority = PlayerOrderPriority;
    }
    const auto seam_start = scenario.regiments[4].pose.position;
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    const GridNavigationService navigation(scenario.obstacles, 1.f, 61, 61, {-30, -30, 0});
    std::optional<Pose> initial_approach;
    unsigned commitment_tick = 0;
    for (unsigned tick = 0; tick < 140; ++tick) {
        REQUIRE(Step(world, {}, {}, navigation));
        std::vector<std::pair<Pose, FormationFootprint>> assigned_lanes;
        for (const auto &task : world.command_state->nodes.front().sent_tasks) {
            if (task.recipient == c::NodeId{14})
                CHECK(task.action == c::TaskKind::HoldArea);
            if (task.action != c::TaskKind::Flank)
                continue;
            REQUIRE(task.intent.flank_waypoint);
            const auto pose = *task.intent.flank_waypoint;
            const auto *wing = FindRegiment(world, RegimentId{task.recipient.value - 9});
            REQUIRE(wing);
            for (const auto &[prior, size] : assigned_lanes)
                CHECK_FALSE(RectanglesOverlap(pose, Footprint(*wing), prior, size));
            assigned_lanes.push_back({pose, Footprint(*wing)});
            if (!initial_approach) {
                initial_approach = task.intent.flank_waypoint;
                commitment_tick = tick;
            }
            if (tick - commitment_tick < 25 && task.recipient == c::NodeId{12})
                CHECK(task.intent.flank_waypoint == initial_approach);
        }
        CHECK(assigned_lanes.size() <= 2);
        CHECK(Distance(world.regiments[4].pose.position, seam_start) < .75f);
        if (!player_axis && initial_approach && tick - commitment_tick < 25)
            world.regiments[1].pose.yaw = tick % 2 ? .015f : -.015f;
    }
    CHECK(initial_approach.has_value() == !player_axis);
}

TEST_CASE("runtime.field_flank_commitment_uses_only_unreserved_attack_width") {
    const auto scenario = OpenField();
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    const auto &world = created.value;
    const GridNavigationService navigation(scenario.obstacles, 1.f, 61, 61, {-30, -30, 0});
    const std::array observations{Sight(world, {2})};
    const std::array allocated{FieldCommitment{{4}, {2}, {{-3.25f, -.8f, 0}, 0}, 3.8f}};
    FieldPotentialQuery query;
    query.mover = {3};
    query.target = {2};
    query.front_regiment = {1};
    query.front_pinned = true;
    query.observations = observations;
    query.reservations = allocated;
    const auto potential = EvaluateFieldPotential(world, navigation, query);
    REQUIRE(potential.selected);
    CHECK(FieldOption(potential, FieldSector::RearLeft).rejection == FieldRejection::ReservedWidth);
    CHECK(FieldOption(potential, FieldSector::RearRight).rejection == FieldRejection::ReservedWidth);
    CHECK(potential.candidates[*potential.selected].sector == FieldSector::LeftFlank);
}

TEST_CASE("runtime.field_flank_commitment_releases_an_approach_that_has_become_frontal") {
    const auto scenario = OpenField();
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    const GridNavigationService navigation(scenario.obstacles, 1.f, 61, 61, {-30, -30, 0});
    std::array observations{Sight(world, {2})};
    FieldPotentialQuery query;
    query.mover = {3};
    query.target = {2};
    query.front_regiment = {1};
    query.front_pinned = true;
    query.observations = observations;
    const auto before = EvaluateFieldPotential(world, navigation, query);
    REQUIRE(before.selected);
    REQUIRE(before.candidates[*before.selected].sector == FieldSector::RearLeft);
    query.committed = before.candidates[*before.selected].pose;
    world.regiments[1].pose.yaw = Pi;
    observations.front() = Sight(world, {2});
    const auto turned = EvaluateFieldPotential(world, navigation, query);
    REQUIRE(turned.selected);
    CHECK_FALSE(IsFieldManeuver(turned.candidates[*turned.selected].sector));
    CHECK(FieldOption(turned, FieldSector::RearLeft).rejection == FieldRejection::Commitment);
}

TEST_CASE("runtime.field_reported_target_survives_hidden_roster_changes_in_planning") {
    auto scenario = OpenField();
    scenario.obstacles = {{1.8f, -7.f, 2.4f, 7.f, true, TerrainFeature::StoneWall}};
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &live = created.value;
    const auto &hierarchy = live.command_state->hierarchy;
    const auto observed = c::BuildSituation(live, hierarchy, {10}, live.tick);
    REQUIRE(observed.value);
    REQUIRE(std::ranges::find(observed.value->contacts, RegimentId{2}, &c::KnownContact::regiment) ==
            observed.value->contacts.end());
    c::SituationReport delivered;
    delivered.sender = {11};
    delivered.recipient = {10};
    delivered.situation.contacts.push_back(Sight(live, {2}));
    live.command_state->nodes.front().reports.push_back(delivered);
    auto casualties = live;
    auto *hidden = FindRegiment(casualties, RegimentId{2});
    REQUIRE(hidden);
    for (const auto id : hidden->units)
        FindUnit(casualties, id)->alive = false;
    hidden->units.clear();

    const GridNavigationService navigation(scenario.obstacles, 1.f, 81, 81, {-40, -40, 0});
    REQUIRE(c::UpdateCommand(live, navigation).status == c::StubStatus::Ready);
    REQUIRE(c::UpdateCommand(casualties, navigation).status == c::StubStatus::Ready);
    const auto &expected = live.command_state->nodes.front().sent_tasks;
    const auto &actual = casualties.command_state->nodes.front().sent_tasks;
    REQUIRE_FALSE(expected.empty());
    CHECK(expected == actual);
}

TEST_CASE("runtime.field_issues_the_scored_hold_when_support_would_overextend") {
    auto scenario = OpenField();
    scenario.regiments[1].formation.shape = FormationShape::Square;
    scenario.regiments[2].pose.position = {2.f, -34.f, 0};
    for (auto &unit : scenario.units)
        if (unit.regiment == RegimentId{3})
            unit.pose = scenario.regiments[2].pose;
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    const GridNavigationService navigation(scenario.obstacles, 1.f, 81, 81, {-40, -40, 0});
    const std::array observations{Sight(world, {2})};
    FieldPotentialQuery query;
    query.mover = {3};
    query.target = {2};
    query.front_regiment = {1};
    query.observations = observations;
    query.assignment = &scenario.command_setup->missions.front();
    const auto plan = EvaluateFieldPotential(world, navigation, query);
    REQUIRE(plan.selected);
    REQUIRE(plan.candidates[*plan.selected].sector == FieldSector::Hold);
    REQUIRE(c::UpdateCommand(world, navigation).status == c::StubStatus::Ready);
    const auto &assignments = world.command_state->nodes.front().sent_tasks;
    const auto wing = std::ranges::find(assignments, c::NodeId{12}, &c::CommandTask::recipient);
    REQUIRE(wing != assignments.end());
    CHECK(wing->action == c::TaskKind::HoldArea);
    CHECK(wing->intent.objective_position == plan.candidates[*plan.selected].pose.position);
    const auto readback = InspectFieldPotential(world, navigation, RegimentId{3});
    REQUIRE(readback.selected);
    CHECK(readback.candidates[*readback.selected].sector == FieldSector::Hold);
    CHECK(readback.candidates[*readback.selected].rejection == FieldRejection::None);
}

TEST_CASE("runtime.field_readback_does_not_select_an_unreachable_dispatched_front") {
    const auto scenario = OpenField();
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    const GridNavigationService original(scenario.obstacles, 1.f, 81, 81, {-40, -40, 0});
    REQUIRE(c::UpdateCommand(world, original).status == c::StubStatus::Ready);
    const auto &orders = world.command_state->nodes.front().sent_tasks;
    const auto lead = std::ranges::find(orders, c::NodeId{11}, &c::CommandTask::recipient);
    REQUIRE(lead != orders.end());
    REQUIRE(lead->action == c::TaskKind::Attack);

    // Block the flank-most file at the arrival point while leaving the officer's sightline open.
    world.scenario.obstacles = {{3.05f, 1.70f, 3.40f, 2.50f, false, TerrainFeature::River}};
    const GridNavigationService closed(world.scenario.obstacles, 1.f, 81, 81, {-40, -40, 0});
    const auto preview = InspectFieldPotential(world, closed, RegimentId{1});
    REQUIRE_FALSE(preview.observations.empty());
    CHECK(FieldOption(preview, FieldSector::Front).rejection != FieldRejection::None);
    CHECK_FALSE(preview.selected);
}

TEST_CASE("runtime.field_readback_does_not_replace_a_still_dispatched_flank_with_a_fallback") {
    auto scenario = OpenField();
    AddFieldRegiment(scenario, {2}, {4}, {{-95.f, 0, 0}, 0});
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    const GridNavigationService navigation(scenario.obstacles, 1.f, 121, 81, {-100, -40, 0});
    c::TaskId dispatched;
    for (unsigned tick = 0; tick < 100 && !dispatched; ++tick) {
        REQUIRE(Step(world, {}, {}, navigation));
        const auto &orders = world.command_state->nodes.front().sent_tasks;
        const auto wing = std::ranges::find(orders, c::NodeId{12}, &c::CommandTask::recipient);
        if (wing != orders.end() && wing->action == c::TaskKind::Flank)
            dispatched = wing->id;
    }
    REQUIRE(dispatched);
    const auto before = InspectFieldPotential(world, navigation, RegimentId{3});
    REQUIRE(before.selected);
    REQUIRE(before.candidates[*before.selected].sector == FieldSector::RearLeft);
    auto *reserve = FindRegiment(world, RegimentId{4});
    REQUIRE(reserve);
    const Vec3 advance{87.f, 0, 0};
    reserve->pose.position = reserve->pose.position + advance;
    for (const auto id : reserve->units) {
        auto *unit = FindUnit(world, id);
        unit->pose.position = unit->pose.position + advance;
    }
    const auto after = InspectFieldPotential(world, navigation, RegimentId{3});
    CHECK(FieldOption(after, FieldSector::RearLeft).rejection == FieldRejection::RearScreened);
    CHECK_FALSE(after.selected);
    const auto &orders = world.command_state->nodes.front().sent_tasks;
    const auto wing = std::ranges::find(orders, c::NodeId{12}, &c::CommandTask::recipient);
    REQUIRE(wing != orders.end());
    CHECK(wing->id == dispatched);
    CHECK(wing->action == c::TaskKind::Flank);
}
