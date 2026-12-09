#pragma once

#include <algorithm>
#include <cmath>
#include <limits>
#include "battle/Formation.h"
#include "battle/Magic.h"
#include "battle/Navigation.h"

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
    battle::SpellOption Option = {})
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
        const bool bHero = Kind == Target::HeroAlly || Kind == Target::HeroEnemy || Kind == Target::HeroAny;
        float Closest = std::numeric_limits<float>::max();
        const auto ConsiderUnit = [&](const battle::UnitState& Unit, bool bIndividual)
        {
            const auto Offset = Point - Unit.pose.position;
            const float Distance = std::hypot(Offset.x, Offset.y);
            if (Distance > PickRadius || Distance >= Closest)
                return;
            Closest = Distance;
            Cast.target = bIndividual ? Unit.id : battle::UnitId{};
            Cast.regiment = Unit.regiment;
            Cast.pose = Unit.pose;
        };
        if (Spell == battle::SpellKind::BookTimeRift)
        {
            for (const auto& Pending : World.magic_casts)
                if (Pending.due_tick && Pending.caster != Caster.id)
                    if (const auto* Unit = battle::FindUnit(World, Pending.caster);
                        Unit && Unit->alive && battle::UnitTeam(World, *Unit) != battle::UnitTeam(World, Caster))
                        ConsiderUnit(*Unit, true);
        }
        else if (Spell == battle::SpellKind::BookTimeReturn)
        {
            for (const auto& Officer : World.officers)
                if (const auto* Unit = battle::FindUnit(World, Officer.unit); Unit && !Unit->alive)
                    ConsiderUnit(*Unit, true);
            for (const auto& Unit : World.units)
                if (!Unit.alive && battle::IsElephant(Unit.platform))
                    ConsiderUnit(Unit, true);
        }
        else if (bHero)
        {
            for (const auto& Officer : World.officers)
                if (const auto* Unit = battle::FindUnit(World, Officer.unit); Unit && Unit->alive)
                    ConsiderUnit(*Unit, true);
            for (const auto& Unit : World.units)
                if (Unit.alive && battle::IsElephant(Unit.platform))
                    ConsiderUnit(Unit, true);
        }
        else if (Spell == battle::SpellKind::BookGraveWingedDemon)
        {
            for (const auto& Unit : World.units)
                if (Unit.alive)
                    ConsiderUnit(Unit, true);
        }
        else if (Kind == Target::FallenAlly)
        {
            for (const auto& Unit : World.units)
                if (Unit.regiment && !Unit.alive && Unit.fallen_magic_tick)
                    ConsiderUnit(Unit, true);
        }
        else
        {
            // Figures are more precise than the formation footprint when regiments overlap.
            for (const auto& Unit : World.units)
                if (Unit.regiment && Unit.alive)
                    ConsiderUnit(Unit, false);
            if (battle::SpellCanTargetHero(Spell))
                for (const auto& Officer : World.officers)
                    if (const auto* Unit = battle::FindUnit(World, Officer.unit); Unit && Unit->alive && !Unit->regiment)
                        ConsiderUnit(*Unit, true);
            if (!Cast.regiment && !Cast.target)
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
