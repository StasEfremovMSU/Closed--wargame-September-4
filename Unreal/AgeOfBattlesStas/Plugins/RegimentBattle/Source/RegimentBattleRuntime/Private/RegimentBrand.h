#pragma once

#include "Internationalization/Text.h"

namespace RegimentBrand
{
inline FText Title() { return NSLOCTEXT("RegimentBrand", "Title", "BANNERS OF REALMS"); }
inline FText RussianTitle() { return NSLOCTEXT("RegimentBrand", "RussianTitle", "БОР · Знамёна миров"); }
inline FText Subtitle() { return NSLOCTEXT("RegimentBrand", "Subtitle", "Wargames Realms: BOR"); }
inline FText Motto()
{
    return NSLOCTEXT("RegimentBrand", "Motto", "Командуй армией. Возглавь свой полк. Измени ход истории.");
}
}
