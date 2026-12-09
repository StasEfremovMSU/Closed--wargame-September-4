#pragma once

#include <algorithm>
#include <cmath>
#include <limits>
#include "Math/Box.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/Optional.h"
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
    if (IsHeroTarget(Kind))
    {
        for (const auto& Officer : World.officers)
            if (const auto* Unit = battle::FindUnit(World, Officer.unit); Unit && Unit->alive)
                Visit(*Unit, true);
        for (const auto& Unit : World.units)
            if (Unit.alive && battle::IsElephant(Unit.platform))
                Visit(Unit, true);
    }
    else if (Kind == Target::FallenAlly)
    {
        for (const auto& Unit : World.units)
            if (Unit.regiment && !Unit.alive && Unit.fallen_magic_tick)
                Visit(Unit, true);
    }
    else
    {
        const bool bIndividual = battle::SpellTargetsIndividual(Spell);
        const bool bHero = battle::SpellCanTargetHero(Spell);
        for (const auto& Unit : World.units)
        {
            if (!Unit.alive || (!Unit.regiment && !bHero))
                continue;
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
    const FVector& Origin, const FVector& Ray, const TOptional<FVector>& Ground, LocateFigure Locate)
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
    RegimentSpellTargets::ForEachFigure(World, Spell, Profile->target, [&](const battle::UnitState& Unit, bool)
    {
        const auto Feet = Locate(Unit.pose.position);
        const bool bMounted = Unit.troop == battle::UnitTroop::Mounted;
        const bool bEngine = battle::IsSiegeEngine(Unit.platform);
        const double Width = !Unit.alive ? 70. : bEngine || battle::IsElephant(Unit.platform) ? 105. : bMounted ? 68. : 42.;
        const double Height = !Unit.alive ? 45. : bEngine ? 145. : battle::IsElephant(Unit.platform) ? 310. : bMounted ? 255. : 185.;
        const FBox Body(Feet - FVector(Width, Width, 8.), Feet + FVector(Width, Width, Height));
        if (Body.IsInsideOrOn(Origin))
            return;
        const double Reach = FMath::Min(Closest, FVector::Dist(Origin, Feet) + (Width + Height));
        FVector Hit, Normal;
        float Fraction = 0.f;
        if (FMath::LineExtentBoxIntersection(Body, Origin, Origin + Direction * Reach,
            FVector::ZeroVector, Hit, Normal, Fraction) && Fraction * Reach < Closest)
        {
            Closest = Fraction * Reach;
            Picked = &Unit;
        }
    });
    return Picked;
}

inline std::optional<battle::Command> RegimentTacticalSpellSelfTarget(const battle::World& World,
    const battle::UnitState& Caster, battle::SpellKind Spell, battle::SpellBoost Boost = {}, int ExtraMana = 0,
    int RangeMana = 0)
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
    return battle::CanTargetSpell(World, Cast) ? std::optional(Cast) : std::nullopt;
}

// Select the geometry under the pointer first, then validate the selected object with BattleCore.
// A blank or incompatible click must not redirect a spell to a different regiment.
inline std::optional<battle::Command> RegimentTacticalSpellTarget(const battle::World& World,
    const battle::UnitState& Caster, battle::SpellKind Spell, battle::Vec3 Point, float PickRadius,
    uint32_t SiegeSegment = 0, battle::SpellBoost Boost = {}, int ExtraMana = 0, int RangeMana = 0,
    battle::UnitId PointedFigure = {})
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
    if (Profile->target == Target::Self)
        return RegimentTacticalSpellSelfTarget(World, Caster, Spell, Boost, ExtraMana, RangeMana);
    if (Profile->target == Target::Ground || Profile->target == Target::Structure)
    {
        Cast.pose.position = Point;
        Cast.siege_segment = SiegeSegment;
    }
    else
    {
        const auto Kind = Profile->target;
        float Closest = std::numeric_limits<float>::max();
        const auto ConsiderUnit = [&](const battle::UnitState& Unit, bool bIndividual)
        {
            if (PointedFigure && Unit.id != PointedFigure)
                return;
            const auto Offset = Point - Unit.pose.position;
            const float Distance = std::hypot(Offset.x, Offset.y);
            if (Distance > PickRadius || Distance >= Closest)
                return;
            Closest = Distance;
            Cast.target = bIndividual ? Unit.id : battle::UnitId{};
            Cast.regiment = Unit.regiment;
            Cast.pose = Unit.pose;
        };
        RegimentSpellTargets::ForEachFigure(World, Spell, Kind, ConsiderUnit);
        if (Spell == battle::SpellKind::BookThunderLightning && !Cast.target)
            return {};
        if (!PointedFigure && !Cast.regiment && !Cast.target && !RegimentSpellTargets::IsHeroTarget(Kind) &&
            Kind != Target::FallenAlly)
        {
            for (const auto& Regiment : World.regiments)
            {
                if (Regiment.units.empty())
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
    if (Cast.spell == battle::SpellKind::BookAirTeleport)
    {
        const auto Preview = battle::PreviewSpellCast(World, Caster.id, Cast.spell, Cast.spell_boost,
            Cast.spell_extra_mana, Cast.spell_additional_range_mana);
        if (battle::Distance(Caster.pose.position, Point) > Preview.range_m)
            return {};
    }
    else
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
