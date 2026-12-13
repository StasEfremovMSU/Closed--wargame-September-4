#include "battle/RegimentShadow.h"
#include "doctest.h"
#include "json.hpp"

namespace {
using namespace battle;
using namespace battle::command;
using namespace battle::regiment_shadow;
using nlohmann::json;

json FixturePolicy() {
    const auto count = FeatureNames.size();
    std::vector<double> mean(count), scale(count, 1.), first(count), second(count);
    mean[0] = 4;
    scale[0] = 2;
    first[0] = 3;
    second[1] = -2;
    return {
        {"schema_version", 1},
        {"feature_names", FeatureNames},
        {"normalization", {{"mean", mean}, {"scale", scale}}},
        {"layers", {
            {{"activation", "relu"}, {"weight", {first, second}}, {"bias", {-1., 1.}}},
            {{"activation", "linear"}, {"weight", {{2., 4.}}}, {"bias", {0.5}}}
        }}
    };
}

struct DecisionFixture {
    CommandNode node{.id = {7}, .parent = {10}, .level = Level::Regiment, .team = 1,
                     .commander = {23}, .regiment = {31}};
    OfficerProfile profile{.officer = {23}, .aggression = .75f, .caution = .25f};
    LocalSituation situation{
        .observer = {7}, .tick = 402,
        .own = {.living = 8, .initial = 10, .pose = {{18, 30, 0}, 0}, .morale = .75f,
                .cohesion = .5f, .fatigue = .25f, .ammunition_fraction = .125f, .under_ranged_fire = true},
        .rally_point = {2, 31, 0},
        .contacts = {
            {.command = {55}, .regiment = {2}, .allegiance = Allegiance::Enemy, .team = 2,
             .estimated_pose = {{24, 34, 0}, 0}, .estimated_strength = 12.f, .observed_tick = 401, .confidence = 1},
            {.command = {8}, .regiment = {4}, .allegiance = Allegiance::Friendly, .team = 1,
             .estimated_pose = {{19, 34, 0}, 0}, .estimated_strength = 5.f, .observed_tick = 401, .confidence = 1},
            {.command = {77}, .regiment = {5}, .allegiance = Allegiance::Friendly, .team = 1,
             .estimated_pose = {{21, 28, 0}, 0}, .estimated_strength = 7.f, .observed_tick = 401, .confidence = 1},
            {.command = {61}, .regiment = {3}, .allegiance = Allegiance::Enemy, .team = 2,
             .estimated_pose = {{29, 34, 0}, 0}, .estimated_strength = 11.f, .observed_tick = 401, .confidence = .5f}
        }};
    BrainMemory memory{.state = FsmState::Attacking, .active_task = {81}, .task_status = TaskStatus::Active, .goal = {23, 31, 0},
                       .recent_decisions = {{}}};
    CommandTask assignment{.id = {81}, .parent_task = {63}, .issuer = {10}, .recipient = {7},
                           .action = TaskKind::Attack,
                           .intent = {.objective_position = {24, 32, 0}, .target_regiment = {2}},
                           .authority = {.initiative = InitiativePolicy::WithinIntent, .may_pursue = true,
                                         .pursuit_limit_m = 10.f},
                           .created_tick = 302, .status = TaskStatus::Active};
    BrainContext context{.tick = 402, .node = &node, .profile = &profile, .situation = &situation,
                         .memory = &memory, .orders = {&assignment, 1}};
    std::array<RegimentId, 2> group{{node.regiment, {4}}};
    DecisionProposal baseline{.node = {7}, .level = Level::Regiment, .source_task = {81}, .next_memory = memory};
};
}

TEST_CASE("integration.regiment_shadow scores the campaign schema with normalization and ReLU") {
    const auto policy = Policy::Parse(FixturePolicy().dump());
    REQUIRE(policy);
    FeatureVector features{};
    features[0] = 8.;
    features[1] = 2.;
    const auto score = policy->Score(features);
    REQUIRE(score);
    CHECK(*score == doctest::Approx(10.5));

    features[0] = 2.;
    features[1] = 0.;
    const auto other = policy->Score(features);
    REQUIRE(other);
    CHECK(*other == doctest::Approx(4.5));
}

TEST_CASE("integration.regiment_shadow rejects unusable weights and arithmetic") {
    CHECK_FALSE(Policy::Load(std::filesystem::path{BATTLE_SOURCE_DIR} / "absent-regiment-policy.json"));
    CHECK_FALSE(Policy::Parse("{"));
    auto model = FixturePolicy();
    model["feature_names"][0] = "unexpected";
    CHECK_FALSE(Policy::Parse(model.dump()));
    model = FixturePolicy();
    model["normalization"]["scale"][0] = 0;
    CHECK_FALSE(Policy::Parse(model.dump()));
    model = FixturePolicy();
    model["layers"][1]["weight"][0].push_back(1);
    CHECK_FALSE(Policy::Parse(model.dump()));
    model = FixturePolicy();
    const auto policy = Policy::Parse(model.dump());
    REQUIRE(policy);
    FeatureVector features{};
    features[0] = std::numeric_limits<double>::quiet_NaN();
    CHECK_FALSE(policy->Score(features));
}

TEST_CASE("integration.regiment_shadow encodes the campaign observation in the regiment frame") {
    DecisionFixture f;
    const auto features = Features(f.context, f.assignment, f.group, Action::Hold,
                                   {Action::Attack, Vec3{24, 34, 0}, {2}});
    // Checked against the campaign order, geometry and first-person contacts in the fixture.
    const FeatureVector expected{
        20.1, 8, 10, .75, .25, .5, 0, .125, 1, 2, 23, 12, 6, 4, 1, 0,
        13, 20, 1, 1, 4, .75, .25, 6, 2, -16, 1, 1, 0, 0, 0, 0,
        0, 1, 0, 0, 0, 1, 5, 6, 2, 5, 1, 1, 0, 0, 0, 1, 0, 0, 6, 4, 0,
    };
    CHECK(features == expected);
}

TEST_CASE("integration.regiment_shadow keeps only alternatives permitted by the active assignment") {
    DecisionFixture f;
    const auto compare = [&](bool blocked = false) {
        return Candidates({f.context, f.baseline, f.group, blocked});
    };
    auto candidates = compare();
    REQUIRE(candidates.size() == 2);
    CHECK(candidates[0].action == Action::Fsm);
    CHECK(candidates[1].action == Action::Attack);
    CHECK(candidates[1].target == RegimentId{2});

    f.assignment.authority.pursuit_limit_m = 1.f;
    CHECK(compare().size() == 1);
    f.assignment.intent.target_regiment = {900};
    f.assignment.authority.pursuit_limit_m.reset();
    CHECK(compare().size() == 1);

    CHECK(compare(true).empty());
    f.assignment.priority = PlayerOrderPriority;
    CHECK(compare().empty());
    f.assignment.priority = 0;
    f.situation.own.panic = true;
    CHECK(compare().empty());
}

TEST_CASE("integration.regiment_shadow scope owns its observer through nested registrations") {
    int first = 0, second = 0;
    RegimentDecisionObserver registration{&first, nullptr};
    REQUIRE(CurrentRegimentDecisionObserver() == nullptr);
    {
        const ScopedRegimentDecisionObserver outer(registration);
        registration.user = nullptr;
        REQUIRE(CurrentRegimentDecisionObserver() != nullptr);
        CHECK(CurrentRegimentDecisionObserver()->user == &first);
        {
            const ScopedRegimentDecisionObserver inner(RegimentDecisionObserver{&second, nullptr});
            REQUIRE(CurrentRegimentDecisionObserver() != nullptr);
            CHECK(CurrentRegimentDecisionObserver()->user == &second);
        }
        CHECK(CurrentRegimentDecisionObserver()->user == &first);
    }
    CHECK(CurrentRegimentDecisionObserver() == nullptr);
}

TEST_CASE("integration.regiment_shadow considers a reachable station inside a defense assignment") {
    DecisionFixture f;
    f.assignment.action = TaskKind::Defend;
    f.assignment.intent.objective_radius_m = 8.f;
    const auto choices = Candidates({f.context, f.baseline, f.group, false, {}, {},
        [](Vec3 destination) { return destination.x > 26.f; }});
    REQUIRE(choices.size() == 2);
    CHECK(choices[1].action == Action::Hold);
    REQUIRE(choices[1].destination);
    CHECK(choices[1].destination->x == doctest::Approx(28.4f));
    CHECK(choices[1].destination->y == doctest::Approx(32.f));
    const auto execution = ExecutionOrder(f.assignment, choices[1], f.node, {}, f.context.tick);
    REQUIRE(execution);
    CHECK(execution->type == OrderType::MoveTo);
    CHECK(execution->point == *choices[1].destination);
    CHECK(execution->issuer == f.node.commander);

    auto parent = f.assignment;
    parent.authority.pursuit_limit_m = 2.f;
    const std::array<const CommandTask *, 1> ancestors{&parent};
    CHECK(Candidates({f.context, f.baseline, f.group, false, {}, {}, {}, ancestors}).size() == 1);
    CHECK(Candidates({f.context, f.baseline, f.group, false, {}, {},
        [](Vec3) { return false; }}).size() == 1);

    f.assignment.authority.initiative = InitiativePolicy::AwaitOrders;
    CHECK(Candidates({f.context, f.baseline, f.group}).size() == 1);
}
