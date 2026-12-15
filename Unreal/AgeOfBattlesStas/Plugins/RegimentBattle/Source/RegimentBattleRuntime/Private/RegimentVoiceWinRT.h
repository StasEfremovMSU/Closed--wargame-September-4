#pragma once

#include "RegimentVoiceOrderSupport.h"
#include <chrono>
#include <string_view>
#include <thread>
#include <vector>

#include <roapi.h>
#include <windows.media.speechsynthesis.h>
#include <windows.storage.streams.h>
#include <wrl/client.h>
#include <wrl/wrappers/corewrappers.h>

namespace RegimentVoiceOrders::WinRT
{
namespace Speech = ABI::Windows::Media::SpeechSynthesis;
namespace Streams = ABI::Windows::Storage::Streams;
namespace Foundation = ABI::Windows::Foundation;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Wrappers::HString;
using Microsoft::WRL::Wrappers::HStringReference;
using FClock = std::chrono::steady_clock;

class FApartment
{
public:
    FApartment() : bReady(SUCCEEDED(RoInitialize(RO_INIT_MULTITHREADED))) {}
    ~FApartment() { if (bReady) RoUninitialize(); }
    FApartment(const FApartment&) = delete;
    FApartment& operator=(const FApartment&) = delete;
    bool IsReady() const { return bReady; }

private:
    bool bReady;
};

inline ComPtr<Speech::ISpeechSynthesizer> OpenRussianSynthesizer()
{
    const HStringReference Class(RuntimeClass_Windows_Media_SpeechSynthesis_SpeechSynthesizer);
    ComPtr<Speech::IInstalledVoicesStatic> Installed;
    ComPtr<Foundation::Collections::IVectorView<Speech::VoiceInformation*>> Voices;
    UINT32 Count = 0;
    if (FAILED(RoGetActivationFactory(Class.Get(), IID_PPV_ARGS(Installed.GetAddressOf()))) ||
        FAILED(Installed->get_AllVoices(Voices.GetAddressOf())) || FAILED(Voices->get_Size(&Count)))
        return {};

    ComPtr<Speech::IVoiceInformation> Russian;
    for (UINT32 Index = 0; Index < Count; ++Index)
    {
        ComPtr<Speech::IVoiceInformation> Candidate;
        HString Language;
        if (FAILED(Voices->GetAt(Index, Candidate.GetAddressOf())) ||
            FAILED(Candidate->get_Language(Language.GetAddressOf())) ||
            std::wstring_view(Language.GetRawBuffer(nullptr)) != L"ru-RU")
            continue;
        HString Id;
        if (SUCCEEDED(Candidate->get_Id(Id.GetAddressOf())) &&
            std::wstring_view(Id.GetRawBuffer(nullptr)).ends_with(L"MSTTS_V110_ruRU_PavelM"))
        {
            Russian = Candidate;
            break;
        }
        if (!Russian)
            Russian = Candidate;
    }
    ComPtr<IInspectable> Instance;
    ComPtr<Speech::ISpeechSynthesizer> Synth;
    if (!Russian || FAILED(RoActivateInstance(Class.Get(), Instance.GetAddressOf())) ||
        FAILED(Instance.As(&Synth)) || FAILED(Synth->put_Voice(Russian.Get())))
        return {};
    return Synth;
}

template <typename TResult, typename TOperation>
bool ReadAsyncResult(const ComPtr<TOperation>& Operation, FClock::time_point Deadline, TResult* Result)
{
    ComPtr<Foundation::IAsyncInfo> Info;
    if (FAILED(Operation.As(&Info)))
        return false;
    auto Status = AsyncStatus::Started;
    while (SUCCEEDED(Info->get_Status(&Status)) && Status == AsyncStatus::Started && FClock::now() < Deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    if (Status == AsyncStatus::Started)
        Info->Cancel();
    return Status == AsyncStatus::Completed && SUCCEEDED(Operation->GetResults(Result));
}

inline std::vector<uint8_t> SynthesizeWave(Speech::ISpeechSynthesizer* Synth, const wchar_t* Phrase,
    FClock::time_point Deadline)
{
    if (FClock::now() >= Deadline)
        return {};
    const HStringReference Text(Phrase);
    ComPtr<Foundation::IAsyncOperation<Speech::SpeechSynthesisStream*>> Synthesis;
    ComPtr<Speech::ISpeechSynthesisStream> SpeechStream;
    ComPtr<Streams::IRandomAccessStream> Wave;
    ComPtr<Streams::IInputStream> Input;
    UINT64 Size = 0;
    if (FAILED(Synth->SynthesizeTextToStreamAsync(Text.Get(), Synthesis.GetAddressOf())) ||
        !ReadAsyncResult(Synthesis, Deadline, SpeechStream.GetAddressOf()) || FAILED(SpeechStream.As(&Wave)) ||
        FAILED(Wave->get_Size(&Size)) || Size < 12 || Size > MaximumVoiceWaveBytes ||
        FAILED(Wave->GetInputStreamAt(0, Input.GetAddressOf())))
        return {};

    const HStringReference Class(RuntimeClass_Windows_Storage_Streams_DataReader);
    ComPtr<Streams::IDataReaderFactory> Factory;
    ComPtr<Streams::IDataReader> Reader;
    ComPtr<Foundation::IAsyncOperation<UINT32>> Read;
    UINT32 Available = 0;
    if (FAILED(RoGetActivationFactory(Class.Get(), IID_PPV_ARGS(Factory.GetAddressOf()))) ||
        FAILED(Factory->CreateDataReader(Input.Get(), Reader.GetAddressOf())) ||
        FAILED(Reader->LoadAsync(UINT32(Size), Read.GetAddressOf())) ||
        !ReadAsyncResult(Read, Deadline, &Available) || Available != Size)
        return {};

    std::vector<uint8_t> Bytes(Available);
    return SUCCEEDED(Reader->ReadBytes(Available, Bytes.data())) ? std::move(Bytes) : std::vector<uint8_t>{};
}
}
