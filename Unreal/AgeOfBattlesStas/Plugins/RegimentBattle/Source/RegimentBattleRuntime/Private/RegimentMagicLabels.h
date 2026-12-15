#pragma once

#include "Internationalization/Text.h"

THIRD_PARTY_INCLUDES_START
#include "battle/Types.h"
THIRD_PARTY_INCLUDES_END

namespace RegimentMagicLabels
{
inline FText MagicCircleName(battle::MagicSchool School)
{
    return School == battle::MagicSchool::Grave ? NSLOCTEXT("RegimentBattle", "DeathCircle", "Кольцо Смерти")
        : NSLOCTEXT("RegimentBattle", "PowerCircle", "Кольцо Власти");
}

inline FText BrokenMagicCircleName()
{
    return NSLOCTEXT("RegimentBattle", "BrokenCircle", "Кольцо разомкнуто");
}

inline FText MagicSchoolName(battle::MagicSchool School)
{
    switch (School)
    {
    case battle::MagicSchool::Fire: return NSLOCTEXT("RegimentBattle", "MagicSchoolFire", "Огонь");
    case battle::MagicSchool::Nature: return NSLOCTEXT("RegimentBattle", "MagicSchoolNature", "Живая природа");
    case battle::MagicSchool::Grave: return NSLOCTEXT("RegimentBattle", "MagicSchoolGrave", "Некромантия");
    case battle::MagicSchool::Air: return NSLOCTEXT("RegimentBattle", "MagicSchoolAir", "Воздух");
    case battle::MagicSchool::Water: return NSLOCTEXT("RegimentBattle", "MagicSchoolWater", "Вода");
    case battle::MagicSchool::Illusion: return NSLOCTEXT("RegimentBattle", "MagicSchoolIllusion", "Иллюзии");
    case battle::MagicSchool::Wolf: return NSLOCTEXT("RegimentBattle", "MagicSchoolWolf", "Снежный Волк");
    case battle::MagicSchool::Tiger: return NSLOCTEXT("RegimentBattle", "MagicSchoolTiger", "Саблезубый Тигр");
    case battle::MagicSchool::Aurochs: return NSLOCTEXT("RegimentBattle", "MagicSchoolAurochs", "Каменный Тур");
    case battle::MagicSchool::Thunder: return NSLOCTEXT("RegimentBattle", "MagicSchoolThunder", "Посох грома");
    case battle::MagicSchool::Absolute: return NSLOCTEXT("RegimentBattle", "MagicSchoolAbsolute", "Посох абсолюта");
    case battle::MagicSchool::Crown: return NSLOCTEXT("RegimentBattle", "MagicSchoolCrown", "Магия Медного Двора");
    case battle::MagicSchool::Time: return NSLOCTEXT("RegimentBattle", "MagicSchoolTime", "Магия времени");
    default: return FText::GetEmpty();
    }
}
}
