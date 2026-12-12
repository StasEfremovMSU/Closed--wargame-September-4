#pragma once

#include "CoreTypes.h"

namespace RegimentDirectPossession
{
enum class EKind : uint8 { None, Hero, Monster };

// FRegimentFieldCard::Command stores either a picker node or a direct unit identity.
// The higher picker bits (61–63) are reserved for existing picker node types.
constexpr uint64 HeroFlag = uint64(1) << 59;
constexpr uint64 MonsterFlag = uint64(1) << 60;
constexpr uint64 DirectMask = HeroFlag | MonsterFlag;

constexpr EKind Kind(uint64 Command)
{
    switch (Command & DirectMask)
    {
    case HeroFlag: return EKind::Hero;
    case MonsterFlag: return EKind::Monster;
    default: return EKind::None;
    }
}

constexpr uint64 Command(uint64 Unit, EKind Type)
{
    return Unit | (Type == EKind::Hero ? HeroFlag : MonsterFlag);
}

constexpr uint64 Unit(uint64 Command)
{
    return Command & ~DirectMask;
}
}
