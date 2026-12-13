#pragma once

namespace battle {
inline bool InHighAirspace(bool flight_capable, float height) {
    return flight_capable && height >= 5.f;
}
}
