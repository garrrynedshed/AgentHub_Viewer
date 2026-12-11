#pragma once

#include <array>
#include <cstdint>

namespace office {

inline constexpr std::array<const char*, 3> paletteNames{"Classic", "Slate", "Warm"};

struct FloorPalette {
    std::uint32_t background, hall, hallChecker, room, roomChecker;
    std::uint32_t trim, doorway, threshold, label, emptyOutline;
    std::uint32_t outerWall, doormat, hallText;
    std::array<std::uint32_t, 6> roleWalls;
    std::array<std::uint32_t, 5> customWalls;
};

inline constexpr std::array<FloorPalette, paletteNames.size()> palettes{{
    {
        0x0b101a, 0x222c3c, 0x273346, 0x303c50, 0x334055,
        0x222b3e, 0x263143, 0x6c7d91, 0x222b3c, 0x52677b,
        0x2b3648, 0x2e394c, 0x9babbe,
        {0x385264, 0x4b4568, 0x355965, 0x3a5554, 0x5a4c58, 0x3f4e66},
        {0x526982, 0x599bc9, 0xb17eb9, 0xc1935c, 0x77a88b},
    },
    {
        0x13181c, 0x2d353c, 0x343d45, 0x39434a, 0x404a52,
        0x283238, 0x2d373e, 0x808d92, 0x262e35, 0x687b87,
        0x38434b, 0x3d4850, 0xb1bec2,
        {0x5c7986, 0x706b89, 0x538893, 0x618783, 0x876e7d, 0x687787},
        {0x708395, 0x71aed8, 0xbc94c6, 0xd0a16b, 0x8abb9e},
    },
    {
        0x191412, 0x352c29, 0x3e332f, 0x473b36, 0x50423c,
        0x322824, 0x382e29, 0x9b8173, 0x322824, 0x856e61,
        0x453934, 0x4a3d37, 0xc1aa9b,
        {0x7b766d, 0x847084, 0x657f7a, 0x6f856e, 0x8a6c72, 0x807675},
        {0x7b777c, 0x689abc, 0xb585a4, 0xc59954, 0x88aa7a},
    },
}};

} // namespace office
