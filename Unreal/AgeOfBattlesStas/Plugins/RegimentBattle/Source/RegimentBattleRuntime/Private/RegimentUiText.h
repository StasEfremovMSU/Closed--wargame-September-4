#pragma once

#include "HAL/PlatformProperties.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/Text.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace RegimentUiText
{
inline bool IsEnglishRequested(const TCHAR* CommandLine)
{
    FString RequestedLanguage;
    if (!FParse::Value(CommandLine, TEXT("-language="), RequestedLanguage))
        FParse::Value(CommandLine, TEXT("-culture="), RequestedLanguage);
    return RequestedLanguage.Equals(TEXT("en"), ESearchCase::IgnoreCase) ||
        RequestedLanguage.StartsWith(TEXT("en-"), ESearchCase::IgnoreCase) ||
        RequestedLanguage.StartsWith(TEXT("en_"), ESearchCase::IgnoreCase);
}

inline bool IsEnglish()
{
    if (FPlatformProperties::RequiresCookedData())
    {
        // Unreal can fall back to English engine resources even when no English BOR UI was requested.
        static const bool bEnglishRequested = IsEnglishRequested(FCommandLine::Get());
        return bEnglishRequested;
    }
    return FInternationalization::Get().GetCurrentLanguage()->GetTwoLetterISOLanguageName() == TEXT("en");
}

inline FText ForLanguage(const FText& Russian, const FText& English)
{
    return IsEnglish() ? English : Russian;
}
}
