#pragma once

#include "RegimentUiText.h"

#define LOCTEXT_NAMESPACE "RegimentBrand"

namespace RegimentBrand
{
inline FText Title() { return NSLOCTEXT("RegimentBrand", "Title", "BANNERS OF REALMS"); }
inline FText LocalTitle()
{
    return RegimentUiText::ForLanguage(
        LOCTEXT("RussianTitle", "БОР · Знамёна миров"),
        LOCTEXT("RussianTitleEnglish", "BOR · Banners of Realms"));
}
inline FText Subtitle() { return NSLOCTEXT("RegimentBrand", "Subtitle", "Wargames Realms: BOR"); }
inline FText Motto()
{
    return RegimentUiText::ForLanguage(
        LOCTEXT("Motto", "Командуй армией. Возглавь свой полк. Измени ход истории."),
        LOCTEXT("MottoEnglish", "Command an army. Lead your regiment. Change the course of history."));
}
}

#undef LOCTEXT_NAMESPACE
