#pragma once

#include "battle/Types.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <span>

namespace RegimentVoiceOrders
{
inline constexpr battle::OfficerOrderAction VoiceDigit(int Digit, bool bLeftAlt, bool bControlled, bool bControl)
{
    return bLeftAlt && bControlled && !bControl && Digit >= 1 && Digit <= int(battle::OfficerOrderCount)
        ? battle::OfficerOrderAction(Digit) : battle::OfficerOrderAction::None;
}

struct FDigitKey
{
    bool bDown = false;
    bool bPressed = false;
};

class FDigitLatch
{
public:
    battle::OfficerOrderAction Sample(const std::array<FDigitKey, 10>& Digits, bool bLeftAlt,
        bool bControlled, bool bControl, bool bAltAssigned)
    {
        bool bChordHeld = false;
        for (size_t Index = 0; Index < Digits.size(); ++Index)
        {
            const auto& Key = Digits[Index];
            Claimed[Index] &= Key.bDown || Key.bPressed;
            bChordHeld |= Claimed[Index];
        }

        battle::OfficerOrderAction Order{};
        for (size_t Index = 1; Index <= battle::OfficerOrderCount; ++Index)
            if (Digits[Index].bPressed && !Claimed[Index])
            {
                Order = VoiceDigit(int(Index), bLeftAlt, bControlled, bControl);
                break;
            }
        // Repeated press events stay with the original chord even if its modifier was released first.
        if (bChordHeld || battle::IsOfficerOrderAction(Order))
            for (size_t Index = 0; Index < Digits.size(); ++Index)
                Claimed[Index] |= Digits[Index].bPressed;
        return bAltAssigned ? battle::OfficerOrderAction::None : Order;
    }

    bool Consumes(size_t Digit) const { return Claimed[Digit]; }

private:
    std::array<bool, 10> Claimed{};
};

inline constexpr battle::Tick RemainingTenths(battle::Tick Now, battle::Tick Deadline)
{
    const auto Remaining = Deadline > Now ? Deadline - Now : 0;
    return Remaining / 2 + Remaining % 2; // The simulation advances 20 ticks per second.
}

inline bool IsVoiceAcceptance(const battle::BattleEvent& Event)
{
    return Event.kind == battle::EventKind::OfficerOrder && Event.source && Event.regiment &&
        battle::IsOfficerOrderAction(Event.officer_order);
}

struct FVoiceWaveView
{
    int32_t SampleRate;
    size_t Offset;
    size_t ByteCount;
};

inline constexpr size_t MaximumVoiceWaveBytes = 256000;

inline std::optional<FVoiceWaveView> ParseVoiceWave(std::span<const uint8_t> Wave)
{
    const auto Tag = [&](size_t Offset, const char* Name) { return std::memcmp(Wave.data() + Offset, Name, 4) == 0; };
    const auto Read16 = [&](size_t Offset) { return uint16_t(Wave[Offset] | (uint16_t(Wave[Offset + 1]) << 8)); };
    const auto Read32 = [&](size_t Offset) { return Read16(Offset) | (uint32_t(Read16(Offset + 2)) << 16); };
    if (Wave.size() < 12 || Wave.size() > MaximumVoiceWaveBytes || !Tag(0, "RIFF") || !Tag(8, "WAVE"))
        return {};
    const size_t Size = size_t(Read32(4)) + 8;
    if (Size < 12 || Size > Wave.size())
        return {};

    uint32_t SampleRate = 0;
    size_t DataOffset = 0;
    size_t DataBytes = 0;
    for (size_t Header = 12; Size - Header >= 8;)
    {
        const size_t Offset = Header + 8;
        const size_t Count = Read32(Header + 4);
        const size_t Padded = Count + (Count & 1);
        if (Padded > Size - Offset)
            return {};
        if (Tag(Header, "fmt "))
        {
            if (Count < 16 || Read16(Offset) != 1 || Read16(Offset + 2) != 1 ||
                Read16(Offset + 12) != 2 || Read16(Offset + 14) != 16)
                return {};
            SampleRate = Read32(Offset + 4);
            if (SampleRate < 8000 || SampleRate > 48000 || Read32(Offset + 8) != SampleRate * 2)
                return {};
        }
        else if (Tag(Header, "data"))
        {
            DataOffset = Offset;
            DataBytes = Count;
        }
        Header = Offset + Padded;
    }
    if (!SampleRate || !DataBytes || DataBytes % 2)
        return {};

    size_t Start = 0;
    size_t End = DataBytes;
    const auto Quiet = [&](size_t Offset)
    {
        const int16_t Sample = std::bit_cast<int16_t>(Read16(DataOffset + Offset));
        return Sample >= -96 && Sample <= 96;
    };
    while (Start < End && Quiet(Start))
        Start += 2;
    if (Start == End)
        return {};
    while (End > Start && Quiet(End - 2))
        End -= 2;
    // Keep 30 ms around the voiced segment to preserve quiet consonants and natural tails.
    const size_t Padding = 2 * (SampleRate * 30 / 1000);
    Start -= std::min(Start, Padding);
    End = std::min(DataBytes, End + Padding);
    return FVoiceWaveView{int32_t(SampleRate), DataOffset + Start, End - Start};
}
}
