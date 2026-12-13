#pragma once
#include "World.h"

namespace battle {
enum class SpellTarget { Ally, Enemy, FallenAlly, Any, Self, Ground, HeroAlly, HeroEnemy, HeroAny, ArmyAlly, ArmyEnemy, Structure };

struct SpellSpec {
    MagicSchool school;
    SpellTarget target;
    int mana_cost;
    int upkeep;
    float range_m;
    int power; // Subtracted from the defender's resistance on hostile spells with a check.
};

enum class BookAction {
    Status, FrontHits, SingleHit, ChainHit, Heal, Raise, GiveMana, TakeMana, Dispel, Barrier,
    Forest, DestroyStructure, Teleport, Reflect, Deflect, Redirect, Compel, Control, MoveAway, DepleteAmmo
};
enum class BookCheck { None, Resistance, CasterD20, TotemD6 };

struct BookModifiers {
    int attack{}, power{}, defense{}, ranged_accuracy{}, resistance{};
    float movement{1.f}, morale{};
    uint16_t flags{};
    int ranged_defense{}, ranged_range_steps{}, dread_checks{};
    bool suppress_melee_gain{};
    int mobility_penalty{};
    float ranged_range_penalty_m{};
    bool time_ghost_arrows{};
};

struct BookSpellSpec {
    SpellKind spell;
    SpellSpec spec;
    std::string_view id, name;
    uint8_t page;
    BookAction action;
    BookCheck check;
    uint8_t cycles;
    int magnitude;
    BookModifiers modifiers;
    bool circle_only;
};

std::span<const BookSpellSpec> AllBookSpells();
const BookSpellSpec *FindBookSpell(SpellKind);
bool MagicEffectHasModifiers(const World &, const MagicEffectState &, RegimentId, UnitId = {});
const UnitState *FindSolitaryMonster(const World &, const RegimentState &);
bool IsTransformedWolf(const World &, const MagicEffectState &, RegimentId, UnitId);

inline constexpr Tick MagicWindupTicks = 20;
inline constexpr Tick MagicRecoveryTicks = 120;
inline constexpr Tick WingedDemonContactDelayTicks = 63;
inline constexpr bool WingedDemonInFlight(const MagicCastState &cast, Tick tick) {
    return cast.spell == SpellKind::BookGraveWingedDemon && cast.due_tick && cast.due_tick <= tick;
}
inline constexpr int32_t StableManaCap = 30;
inline constexpr int32_t ShamanManaPerCycle = 6;
struct SpellCastPreview {
    int32_t mana{}, mana_cap{}, mana_cost{};
    int32_t lantern_mana{}, lantern_mana_cap{};
    float range_m{};
    int32_t power{};
    Tick ready_tick{};
    int32_t minimum_power_mana{}, minimum_range_mana{};
    bool boost_valid{}, power_ring{};
    int32_t minimum_area_mana{};
    float area_length_m{}, area_width_m{};
};
SpellCastPreview PreviewSpellCast(const World &, UnitId, SpellKind, SpellBoost = {}, int extra_mana = 0,
                                 int additional_range_mana = 0);
bool SpellCanTargetHero(SpellKind);
bool SpellCanTargetMonster(SpellKind);
bool SpellTargetsIndividual(SpellKind);
bool IsTimeReturnTarget(const World &, const UnitState &);
bool IsInTimeCorridor(const World &, RegimentId);
bool IsTimeSuspended(const World &, RegimentId, UnitId = {});
// Finalize returned casualties after a caller sets a terminal battle outcome.
void ExpireTimeReturns(World &);
UnitId PreviewFireBoltTarget(const World &, UnitId caster, RegimentId target);
const SpellSpec *FindSpellSpec(SpellKind);
// Available cards for a caster profile. Absolute borrows cards from the five human schools.
std::span<const SpellKind> SpellsForSchool(MagicSchool);
bool HasSpellSchool(const World &, UnitId caster, SpellKind);
// Explicit circle on the member's team, ordered by unit ID, including casualties.
std::vector<UnitId> MagicCircleRoster(const World &, UnitId member);
bool MagicCircleHasCasualties(const World &, std::span<const UnitId> roster);
bool CanDirectSpellCaster(const World &, UnitId caster);
bool IsShamanSchool(MagicSchool);
Tick MagicCycleTicks(const World &);
int32_t AvailableMana(const World &, UnitId);
int32_t SpellAvailableMana(const World &, UnitId, SpellKind);
bool CanTargetSpell(const World &, UnitId caster, RegimentId target, SpellKind);
bool CanTargetSpell(const World &, const Command &);
} // namespace battle
