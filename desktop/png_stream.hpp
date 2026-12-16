// A complete PNG chunk list does not imply a complete image. WIC can fill in
// missing rows. Check the zlib stream (RFC 1950/1951) before handing it to WIC.
// Keep only a 32 KiB history, never a second expanded picture.
#pragma once
#include <array>
#include <chrono>
#include <cstdint>
#include <span>

namespace demo::png {

using Clock = std::chrono::steady_clock;
using Bytes = std::span<const unsigned char>;
struct Invalid {};
struct TooLarge {};
struct Expired {};

inline void checkTime(Clock::time_point end) {
    if (Clock::now() >= end) throw Expired{};
}

inline uint32_t bigEndian(const unsigned char* p) {
    return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}

struct Bits {
    Bytes data;
    size_t pos = 0;
    unsigned take(unsigned n) {
        if (pos + n > data.size() * 8) throw Invalid{};
        unsigned value = 0;
        for (unsigned i = 0; i < n; ++i, ++pos)
            value |= ((data[pos / 8] >> (pos % 8)) & 1u) << i;
        return value;
    }
    void align() { pos = (pos + 7) & ~size_t(7); }
};

// Canonical codes in order of length, then symbol number.
struct Codes {
    std::array<unsigned, 16> count{};
    std::array<unsigned, 288> symbols{};
    explicit Codes(Bytes lengths, bool alphabet = false) {
        if (lengths.size() > symbols.size()) throw Invalid{};
        for (auto n : lengths) {
            if (n >= count.size()) throw Invalid{};
            if (n) ++count[n];
        }
        int unused = 1;
        unsigned at = 0;
        for (unsigned n = 1; n <= 15; ++n) {
            unused = unused * 2 - int(count[n]);
            if (unused < 0) throw Invalid{};
            if (count[n]) for (unsigned i = 0; i < lengths.size(); ++i)
                if (lengths[i] == n) symbols[at++] = i;
        }
        // A distance alphabet may be empty if there are no matches.
        if (unused && (alphabet || at > 1 || (at == 1 && !count[1]))) throw Invalid{};
    }
    unsigned read(Bits& in) const {
        unsigned code = 0, start = 0;
        for (unsigned n = 1; n <= 15; ++n) {
            code = 2 * code + in.take(1);
            if (code < count[n]) return symbols[start + code];
            code -= count[n];
            start += count[n];
        }
        throw Invalid{};
    }
};

// Track scanline lengths and filter bytes for regular PNG and each Adam7 pass.
struct Rows {
    struct Pass { unsigned remaining, lineBytes; };
    std::array<Pass, 7> passes{};
    unsigned used = 0, pass = 0, left = 0;
    Rows(unsigned w, unsigned h, unsigned bpp, bool interlaced) {
        auto add = [&](unsigned x, unsigned y, unsigned dx, unsigned dy) {
            if (x >= w || y >= h) return;
            const auto cols = (w - x + dx - 1) / dx;
            passes[used++] = {(h - y + dy - 1) / dy, (cols * bpp + 7) / 8};
        };
        if (!interlaced) { add(0, 0, 1, 1); return; }
        add(0, 0, 8, 8); add(4, 0, 8, 8); add(0, 4, 4, 8); add(2, 0, 4, 4);
        add(0, 2, 2, 4); add(1, 0, 2, 2); add(0, 1, 1, 2);
    }
    void accept(unsigned char byte) {
        if (left) { --left; return; }
        if (pass >= used || byte > 4) throw Invalid{};
        left = passes[pass].lineBytes;
        if (!--passes[pass].remaining) ++pass;
    }
    bool complete() const { return !left && pass == used; }
};

inline void checkStream(Bytes data, Rows rows, Clock::time_point end) {
    if (data.size() < 8 || (data[0] & 15) != 8 || data[0] > 0x78 || (data[1] & 32) ||
        (256 * data[0] + data[1]) % 31) throw Invalid{};
    const unsigned window = 256u << (data[0] >> 4);
    Bits in{data.subspan(2, data.size() - 6)};
    std::array<unsigned char, 32768> history;
    unsigned out = 0, a = 1, b = 0;
    auto put = [&](unsigned char byte) {
        rows.accept(byte);
        history[out++ % history.size()] = byte;
        a += byte;
        b += a;
        if (!(out % 4096)) {
            a %= 65521; b %= 65521;
            checkTime(end);
        }
    };

    bool last = false;
    do {
        checkTime(end);
        last = in.take(1);
        const unsigned type = in.take(2);
        if (type == 3) throw Invalid{};
        if (!type) {
            in.align();
            const unsigned len = in.take(16);
            if ((len ^ in.take(16)) != 65535) throw Invalid{};
            for (unsigned i = 0; i < len; ++i) put(static_cast<unsigned char>(in.take(8)));
            continue;
        }

        std::array<unsigned char, 288 + 32> lengths{};
        unsigned literals = 288, distances = 32;
        if (type == 1) {
            for (unsigned i = 0; i < literals; ++i)
                lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            for (unsigned i = literals; i < lengths.size(); ++i) lengths[i] = 5;
        } else {
            literals = in.take(5) + 257;
            distances = in.take(5) + 1;
            if (literals > 286 || distances > 30) throw Invalid{};
            const unsigned n = in.take(4) + 4;
            constexpr unsigned order[] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
            std::array<unsigned char, 19> sizes{};
            for (unsigned i = 0; i < n; ++i) sizes[order[i]] = static_cast<unsigned char>(in.take(3));
            const Codes alphabet(sizes, true);
            for (unsigned i = 0; i < literals + distances;) {
                unsigned sym = alphabet.read(in);
                if (sym < 16) { lengths[i++] = static_cast<unsigned char>(sym); continue; }
                if (sym == 16 && !i) throw Invalid{};
                const unsigned repeat = sym == 16 ? 3 + in.take(2) : sym == 17 ? 3 + in.take(3) : 11 + in.take(7);
                if (i + repeat > literals + distances) throw Invalid{};
                const unsigned char value = sym == 16 ? lengths[i - 1] : 0;
                for (unsigned k = 0; k < repeat; ++k) lengths[i++] = value;
            }
            if (!lengths[256]) throw Invalid{};
        }
        const Codes lit(Bytes(lengths).first(literals)), dist(Bytes(lengths).subspan(literals, distances));
        for (;;) {
            const unsigned code = lit.read(in);
            if (code < 256) { put(static_cast<unsigned char>(code)); continue; }
            if (code == 256) break;
            if (code > 285) throw Invalid{};
            constexpr unsigned base[] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
            const unsigned k = code - 257;
            const unsigned len = base[k] + in.take(k < 8 || k == 28 ? 0 : k / 4 - 1);
            const unsigned d = dist.read(in);
            if (d > 29) throw Invalid{};
            const unsigned extra = d < 4 ? 0 : d / 2 - 1;
            const unsigned back = d < 4 ? d + 1 : 1 + ((2 + (d & 1)) << extra) + in.take(extra);
            if (back > window || back > out) throw Invalid{};
            for (unsigned i = 0; i < len; ++i) put(history[(out - back) % history.size()]);
        }
    } while (!last);
    in.align();
    const uint32_t adler = (b % 65521) << 16 | (a % 65521);
    if (!rows.complete() || in.pos != in.data.size() * 8 ||
        adler != bigEndian(data.data() + data.size() - 4)) throw Invalid{};
}

} // namespace demo::png
