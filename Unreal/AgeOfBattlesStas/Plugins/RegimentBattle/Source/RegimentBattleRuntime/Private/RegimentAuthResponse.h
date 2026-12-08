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

bool IsToken(const FString& Token);
FResponse ParseResponse(EOperation Operation, int32 Status, const FString& Body);
}
