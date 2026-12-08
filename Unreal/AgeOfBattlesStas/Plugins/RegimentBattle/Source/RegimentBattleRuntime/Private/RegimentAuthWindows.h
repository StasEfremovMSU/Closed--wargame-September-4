#pragma once

#include "RegimentAuthResponse.h"
#include "IO/IoHash.h"

namespace RegimentAuth
{
// Zero selects the official HTTPS service and its Windows credential target.
uint16 TestPort();
FString CredentialTarget(uint16 Port);
FIoHash CredentialFingerprint(const FString& Token);
FString ReadCredential(const FString& Target);
bool StoreCredential(const FString& Target, const FString& Token);
bool ClearCredential(const FString& Target, const FIoHash& Expected);
FResponse SendRequest(EOperation Operation, uint16 Port, const FString& Token, const FString& LoginJson,
    double Deadline);
}
