#pragma once

#include "CoreMinimal.h"
#include "battle/World.h"

struct FRegimentFigureMotion;

namespace RegimentHeroism
{
battle::HeroEra Profile(FStringView Id);
bool IsPike(FName Archetype);
FText Message(const battle::BattleEvent& Event);
FText Tip(battle::HeroEra Era);
void Salute(FRegimentFigureMotion& Motion, float Weight);

struct FResponse
{
    void Observe(const battle::World& World, const battle::BattleEvent& Event);
    float Cheer(const battle::UnitState& Unit, battle::Tick Tick) const;
    float Knockdown(battle::UnitId Target, battle::Tick Tick) const;
    FText Notice(battle::Tick Tick) const;
    bool MusicianSignalAt(battle::Tick Tick) const;
    double MusicianPlayingWeight(battle::Tick Tick) const;
    bool HasPoseAt(battle::Tick Tick, bool bAnimateMusician = false) const;
    bool NeedsTimeAt(battle::Tick Tick, bool bAnimateMusician = false) const;
    bool IsLocal(const battle::UnitState& Unit) const;

    battle::Tick Start = 0;
    battle::UnitId Speaker{}, Musician{};

private:
    struct FFall
    {
        battle::UnitId Target;
        battle::Tick Start, End;
    };
    TArray<FFall, TInlineAllocator<6>> Falls;
    TArray<battle::UnitId, TInlineAllocator<6>> Staggered;
    battle::Tick StaggerTick = 0;
    battle::UnitId StaggerSource{};
    battle::Vec3 Center{};
    TSet<uint64> Witnesses;
    FText LastNotice;
    battle::Tick NoticeTick = 0;
};
}
