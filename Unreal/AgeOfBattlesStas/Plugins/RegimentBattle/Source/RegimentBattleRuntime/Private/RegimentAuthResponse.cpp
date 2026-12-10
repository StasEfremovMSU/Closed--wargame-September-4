#include "RegimentAuthResponse.h"

#include "Misc/DateTime.h"
#include "Serialization/JsonReader.h"

namespace RegimentAuth
{
namespace
{
bool HasFutureUtcExpiry(const FString& Value)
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
    return FDateTime::ParseIso8601(*Utc, Date) && Date > FDateTime::UtcNow();
}

bool AtEndOfObject(TJsonReader<>& Reader, EJsonNotation& Notation)
{
    return Notation == EJsonNotation::ObjectEnd && !Reader.ReadNext(Notation) && Reader.GetErrorMessage().IsEmpty();
}
}

bool IsToken(const FString& Token)
{
    if (Token.IsEmpty() || Token.Len() > MaxTokenBytes || Token[0] == '=')
        return false;
    bool bSawPadding = false;
    for (const TCHAR Char : Token)
    {
        if (Char == '=')
        {
            bSawPadding = true;
            continue;
        }
        if (bSawPadding ||
            (!(Char >= 'a' && Char <= 'z') && !(Char >= 'A' && Char <= 'Z') &&
             !(Char >= '0' && Char <= '9') && Char != '-' && Char != '_' && Char != '.' && Char != '~' &&
             Char != '+' && Char != '/'))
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
    FString Token;
    FString TokenType;
    FString TokenKind;
    FString TokenStatus;
    FString ExpiresAt;
    while (Reader->ReadNext(Notation) && Notation != EJsonNotation::ObjectEnd)
    {
        if (Notation == EJsonNotation::Error)
            return {};

        const FString& Field = Reader->GetIdentifier();
        FString* Value = nullptr;
        if (Field.Equals(TEXT("expiresAt"), ESearchCase::CaseSensitive))
            Value = &ExpiresAt;
        else if (Field.Equals(TEXT("tokenKind"), ESearchCase::CaseSensitive))
            Value = &TokenKind;
        else if (Field.Equals(TEXT("tokenStatus"), ESearchCase::CaseSensitive))
            Value = &TokenStatus;
        else if (Operation == EOperation::Login && Field.Equals(TEXT("token"), ESearchCase::CaseSensitive))
            Value = &Token;
        else if (Operation == EOperation::Login && Field.Equals(TEXT("tokenType"), ESearchCase::CaseSensitive))
            Value = &TokenType;

        if (Value)
        {
            if (Notation != EJsonNotation::String || !Value->IsEmpty() || Reader->GetValueAsString().IsEmpty())
                return {};
            *Value = Reader->GetValueAsString();
        }
        else if ((Notation == EJsonNotation::ObjectStart && !Reader->SkipObject()) ||
                 (Notation == EJsonNotation::ArrayStart && !Reader->SkipArray()))
        {
            return {};
        }
    }

    if (!AtEndOfObject(*Reader, Notation) || !HasFutureUtcExpiry(ExpiresAt) ||
        !TokenStatus.Equals(TEXT("active"), ESearchCase::CaseSensitive))
        return {};
    if (Operation == EOperation::Login &&
        (!TokenType.Equals(TEXT("Bearer"), ESearchCase::CaseSensitive) || !IsToken(Token)))
        return {};

    if (TokenKind.Equals(TEXT("service_access"), ESearchCase::CaseSensitive))
        return {EResult::Rejected, {}};
    if (!TokenKind.Equals(TEXT("access"), ESearchCase::CaseSensitive))
        return {};
    return {EResult::Accepted, MoveTemp(Token)};
}
}
