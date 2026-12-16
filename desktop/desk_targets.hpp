// R29. One entry per physical screen, including dark ones. No drawing or retained view pointers.
#pragma once

#include "lounge.hpp"

namespace office {

struct DeskTarget {
    Seat seat;
    Point chair;
    Room frame;  // Floor units, before zoom and translation.
    std::string owner, name;  // Empty owner means dark.
};

// The same chair, scale and vertical reflection as furniture() and desk().
// All current desk rooms put reachable desk chairs first, in roomItems order.
// Compare the actual chair as well as its number: seatPoint wraps on overflow.
inline std::vector<DeskTarget> deskTargets(const Layout& layout, const std::vector<Agent>& agents,
        const std::map<std::string, Seat>& assigned, const std::map<std::string, Walker>& markers) {
    std::vector<DeskTarget> desks;
    for (int slot = 0; slot < layout.slotCount(); ++slot) {
        const auto room = layout.room(slot);
        int index = 0;
        for (const auto& item : roomItems(layout, slot)) {
            if (item.piece != Piece::Desk && item.piece != Piece::CompactDesk) continue;
            const auto c = outline(item.piece).chairs.front();
            const float k = item.piece == Piece::CompactDesk ? compactDeskScale : 1.f;
            const float x = room.x + item.x;
            auto y = [&](float offset) {
                return room.y + (item.flipped ? flipLine - item.y - offset : item.y + offset);
            };
            desks.push_back({{layout.roomAt(slot), index++}, {x + c.x, y(float(c.y))},
                             {x + 29*k, y((item.flipped ? 21 : 4)*k), 34*k, 17*k}, {}, {}});
        }
    }

    // Call after advanceWalker. The goal alone also matches a walker still in the hall.
    for (const auto& a : agents) {
        if (a.git || a.members.empty() || a.id.empty()) continue;
        const auto seat = assigned.find(a.id);
        const auto marker = markers.find(a.id);
        if (seat == assigned.end() || marker == markers.end()) continue;
        const auto& w = marker->second;
        if (w.next < w.path.size() || w.position.x != w.goal.x || w.position.y != w.goal.y) continue;
        for (auto& d : desks) {
            if (d.seat != seat->second || d.chair.x != w.position.x || d.chair.y != w.position.y) continue;
            d.owner = a.id;
            d.name = a.name;
            break;
        }
    }
    return desks;
}

// Room options: a square of `size` floor units on the sign's middle line, usually 14 in from the right wall.
// Where that covers any computer, it slides left along the sign to the nearest place that covers none, so both
// stay visible (native-checks.md, "Open conflict"). Returns its left edge from the room's left wall. Nowhere free: the usual place.
inline float menuLeft(const std::vector<DeskTarget>& desks, const Layout& layout, int slot, float size) {
    const auto room = layout.room(slot);
    const float usual = room.w - 14 - size, top = room.y + 26 - size/2;
    auto covers = [&](float left) {
        return std::any_of(desks.begin(), desks.end(), [&](const DeskTarget& d) {
            const auto& f = d.frame;
            return room.x + left < f.x + f.w && f.x < room.x + left + size && top < f.y + f.h && f.y < top + size;
        });
    };
    std::vector<float> spots{usual};
    for (const auto& d : desks)  // Just left of a computer in the menu's band.
        if (top < d.frame.y + d.frame.h && d.frame.y < top + size) spots.push_back(d.frame.x - room.x - size - size/8);
    std::sort(spots.rbegin(), spots.rend());
    for (float left : spots)
        if (left <= usual && left >= 22 && !covers(left)) return left;  // 22: where the sign's words start.
    return usual;
}

// Logical pixels relative to floorOrigin, like drawFloorBadge before translation.
inline Room deskClick(const Room& frame, float zoom) {
    const float w = std::max(22.f, frame.w * zoom), h = std::max(22.f, frame.h * zoom);
    return {(frame.x + frame.w/2)*zoom - w/2, (frame.y + frame.h/2)*zoom - h/2, w, h};
}

} // namespace office
