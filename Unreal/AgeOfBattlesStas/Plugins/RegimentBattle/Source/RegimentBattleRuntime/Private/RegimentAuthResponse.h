#pragma once

#include "CoreMinimal.h"
#include "RegimentAuthState.h"

namespace RegimentAuth
{
enum class EOperation { Login, Check, Logout };

struct FResponse
{
    EResult Result = EResult::Unavailable;
    FString Token;
};

// Windows Credential Manager stores ASCII bearer tokens as UTF-8 bytes.
inline constexpr int32 MaxTokenBytes = 2560;

bool IsToken(const FString& Token);
FResponse ParseResponse(EOperation Operation, int32 Status, const FString& Body);
}
