#pragma once

#include <optional>
#include <string_view>

namespace RegimentLan
{
constexpr int DefaultPort = 7777;
constexpr int RoomCapacity = 2;

struct FEndpoint
{
    std::string_view Address;
    int Port;
};

inline bool CanAdmitPlayer(int PlayerCount)
{
    return PlayerCount < RoomCapacity;
}

inline bool ParseNumber(std::string_view Text, int Max, int& Value)
{
    Value = 0;
    if (Text.empty())
        return false;
    for (const char Character : Text)
    {
        if (Character < '0' || Character > '9')
            return false;
        Value = Value * 10 + (Character - '0');
        if (Value > Max)
            return false;
    }
    return true;
}

inline std::optional<FEndpoint> ParseEndpoint(std::string_view Text)
{
    const auto Colon = Text.find(':');
    const auto Address = Text.substr(0, Colon);
    if (Address == "0.0.0.0" || Address == "255.255.255.255")
        return std::nullopt;

    auto Remaining = Address;
    for (int Segment = 0; Segment < 4; ++Segment)
    {
        const auto Dot = Remaining.find('.');
        const bool bLast = Segment == 3;
        if ((Dot == std::string_view::npos) != bLast)
            return std::nullopt;
        const auto Octet = Remaining.substr(0, Dot);
        int Value;
        if (!ParseNumber(Octet, 255, Value) || (Octet.size() > 1 && Octet.front() == '0'))
            return std::nullopt;
        if (!bLast)
            Remaining.remove_prefix(Dot + 1);
    }

    int Port = DefaultPort;
    if (Colon != std::string_view::npos && (!ParseNumber(Text.substr(Colon + 1), 65535, Port) || Port == 0))
        return std::nullopt;
    return FEndpoint{Address, Port};
}
}
