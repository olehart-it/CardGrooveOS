#pragma once

#include <array>
#include <cstdint>

namespace groove::ui {

constexpr uint16_t rgb(unsigned value) {
    return ((value & 0xF80000) >> 8) | ((value & 0x00FC00) >> 5) | ((value & 0x0000F8) >> 3);
}
constexpr uint16_t background = rgb(0x101E49);
constexpr uint16_t panel = rgb(0x203670);
constexpr uint16_t accent = rgb(0x38CFFF);
constexpr uint16_t primary = rgb(0xE1EFFF);
constexpr uint16_t white = rgb(0xFFFFFF);
constexpr uint16_t red = rgb(0xFF536E);
constexpr uint16_t amber = rgb(0xFFCA28);
constexpr uint16_t mint = rgb(0x39F4CA);
constexpr uint16_t pink = rgb(0xFF79CE);
constexpr uint16_t waveBackground = rgb(0x0B1536);
constexpr uint16_t waveCenter = rgb(0x5273A6);
constexpr uint16_t waveExcluded = rgb(0x405889);
constexpr uint16_t beat = rgb(0x355696);

constexpr std::array<uint16_t, 8> trackColors{
    amber, red, mint, accent, rgb(0xD7A2FF), rgb(0xFF913B), rgb(0xB9FF43), pink,
};
constexpr std::array<uint16_t, 4> directoryColors{amber, red, mint, accent};

} // namespace groove::ui
