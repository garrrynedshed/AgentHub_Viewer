// R29 tests only: made-up demo files with chosen write times. No product code uses this.
#pragma once
#include "demo_picture.hpp"
#include <filesystem>
#include <fstream>
#include <string>

namespace demo::testing {

// A w x h RGB PNG of one colour, deflated as one stored block, with real CRCs and Adler sum.
inline std::string png(unsigned w, unsigned h, unsigned char r, unsigned char g, unsigned char b) {
    std::string raw;
    for (unsigned y = 0; y < h; ++y) { raw += '\0'; for (unsigned x = 0; x < w; ++x) raw += {char(r), char(g), char(b)}; }
    auto be = [](std::string& s, uint32_t v) { for (int i = 3; i >= 0; --i) s += char(v >> (8 * i) & 255); };
    uint32_t a = 1, c = 0;
    for (unsigned char x : raw) { a = (a + x) % 65521; c = (c + a) % 65521; }
    const auto n = uint16_t(raw.size());
    std::string z = "\x78\x01\x01";
    z += {char(n & 255), char(n >> 8), char(~n & 255), char((~n >> 8) & 255)};
    z += raw;
    be(z, c << 16 | a);
    std::string out = "\x89PNG\r\n\x1a\n";
    auto chunk = [&](const char* type, const std::string& data) {
        be(out, uint32_t(data.size()));
        const std::string body = type + data;
        out += body;
        be(out, png::crc({reinterpret_cast<const unsigned char*>(body.data()), body.size()}));
    };
    std::string head;
    be(head, w); be(head, h);
    head += {char(8), char(2), char(0), char(0), char(0)};
    chunk("IHDR", head);
    chunk("IDAT", z);
    chunk("IEND", "");
    return out;
}

// Writes the file and sets its last write time to `minutes` after a fixed day.
inline void put(const std::filesystem::path& file, const std::string& text, int minutes) {
    std::filesystem::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
    const HANDLE f = CreateFileW(file.c_str(), FILE_WRITE_ATTRIBUTES, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    const uint64_t t = 133900000000000000ULL + uint64_t(minutes) * 600000000ULL;
    FILETIME stamp{DWORD(t), DWORD(t >> 32)};
    SetFileTime(f, nullptr, nullptr, &stamp);
    CloseHandle(f);
}

} // namespace demo::testing
