#include "RegimentAuthResponse.h"

#include "Misc/DateTime.h"
#include "Serialization/JsonReader.h"

namespace RegimentAuth
{
namespace
{
bool IsUtcExpiry(const FString& Value)
{
    const FString Utc = Value.EndsWith(TEXT("+00:00"), ESearchCase::CaseSensitive)
        ? Value.LeftChop(6) + TEXT("Z") : Value;
    if (Utc.Len() < 20 || Utc.Len() > 39 || !Utc.EndsWith(TEXT("Z"), ESearchCase::CaseSensitive) ||
        Utc[4] != '-' || Utc[7] != '-' || Utc[10] != 'T' || Utc[13] != ':' || Utc[16] != ':' ||
        (Utc.Len() != 20 && (Utc.Len() < 22 || Utc[19] != '.')))
        return false;
    for (int32 Index = 0; Index < Utc.Len() - 1; ++Index)
    {
        if (Index != 4 && Index != 7 && Index != 10 && Index != 13 && Index != 16 && Index != 19 &&
            (Utc[Index] < '0' || Utc[Index] > '9'))
            return false;
    }
    FDateTime Date;
    return FDateTime::ParseIso8601(*Utc, Date);
}

bool AtEndOfObject(TJsonReader<>& Reader, EJsonNotation& Notation)
{
    return Notation == EJsonNotation::ObjectEnd && !Reader.ReadNext(Notation) && Reader.GetErrorMessage().IsEmpty();
}
}

bool IsToken(const FString& Token)
{
    if (Token.IsEmpty() || Token.Len() > 512)
        return false;
    for (const TCHAR Char : Token)
    {
        if (!(Char >= 'a' && Char <= 'z') && !(Char >= 'A' && Char <= 'Z') &&
            !(Char >= '0' && Char <= '9') && Char != '-' && Char != '_' && Char != '.' && Char != '~' &&
            Char != '+' && Char != '/' && Char != '=')
            return false;
    }
    return true;
}

FResponse ParseResponse(EOperation Operation, int32 Status, const FString& Body)
{
    if (Operation == EOperation::Logout)
        return {Status == 204 && Body.IsEmpty() ? EResult::Accepted : EResult::Unavailable, {}};
    if (Status == 401)
        return {EResult::Rejected, {}};
    if (Status == 429)
        return {EResult::Throttled, {}};
    if (Status != 200)
        return {};

    const auto Reader = TJsonReaderFactory<>::Create(Body);
    EJsonNotation Notation;
    if (!Reader->ReadNext(Notation) || Notation != EJsonNotation::ObjectStart)
        return {};
    if (Operation == EOperation::Check)
    {
        if (Reader->ReadNext(Notation) && Notation == EJsonNotation::Boolean &&
            Reader->GetIdentifier().Equals(TEXT("authorized"), ESearchCase::CaseSensitive) && Reader->GetValueAsBoolean() &&
            Reader->ReadNext(Notation) && AtEndOfObject(*Reader, Notation))
            return {EResult::Accepted, {}};
        return {};
    }

    FString Token;
    FString ExpiresAt;
    for (int32 Index = 0; Index < 2; ++Index)
    {
        if (!Reader->ReadNext(Notation) || Notation != EJsonNotation::String)
            return {};
        const FString& Field = Reader->GetIdentifier();
        if (Field.Equals(TEXT("token"), ESearchCase::CaseSensitive) && Token.IsEmpty())
            Token = Reader->GetValueAsString();
        else if (Field.Equals(TEXT("expiresAt"), ESearchCase::CaseSensitive) && ExpiresAt.IsEmpty())
            ExpiresAt = Reader->GetValueAsString();
        else
            return {};
    }
    if (!Reader->ReadNext(Notation) || !AtEndOfObject(*Reader, Notation) || !IsToken(Token) || !IsUtcExpiry(ExpiresAt))
        return {};
    return {EResult::Accepted, MoveTemp(Token)};
}
}
