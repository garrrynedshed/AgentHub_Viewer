// R25: the name tags on the floor plan: what each says and where it goes. No drawing, so it can be tested alone.
#pragma once

#include "lounge.hpp"

#include <sstream>

namespace office {

constexpr float tagHeight = 12, tagPad = 3;
using TextWidth = std::function<float(const std::string&)>;
struct Box { float l, t, r, b; bool operator==(const Box&) const = default; };  // In pixels from the floor's top left corner.
struct Tag { Box box{}; std::string text{}; bool operator==(const Tag&) const = default; };  // No text: no tag.
struct Sitter { Point seat; std::string name; };

inline bool overlap(const Box& a, const Box& b) { return a.l < b.r - .01f && b.l < a.r - .01f && a.t < b.b - .01f && b.t < a.b - .01f; }

// Like signName, but "programmer-two" and "Programmer two" are "Programmer Two". Never the nickname Codex picked for a session.
inline std::string tagName(const Agent& a) {
    if (a.git) return "Git check";
    std::string name = !a.person.empty() && roleKey(a.person) == roleKey(a.id) ? a.person : a.name;
    bool first = true;
    for (auto& c : name) {
        if (first) c = char(std::toupper((unsigned char)c));
        first = c == '-' || c == ' ';
        if (first) c = ' ';
    }
    return name;
}

// The whole name if it fits, then words cut to initials from the left, then the end cut off. Empty if that leaves under three letters.
inline std::string shortName(const std::string& name, float room, const TextWidth& width) {
    auto inside = [](char c) { return (c & 0xC0) == 0x80; };  // Not the first byte of a letter.
    auto fits = [&](const std::string& s) { return std::ceil(width(s)) <= room; };
    auto enough = [&](const std::string& s) {
        return std::count_if(s.begin(), s.end(), [&](char c) { return std::isalpha((unsigned char)c) || ((c & 0x80) && !inside(c)); }) >= 3;
    };
    std::vector<std::string> words;
    std::istringstream in(name);
    for (std::string w; in >> w;) words.push_back(w);
    std::string s;
    for (size_t n = 0; n < words.size(); ++n) {
        if (n) {
            auto& w = words[n - 1];
            size_t end = 1;
            while (end < w.size() && inside(w[end])) ++end;
            w = w.substr(0, end) + ".";
        }
        s.clear();
        for (const auto& w : words) s += (s.empty() ? "" : " ") + w;
        if (fits(s)) return !n || enough(s) ? s : "";
    }
    for (size_t n = s.size(); n-- > 3;) {
        if (inside(s[n])) continue;
        auto part = s.substr(0, n);
        while (part.ends_with(' ')) part.pop_back();
        if (fits(part + "\xE2\x80\xA6")) return enough(part) ? part + "\xE2\x80\xA6" : "";
    }
    return "";
}

// One room's tags, in the order given, which must be seat order. Each takes the first free place beside, under or above its badge.
// They depend only on the rooms, the zoom, and who has which seat, so nobody's tag moves while someone walks.
// R29 computers: the occupied computers, in pixels like the tags. A tag takes the first free place off them, else the first free place.
inline std::vector<Tag> placeTags(const Layout& layout, int slot, const std::vector<Sitter>& sitters, float k, const TextWidth& width,
                                  const std::vector<Box>& computers = {}) {
    const float half = iconHalf(k), shrink = iconShrink(k), mark = 3.8f * shrink;  // mark: how far the status mark sticks out.
    const auto r = layout.room(slot);
    const auto hall = layout.mainHall();
    const bool lounge = layout.roomType(layout.roomAt(slot)) == RoomType::Lounge;
    // Facing sofa seats are 185 apart, with one status mark between their badges. Two tags share the rest, and a pixel beside each stays free.
    const float widest = lounge ? std::floor((185*k - 2*half - mark - 3) / 2) : std::min(96.f, 104*k);
    // Up to the middle of the halls, so rooms never compete, and not past the floor's edge.
    const float reach = hallWidth / 2;
    const Box limit{std::max(0.f, r.x - reach)*k, std::max(0.f, r.y - reach)*k,
                    std::min(layout.width(), r.x + r.w + reach)*k, std::min(layout.height(), r.y + r.h + reach)*k};

    std::vector<Box> taken{{(r.x + 13)*k, (r.y + 15)*k, (r.x + r.w - 13)*k, (r.y + 37)*k}, {hall.x*k, (hall.y - 11)*k, (hall.x + 100)*k, (hall.y + 11)*k}};
    std::vector<std::string> names;
    for (const auto& s : sitters) {
        const float x = s.seat.x*k, y = s.seat.y*k;
        taken.push_back({x - half, y - half, x + half, y + half});
        taken.push_back({x + half - 7.8f*shrink, y - half - mark, x + half + mark, y - half + 7.8f*shrink});
        names.push_back(shortName(s.name, widest - 2*tagPad, width));
    }
    std::vector<Tag> tags(sitters.size());
    for (size_t i = 0; i < sitters.size(); ++i) {
        if (names[i].empty() || std::count(names.begin(), names.end(), names[i]) > 1) continue;
        const float x = sitters[i].seat.x*k, y = sitters[i].seat.y*k, w = std::ceil(width(names[i])) + 2*tagPad, h = tagHeight;
        const Box right{x + half + mark + 1, y - h/2, x + half + mark + 1 + w, y + h/2}, left{x - half - 1 - w, y - h/2, x - half - 1, y + h/2};
        const bool onLeft = sitters[i].seat.x < r.x + r.w/2;
        std::vector<Box> places{onLeft ? right : left};
        if (!lounge) places.insert(places.end(), {onLeft ? left : right, {x - w/2, y + half, x + w/2, y + half + h}, {x - w/2, y - half - mark - h, x + w/2, y - half - mark}});
        auto clear = [&](const std::vector<Box>& boxes, const Box& p) { return std::none_of(boxes.begin(), boxes.end(), [&](const Box& o) { return overlap(p, o); }); };
        for (const bool offComputers : {true, false}) {
            for (const auto& p : places) {
                if (p.l < limit.l || p.t < limit.t || p.r > limit.r || p.b > limit.b || !clear(taken, p) || (offComputers && !clear(computers, p))) continue;
                tags[i] = {p, names[i]};
                taken.push_back(p);
                break;
            }
            if (!tags[i].text.empty()) break;
        }
    }
    return tags;
}

} // namespace office
