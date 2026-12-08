#pragma once

#include "RegimentAuthResponse.h"

namespace RegimentAuth
{
// Zero selects the official HTTPS service and its Windows credential target.
uint16 TestPort();
FString ReadCredential(uint16 Port);
bool StoreCredential(uint16 Port, const FString& Token);
bool ClearCredential(uint16 Port);
FResponse SendRequest(EOperation Operation, uint16 Port, const FString& Token, const FString& LoginJson,
    double Deadline);
}
