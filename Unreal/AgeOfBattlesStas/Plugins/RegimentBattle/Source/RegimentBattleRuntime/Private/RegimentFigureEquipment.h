#pragma once

#include "Math/Vector.h"
#include "RegimentEraCatalog.h"

inline bool RegimentUsesBayonetProfile(const FRegimentEraFaction* Faction, ERegimentEraRole Role)
{
    return Faction && Faction->Troops[int32(Role)].bBayonetMusket;
}

inline bool RegimentShowsBayonetMusket(const battle::UnitSpec& Unit, const FRegimentEraFaction* Faction)
{
    if (Unit.troop == battle::UnitTroop::Mounted)
        return false;
    if (Unit.archer)
        return Unit.ranged_weapon == battle::RangedWeapon::Musket;
    return RegimentUsesBayonetProfile(Faction,
        Unit.troop == battle::UnitTroop::Spearman ? ERegimentEraRole::Spearmen : ERegimentEraRole::Swords);
}

inline const FRegimentEraFirearm* RegimentMountedFirearm(const battle::UnitSpec& Unit, const FRegimentEraTroop* Profile)
{
    return Unit.troop == battle::UnitTroop::Mounted && Unit.ranged_attack &&
        Unit.ranged_weapon == battle::RangedWeapon::Musket && Profile && Profile->SecondaryFirearm
        ? &*Profile->SecondaryFirearm : nullptr;
}

inline constexpr battle::Tick RegimentMountedFirearmPoseTicks = 8;

inline bool RegimentShowsMountedFirearm(const FRegimentEraFirearm* Firearm, bool bProjectile, battle::Tick Age)
{
    return Firearm && bProjectile && Age < RegimentMountedFirearmPoseTicks;
}

struct FRegimentMountedFirearmPart
{
    FVector Center;
    FVector Size;
    double Pitch;
    bool bMetal;
};

struct FRegimentMountedFirearmModel
{
    FRegimentMountedFirearmPart Parts[4];
    double Muzzle;
};

inline const FRegimentMountedFirearmModel& RegimentMountedFirearmModel(ERegimentFirearmKind Kind)
{
    // Both models use the trigger hand as their origin and aim along X.
    static const FRegimentMountedFirearmModel Pistol{{
        {{18, 0, 0}, {36, 4, 4}, 0, true},
        {{11, 0, -3}, {28, 6, 6}, 0, false},
        {{-4, 0, -9}, {16, 6, 8}, 60, false},
        {{2, 0, 1}, {10, 7, 7}, 0, true},
    }, 36};
    static const FRegimentMountedFirearmModel Carbine{{
        {{32, 0, 0}, {66, 4, 4}, 0, true},
        {{20, 0, -3}, {56, 6, 6}, 0, false},
        {{-19, 0, -5}, {32, 7, 11}, 12, false},
        {{2, 0, 1}, {12, 8, 8}, 0, true},
    }, 65};
    return Kind == ERegimentFirearmKind::Pistol ? Pistol : Carbine;
}

inline bool RegimentShowsPolearm(const battle::UnitSpec& Unit, bool bMusket, const FRegimentEraTroop* MountedProfile)
{
    if (Unit.archer || bMusket)
        return false;
    if (Unit.troop == battle::UnitTroop::Mounted)
        return !MountedProfile || MountedProfile->MountedWeapon != ERegimentMountedWeapon::Blade;
    return Unit.troop == battle::UnitTroop::Spearman;
}
