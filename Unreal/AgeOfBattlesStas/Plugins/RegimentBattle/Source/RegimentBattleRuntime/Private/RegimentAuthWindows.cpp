#include "RegimentAuthWindows.h"

#include "Containers/StringConv.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Crc.h"
#include "Misc/Parse.h"
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <sddl.h>
#include <wincred.h>
#include <winhttp.h>

namespace RegimentAuth
{
namespace
{
static_assert(MaxTokenBytes == CRED_MAX_CREDENTIAL_BLOB_SIZE);

FString CurrentUserSid()
{
    HANDLE ProcessToken = nullptr;
    if (!::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &ProcessToken))
        return {};
    alignas(TOKEN_USER) uint8 Buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    DWORD Bytes = 0;
    const bool bRead = ::GetTokenInformation(ProcessToken, TokenUser, Buffer, sizeof(Buffer), &Bytes) != FALSE;
    ::CloseHandle(ProcessToken);
    LPWSTR Sid = nullptr;
    if (!bRead || !::ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(Buffer)->User.Sid, &Sid))
        return {};
    FString Value(Sid);
    ::LocalFree(Sid);
    return Value;
}

// Credential Manager is scoped to the Windows user. The same lock covers that
// user's game instances, including instances in different desktop sessions.
class FCredentialLock
{
public:
    explicit FCredentialLock(const FString& Target)
    {
        static const FString UserSid = CurrentUserSid();
        if (UserSid.IsEmpty())
            return;
        const FString Name = FString::Printf(TEXT("Global\\WargamesRealms.AgeOfBattles.%s.%08x"), *UserSid,
            FCrc::StrCrc32(*Target));
        Handle = ::CreateMutexW(nullptr, FALSE, *Name);
        if (Handle)
        {
            const DWORD WaitResult = ::WaitForSingleObject(Handle, 200);
            bAcquired = WaitResult == WAIT_OBJECT_0 || WaitResult == WAIT_ABANDONED;
        }
    }

    ~FCredentialLock()
    {
        if (bAcquired)
            ::ReleaseMutex(Handle);
        if (Handle)
            ::CloseHandle(Handle);
    }

    FCredentialLock(const FCredentialLock&) = delete;
    FCredentialLock& operator=(const FCredentialLock&) = delete;
    explicit operator bool() const { return bAcquired; }

private:
    HANDLE Handle = nullptr;
    bool bAcquired = false;
};

class FHttpHandle
{
public:
    explicit FHttpHandle(HINTERNET InHandle) : Handle(InHandle) {}
    ~FHttpHandle() { if (Handle) ::WinHttpCloseHandle(Handle); }
    FHttpHandle(const FHttpHandle&) = delete;
    FHttpHandle& operator=(const FHttpHandle&) = delete;
    explicit operator bool() const { return Handle != nullptr; }
    HINTERNET Get() const { return Handle; }

private:
    HINTERNET Handle;
};

const TCHAR* RequestPath(EOperation Operation)
{
    switch (Operation)
    {
        case EOperation::Login: return TEXT("/login");
        case EOperation::Check: return TEXT("/auth/me");
        case EOperation::Logout: return TEXT("/auth/logout");
    }
    return TEXT("");
}
}

uint16 TestPort()
{
#if WITH_EDITOR && !UE_BUILD_SHIPPING
    static const uint16 Port = []
    {
        int32 Value = 0;
        if (FParse::Value(FCommandLine::Get(), TEXT("RegimentAuthTestPort="), Value) && Value >= 1 && Value <= 65535)
            return uint16(Value);
        return uint16(0);
    }();
    return Port;
#else
    return 0;
#endif
}

FString CredentialTarget(uint16 Port)
{
    return Port == 0 ? TEXT("WargamesRealms/AgeOfBattles")
        : FString::Printf(TEXT("WargamesRealms/AgeOfBattles/QA/%hu"), Port);
}

FIoHash CredentialFingerprint(const FString& Token)
{
    const FTCHARToUTF8 Utf8(*Token);
    return FIoHash::HashBuffer(Utf8.Get(), Utf8.Length());
}

FString ReadCredential(const FString& Target)
{
    const FCredentialLock Lock(Target);
    if (!Lock)
        return {};
    PCREDENTIALW Credential = nullptr;
    if (!::CredReadW(*Target, CRED_TYPE_GENERIC, 0, &Credential))
        return {};
    FString Token;
    if (Credential->CredentialBlobSize > 0 && Credential->CredentialBlobSize <= MaxTokenBytes)
    {
        const FUTF8ToTCHAR Converted(reinterpret_cast<const UTF8CHAR*>(Credential->CredentialBlob),
            int32(Credential->CredentialBlobSize));
        const FString Candidate(Converted.Length(), Converted.Get());
        if (IsToken(Candidate))
            Token = Candidate;
    }
    ::CredFree(Credential);
    return Token;
}

bool StoreCredential(const FString& Target, const FString& Token)
{
    if (!IsToken(Token))
        return false;
    const FCredentialLock Lock(Target);
    if (!Lock)
        return false;
    FTCHARToUTF8 Utf8(*Token);
    CREDENTIALW Credential{};
    Credential.Type = CRED_TYPE_GENERIC;
    Credential.TargetName = const_cast<TCHAR*>(*Target);
    Credential.CredentialBlobSize = DWORD(Utf8.Length());
    Credential.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<ANSICHAR*>(Utf8.Get()));
    Credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
    return ::CredWriteW(&Credential, 0) != FALSE;
}

bool ClearCredential(const FString& Target, const FIoHash& Expected)
{
    const FCredentialLock Lock(Target);
    if (!Lock)
        return false;
    PCREDENTIALW Credential = nullptr;
    if (!::CredReadW(*Target, CRED_TYPE_GENERIC, 0, &Credential))
        return ::GetLastError() == ERROR_NOT_FOUND;
    const bool bMatches = Credential->CredentialBlobSize > 0 &&
        FIoHash::HashBuffer(Credential->CredentialBlob, Credential->CredentialBlobSize) == Expected;
    ::CredFree(Credential);
    return !bMatches || ::CredDeleteW(*Target, CRED_TYPE_GENERIC, 0) != FALSE || ::GetLastError() == ERROR_NOT_FOUND;
}

FResponse SendRequest(EOperation Operation, uint16 Port, const FString& Token, const FString& LoginJson,
    double Deadline)
{
    // WinHTTP verifies TLS with the system certificate store. Redirects and ambient
    // credentials are disabled on these requests, and nothing logs their contents.
#if !WITH_EDITOR || UE_BUILD_SHIPPING
    if (Port != 0)
        return {};
#endif
    const bool bHttps = Port == 0;
    FHttpHandle Session(::WinHttpOpen(L"AgeOfBattles", bHttps ? WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
        : WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!Session)
        return {};
    FHttpHandle Connection(::WinHttpConnect(Session.Get(), bHttps ? L"api.wargamesrealms.ru" : L"127.0.0.1",
        bHttps ? INTERNET_DEFAULT_HTTPS_PORT : Port, 0));
    if (!Connection)
        return {};
    const TCHAR* Method = Operation == EOperation::Check ? L"GET" : L"POST";
    FHttpHandle Request(::WinHttpOpenRequest(Connection.Get(), Method, RequestPath(Operation), nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, bHttps ? WINHTTP_FLAG_SECURE : 0));
    if (!Request)
        return {};
    DWORD Disabled = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    if (!::WinHttpSetOption(Request.Get(), WINHTTP_OPTION_DISABLE_FEATURE, &Disabled, sizeof(Disabled)))
        return {};
    FString Headers = TEXT("Accept: application/json\r\nCache-Control: no-store\r\n");
    if (Operation == EOperation::Login)
        Headers += TEXT("Content-Type: application/json\r\n");
    else
    {
        if (!IsToken(Token))
            return {};
        Headers += TEXT("Authorization: Bearer ") + Token + TEXT("\r\n");
    }
    FTCHARToUTF8 Utf8(Operation == EOperation::Login ? *LoginJson : TEXT(""));
    const DWORD Bytes = DWORD(Utf8.Length());
    const auto SetRemainingTimeouts = [&]
    {
        const int32 Remaining = FMath::CeilToInt32((Deadline - FPlatformTime::Seconds()) * 1000.0);
        return Remaining > 0 && ::WinHttpSetTimeouts(Request.Get(), Remaining, Remaining, Remaining, Remaining);
    };
    if (!SetRemainingTimeouts() || !::WinHttpSendRequest(Request.Get(), *Headers, DWORD(Headers.Len()),
        Bytes == 0 ? WINHTTP_NO_REQUEST_DATA : const_cast<ANSICHAR*>(Utf8.Get()), Bytes, Bytes, 0) ||
        !SetRemainingTimeouts() || !::WinHttpReceiveResponse(Request.Get(), nullptr))
        return {};

    DWORD Status = 0;
    DWORD StatusSize = sizeof(Status);
    if (!::WinHttpQueryHeaders(Request.Get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX, &Status, &StatusSize, WINHTTP_NO_HEADER_INDEX))
        return {};
    if (Status != 200 && Status != 204)
        return ParseResponse(Operation, int32(Status), {});

    TArray<UTF8CHAR> Data;
    UTF8CHAR Buffer[1024];
    DWORD Read = 0;
    do
    {
        if (!SetRemainingTimeouts() ||
            !::WinHttpReadData(Request.Get(), Buffer, sizeof(Buffer), &Read) ||
            Read > DWORD(4096 - Data.Num()))
            return {};
        Data.Append(Buffer, int32(Read));
    } while (Read != 0);

    if (Data.IsEmpty())
        return ParseResponse(Operation, int32(Status), {});
    if (Data.Contains(UTF8CHAR(0)))
        return {};
    const FUTF8ToTCHAR Converted(Data.GetData(), Data.Num());
    return ParseResponse(Operation, int32(Status), FString(Converted.Length(), Converted.Get()));
}
}

#include "Windows/HideWindowsPlatformTypes.h"
