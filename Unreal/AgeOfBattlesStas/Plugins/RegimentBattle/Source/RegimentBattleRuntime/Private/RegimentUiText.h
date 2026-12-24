#pragma once

#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/Text.h"

namespace RegimentUiText
{
inline bool IsEnglish()
{
    return FInternationalization::Get().GetCurrentLanguage()->GetTwoLetterISOLanguageName() == TEXT("en");
}

inline FText ForLanguage(const FText& Russian, const FText& English)
{
    return IsEnglish() ? English : Russian;
}
}
