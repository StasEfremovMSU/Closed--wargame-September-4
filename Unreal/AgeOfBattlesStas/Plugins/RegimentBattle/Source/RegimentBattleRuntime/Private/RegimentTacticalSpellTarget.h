#pragma once

#include <algorithm>
#include <cmath>
#include <limits>
#include "Containers/Array.h"
#include "Math/Box.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/Optional.h"
#include "Templates/Function.h"
#include "battle/Formation.h"
#include "battle/Magic.h"
#include "battle/Navigation.h"

namespace RegimentSpellTargets
{
inline bool IsHeroTarget(battle::SpellTarget Kind)
{
    using Target = battle::SpellTarget;
    return Kind == Target::HeroAlly || Kind == Target::HeroEnemy || Kind == Target::HeroAny;
}

template <typename Visitor>
void ForEachFigure(const battle::World& World, battle::SpellKind Spell, battle::SpellTarget Kind, Visitor Visit)
{
    using Target = battle::SpellTarget;
    const bool bCanTargetMonster = battle::SpellCanTargetMonster(Spell);
    const auto IsMonster = [](const battle::UnitState& Unit)
    {
        return battle::EffectiveMonsterKind(Unit) != battle::MonsterKind::None;
    };
    if (Spell == battle::SpellKind::BookTimeRift)
    {
        for (const auto& Pending : World.magic_casts)
            if (Pending.due_tick > World.tick && !Pending.time_rift)
                if (const auto* Unit = battle::FindUnit(World, Pending.caster); Unit && Unit->alive)
                    Visit(*Unit, true);
    }
    else if (Spell == battle::SpellKind::BookTimeReturn)
    {
        for (const auto& Unit : World.units)
            if (battle::IsTimeReturnTarget(World, Unit))
                Visit(Unit, true);
    }
    else if (IsHeroTarget(Kind))
    {
        for (const auto& Officer : World.officers)
            if (const auto* Unit = battle::FindUnit(World, Officer.unit); Unit && Unit->alive && !IsMonster(*Unit))
                Visit(*Unit, true);
        for (const auto& Unit : World.units)
            if (Unit.alive && (IsMonster(Unit) ? bCanTargetMonster : battle::IsElephant(Unit.platform)))
                Visit(Unit, true);
    }
    else if (Kind == Target::FallenAlly)
    {
        for (const auto& Unit : World.units)
            if (Unit.regiment && !Unit.alive && Unit.fallen_magic_tick && !IsMonster(Unit))
                Visit(Unit, true);
    }
    else
    {
        const bool bIndividual = battle::SpellTargetsIndividual(Spell) || Spell == battle::SpellKind::BookGraveWingedDemon;
        const bool bHero = battle::SpellCanTargetHero(Spell);
        for (const auto& Unit : World.units)
        {
            if (!Unit.alive)
                continue;
            if (IsMonster(Unit))
            {
                if (Unit.regiment || bCanTargetMonster)
                    Visit(Unit, true);
                continue;
            }
            const bool bHeroFigure = bHero && (battle::IsElephant(Unit.platform) ||
                std::ranges::find(World.officers, Unit.id, &battle::OfficerSpec::unit) != World.officers.end());
            if (Unit.regiment || bIndividual || bHeroFigure)
                Visit(Unit, bIndividual || bHeroFigure);
        }
    }
}
}

template <typename LocateFigure>
const battle::UnitState* RegimentSpellTargetFigureRay(const battle::World& World, battle::SpellKind Spell,
    const FVector& Origin, const FVector& Ray, const TOptional<FVector>& Ground, LocateFigure Locate,
    TFunction<FBox(const battle::UnitState&)> LocateCorpseBounds = {})
{
    using Target = battle::SpellTarget;
    const auto* Profile = battle::FindSpellSpec(Spell);
    if (!Profile || Profile->target == Target::Self || Profile->target == Target::Ground ||
        Profile->target == Target::Structure || Ray.IsNearlyZero())
        return nullptr;
    const auto Direction = Ray.GetSafeNormal();
    const auto GroundDistance = Ground ? FVector::Dist(Origin, *Ground) : std::numeric_limits<double>::max();
    double Closest = GroundDistance;
    const battle::UnitState* Picked = nullptr;
    FBox FrontBounds(ForceInit);
    struct FDragonHit
    {
        const battle::UnitState* Unit;
        FBox Bounds;
        double Reach;
    };
    TArray<FDragonHit, TInlineAllocator<8>> DragonHits;
    RegimentSpellTargets::ForEachFigure(World, Spell, Profile->target, [&](const battle::UnitState& Unit, bool)
    {
        FBox Body(ForceInit);
        if (!Unit.alive && LocateCorpseBounds)
            Body = LocateCorpseBounds(Unit);
        const bool bDragonCorpse = Body.IsValid && !Unit.alive && Unit.dragon_body_wound_limit;
        if (!Body.IsValid)
        {
            const auto Feet = Locate(Unit.pose.position);
            const bool bMounted = Unit.troop == battle::UnitTroop::Mounted;
            const bool bEngine = battle::IsSiegeEngine(Unit.platform);
            const bool bLargeBody = battle::EffectiveMonsterKind(Unit) == battle::MonsterKind::Troll ||
                battle::IsElephant(Unit.platform);
            const double Width = !Unit.alive ? 70. : bEngine || bLargeBody ? 105. : bMounted ? 68. : 42.;
            const double Height = !Unit.alive ? 45. : bEngine ? 145. : bLargeBody ? 310. : bMounted ? 255. : 185.;
            Body = FBox(Feet - FVector(Width, Width, 8.), Feet + FVector(Width, Width, Height));
        }
        if (Body.IsInsideOrOn(Origin))
            return;
        const double HitLimit = bDragonCorpse ? GroundDistance : Closest;
        const double Reach = FMath::Min(HitLimit, FVector::Dist(Origin, Body.GetCenter()) + Body.GetExtent().Size());
        FVector Hit, Normal;
        float Fraction = 0.f;
        if (!FMath::LineExtentBoxIntersection(Body, Origin, Origin + Direction * Reach,
            FVector::ZeroVector, Hit, Normal, Fraction))
            return;
        const double Depth = Fraction * Reach;
        if (Depth >= GroundDistance)
            return;
        if (bDragonCorpse)
            DragonHits.Add(FDragonHit{&Unit, Body, Reach});
        if (Depth < Closest)
        {
            Closest = Depth;
            Picked = &Unit;
            FrontBounds = Body;
        }
    });
    if (!Picked || Picked->alive || !Picked->dragon_body_wound_limit || DragonHits.Num() < 2)
        return Picked;

    // Where the ray crosses the same volume for two corpses, a raised wing
    // should not steal a click closer to the other dragon's torso.
    const auto AnchorDistanceSquared = [&](const battle::UnitState& Unit)
    {
        constexpr double FallenTorsoHeight = 100.;
        const FVector Offset = Locate(Unit.pose.position) + FVector::UpVector * FallenTorsoHeight - Origin;
        const double AlongRay = FMath::Clamp(FVector::DotProduct(Offset, Direction), 0., GroundDistance);
        return (Offset - Direction * AlongRay).SizeSquared();
    };
    const battle::UnitState* Front = Picked;
    double NearestAnchor = AnchorDistanceSquared(*Front);
    for (const auto& Corpse : DragonHits)
    {
        if (Corpse.Unit == Front || !FrontBounds.Intersect(Corpse.Bounds))
            continue;
        const FBox Shared(FrontBounds.Min.ComponentMax(Corpse.Bounds.Min), FrontBounds.Max.ComponentMin(Corpse.Bounds.Max));
        FVector Hit, Normal;
        float Fraction = 0.f;
        if (!FMath::LineExtentBoxIntersection(Shared, Origin, Origin + Direction * Corpse.Reach,
            FVector::ZeroVector, Hit, Normal, Fraction))
            continue;
        const double Anchor = AnchorDistanceSquared(*Corpse.Unit);
        if (Anchor < NearestAnchor)
        {
            NearestAnchor = Anchor;
            Picked = Corpse.Unit;
        }
    }
    return Picked;
}

inline std::optional<battle::Command> RegimentTacticalSpellSelfTarget(const battle::World& World,
    const battle::UnitState& Caster, battle::SpellKind Spell, battle::SpellBoost Boost = {}, int ExtraMana = 0,
    int RangeMana = 0, battle::SpellOption Option = {})
{
    using Target = battle::SpellTarget;
    const auto* Profile = battle::FindSpellSpec(Spell);
    const auto* Book = battle::FindBookSpell(Spell);
    if (!Profile || (Book && Book->action == battle::BookAction::Teleport) ||
        (Profile->target != Target::Self && !battle::SpellCanTargetHero(Spell)))
        return {};

    battle::Command Cast;
    Cast.kind = battle::CommandKind::CastSpell;
    Cast.unit = Caster.id;
    Cast.target = Caster.id;
    Cast.spell = Spell;
    Cast.pose = Caster.pose;
    Cast.spell_boost = Boost;
    Cast.spell_extra_mana = ExtraMana;
    Cast.spell_additional_range_mana = RangeMana;
    Cast.spell_option = Option;
    return battle::CanTargetSpell(World, Cast) ? std::optional(Cast) : std::nullopt;
}

// Select the geometry under the pointer first, then validate the selected object with BattleCore.
// A blank or incompatible click must not redirect a spell to a different regiment.
inline std::optional<battle::Command> RegimentTacticalSpellTarget(const battle::World& World,
    const battle::UnitState& Caster, battle::SpellKind Spell, battle::Vec3 Point, float PickRadius,
    uint32_t SiegeSegment = 0, battle::SpellBoost Boost = {}, int ExtraMana = 0, int RangeMana = 0,
    battle::UnitId PointedFigure = {}, battle::SpellOption Option = {})
{
    using Target = battle::SpellTarget;
    const auto* Profile = battle::FindSpellSpec(Spell);
    if (!Profile)
        return {};

    battle::Command Cast;
    Cast.kind = battle::CommandKind::CastSpell;
    Cast.spell = Spell;
    Cast.unit = Caster.id;
    Cast.pose = Caster.pose;
    Cast.spell_boost = Boost;
    Cast.spell_extra_mana = ExtraMana;
    Cast.spell_additional_range_mana = RangeMana;
    Cast.spell_option = Option;
    if (Profile->target == Target::Self)
        return RegimentTacticalSpellSelfTarget(World, Caster, Spell, Boost, ExtraMana, RangeMana, Option);
    if (Profile->target == Target::Ground || Profile->target == Target::Structure)
    {
        Cast.pose.position = Point;
        if (Spell == battle::SpellKind::BookTimeStasis)
        {
            const auto Heading = Point - Caster.pose.position;
            if (std::hypot(Heading.x, Heading.y) > .001f)
                Cast.pose.yaw = std::atan2(Heading.y, Heading.x);
        }
        Cast.siege_segment = SiegeSegment;
    }
    else
    {
        const auto Kind = Profile->target;
        float Closest = std::numeric_limits<float>::max();
        const battle::UnitState* Picked = nullptr;
        const auto ConsiderUnit = [&](const battle::UnitState& Unit, bool bIndividual)
        {
            if (PointedFigure && Unit.id != PointedFigure)
                return;
            if (!PointedFigure && Spell == battle::SpellKind::BookTimeRift &&
                battle::UnitTeam(World, Unit) == battle::UnitTeam(World, Caster))
                return;
            const auto Offset = Point - Unit.pose.position;
            const float Distance = std::hypot(Offset.x, Offset.y);
            if (Distance > PickRadius || Distance >= Closest)
                return;
            Closest = Distance;
            Picked = &Unit;
            Cast.target = bIndividual ? Unit.id : battle::UnitId{};
            Cast.regiment = Unit.regiment;
            Cast.pose = Unit.pose;
        };
        RegimentSpellTargets::ForEachFigure(World, Spell, Kind, ConsiderUnit);
        if (Picked && battle::EffectiveMonsterKind(*Picked) != battle::MonsterKind::None &&
            !battle::SpellCanTargetMonster(Spell))
            return {};
        if ((Spell == battle::SpellKind::BookThunderLightning || Spell == battle::SpellKind::BookGraveWingedDemon ||
            Spell == battle::SpellKind::BookTimeRift || Spell == battle::SpellKind::BookTimeReturn) && !Cast.target)
            return {};
        if (!PointedFigure && !Cast.regiment && !Cast.target && !RegimentSpellTargets::IsHeroTarget(Kind) &&
            Kind != Target::FallenAlly)
        {
            for (const auto& Regiment : World.regiments)
            {
                if (Regiment.units.empty())
                    continue;
                const auto* Sole = Regiment.units.size() == 1 ? battle::FindUnit(World, Regiment.units.front()) : nullptr;
                if (Sole && battle::EffectiveMonsterKind(*Sole) != battle::MonsterKind::None)
                    continue;
                const auto Footprint = battle::Footprint(Regiment);
                const auto Offset = Point - Regiment.pose.position;
                const float Depth = std::abs(battle::Dot(Offset, battle::Forward(Regiment.pose.yaw)));
                const float Width = std::abs(battle::Dot(Offset, battle::Right(Regiment.pose.yaw)));
                const float Distance = std::hypot(Offset.x, Offset.y);
                if (Depth > Footprint.depth_m * .5f || Width > Footprint.width_m * .5f || Distance >= Closest)
                    continue;
                Closest = Distance;
                Cast.regiment = Regiment.id;
                Cast.pose = Regiment.pose;
            }
        }
        if (!Cast.target && !Cast.regiment)
            return {};
    }
    if (Spell == battle::SpellKind::BookAirTeleport)
        Cast.pose.position = Caster.pose.position;
    return battle::CanTargetSpell(World, Cast) ? std::optional(Cast) : std::nullopt;
}

// Preview the same landing footprint and displacement used when the spell resolves.
// The simulation rechecks placement at resolution because regiments can move during the cast.
inline std::optional<battle::Command> RegimentTacticalSpellDestination(const battle::World& World,
    const battle::UnitState& Caster, battle::Command Cast, battle::Vec3 Point)
{
    const auto* Book = battle::FindBookSpell(Cast.spell);
    const auto* Unit = battle::FindUnit(World, Cast.target);
    const auto* Regiment = battle::FindRegiment(World, Cast.regiment);
    Cast.unit = Caster.id;
    Cast.pose.position = Point;
    if (!Book || Book->action != battle::BookAction::Teleport || (!Unit && !Regiment) ||
        !battle::CanTargetSpell(World, Cast))
        return {};

    const auto Start = Unit ? Unit->pose.position : Regiment->pose.position;
    auto Destination = Point;
    if (Cast.spell != battle::SpellKind::BookAirTeleport)
    {
        auto Direction = Point - Start;
        if (battle::Length(Direction) < .001f)
            Direction = battle::Forward(Caster.pose.yaw);
        Destination = Start + Direction * (float(std::max(1, Book->magnitude)) / battle::Length(Direction));
    }

    const auto& Bounds = World.scenario.field_bounds;
    const battle::Pose Landing{Destination, Unit ? Unit->pose.yaw : Regiment->pose.yaw};
    const auto Footprint = Unit ? battle::FormationFootprint{.6f, .6f} : battle::Footprint(*Regiment);
    if ((Bounds && (std::abs(Destination.x) > Bounds->half_width_m ||
                    std::abs(Destination.y) > Bounds->half_height_m)) ||
        !battle::FormationTerrainFits(World, Landing, Footprint) ||
        std::ranges::any_of(World.regiments, [&](const auto& Other)
        {
            return Other.id != Cast.regiment && !Other.units.empty() &&
                battle::RectanglesOverlap(Landing, Footprint, Other.pose, battle::Footprint(Other));
        }))
        return {};
    return Cast;
}
