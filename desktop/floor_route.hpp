// R13: where the furniture and seats are, and how an agent walks between them. No drawing, so it can be tested alone.
#pragma once

#include "office_layout.hpp"

#include <functional>
#include <queue>
#include <set>

namespace office {

// How far the middle of an icon stays from walls and furniture, in floor units. It covers the status dot and the selected outline too.
constexpr int iconReach = 23;

// Half an icon's width on screen. It never covers more than 32 units of floor.
inline float iconHalf(float zoom) { return std::min(std::clamp(13.5f * zoom, 11.f, 18.f), 16 * zoom); }
// Below 22 pixels the status dot and the selected outline shrink with the icon. What can be clicked doesn't.
inline float iconShrink(float zoom) { return std::min(1.f, iconHalf(zoom) / 11); }
inline float iconClickHalf(float zoom) { return std::max(11.f, iconHalf(zoom)); }

enum class Piece { Desk, CompactDesk, Shelf, OrgChart, WallTv, MeetingTable, Workbench, Stool, LeftSofa, RightSofa, CoffeeTable, Plant };
// Where to draw a piece, from its room's top left corner. color: a desk's screen. Flipped: draw it, then mirror it top to bottom, y to flipLine - y.
struct Item { Piece piece; int x, y; unsigned color = 0; bool flipped = false; };
constexpr int flipLine = roomHeight + 32;  // 32 lower than a plain mirror image, to leave room inside the door.
constexpr int seatStep = 34, loungeSeats = 8;
constexpr float compactDeskScale = .65f;

struct Block { int l, t, r, b; bool operator==(const Block&) const = default; };
struct Chair { int x, y, dx, dy; bool operator==(const Chair&) const = default; };  // dx, dy: the straight step off it.
struct Furniture { std::vector<Block> blocks; std::vector<Chair> chairs; };  // From the room's top left corner.

// What stands in a room. The drawing and the router both use this, so an agent never walks through what it can see.
inline std::vector<Item> roomItems(const Layout& layout, int slot) {
    const int id = layout.roomAt(slot);
    if (id < 0) return {};
    const auto type = layout.roomType(id);
    if (type == RoomType::Lounge) return {{Piece::LeftSofa, 6, 38}, {Piece::RightSofa, 203, 38}, {Piece::CoffeeTable, 87, 97}};
    std::vector<Item> items;
    switch (id) {
        case 0: items = {{Piece::Desk, 43, 61, 0xefbe85}, {Piece::Shelf, 162, 54}, {Piece::OrgChart, 168, 9}}; break;
        case 1: items = {{Piece::Desk, 28, 61, 0xcfaaf3}, {Piece::Desk, 140, 61, 0xbf9df3}}; break;
        case 2: items = {{Piece::Desk, 19, 61, 0x77d9b8}, {Piece::Desk, 129, 61, 0x77d9b8}}; break;
        case 3: items = {{Piece::Desk, 28, 63, 0x84c6df}, {Piece::Shelf, 162, 64}}; break;
        case 4: items = {{Piece::MeetingTable, 0, -12}, {Piece::WallTv, 176, 9}}; break;
        case 5: items = {{Piece::Desk, 18, 63, 0xe9a88f}, {Piece::Shelf, 161, 62}}; break;
        default:
            if (type == RoomType::Office) items = {
                {Piece::CompactDesk, 22, 43, 0x9ddffa}, {Piece::CompactDesk, 155, 43, 0xa0ddba},
                {Piece::CompactDesk, 22, 109, 0xd5bdf8}, {Piece::CompactDesk, 155, 109, 0xf6c899}};
            if (type == RoomType::MeetingRoom) items = {{Piece::MeetingTable, -5, -12}};
            if (type == RoomType::Workshop) items = {{Piece::Workbench, 0, -6}, {Piece::Stool, 110, 116}};
    }
    for (auto& i : items) i.flipped = !layout.opensDown(slot) && i.piece != Piece::OrgChart && i.piece != Piece::WallTv;
    if (type != RoomType::Office) items.push_back({Piece::Plant, 213, 160});
    return items;
}

// What a piece covers, and its chairs, from where it is drawn. Keep in step with the drawing. An agent leaves a chair on the door side.
inline Furniture outline(Piece piece) {
    switch (piece) {
        case Piece::Desk: return {{{0, 0, 98, 44}, {37, 45, 59, 67}}, {{48, 56, 0, seatStep}}};
        case Piece::CompactDesk: return {{{0, 0, 64, 29}, {24, 29, 39, 44}}, {{31, 36, 0, 0}}};
        case Piece::Shelf: return {{{0, 0, 51, 26}}, {}};
        case Piece::OrgChart: return {{{0, 0, 60, 44}}, {}};
        case Piece::WallTv: return {{{0, 0, 66, 42}}, {}};
        case Piece::MeetingTable: return {{{65, 82, 185, 130}, {77, 61, 167, 149}}, {{88, 138, 0, seatStep}, {156, 138, 0, seatStep}, {122, 138, 0, seatStep}}};
        case Piece::Workbench: return {{{39, 46, 206, 122}}, {}};
        case Piece::Stool: return {{{0, 0, 22, 22}}, {{11, 11, 0, seatStep}}};
        case Piece::LeftSofa: case Piece::RightSofa: return {{{0, 0, 33, 144}}, {}};
        case Piece::CoffeeTable: return {{{0, 0, 69, 27}}, {}};
        case Piece::Plant: return {{{0, 0, 21, 24}}, {}};
    }
    return {};
}

// What an agent walks around, and where it can sit. Rugs and the sign can be walked over.
inline Furniture furniture(const Layout& layout, int slot) {
    Furniture all;
    for (const auto& i : roomItems(layout, slot)) {
        const auto piece = outline(i.piece);
        for (const auto& b : piece.blocks) {
            const int t = i.y + b.t, bottom = i.y + b.b;
            all.blocks.push_back({i.x + b.l, i.flipped ? flipLine - bottom : t, i.x + b.r, i.flipped ? flipLine - t : bottom});
        }
        for (const auto& c : piece.chairs) {
            const int x = i.x + c.x;
            const int dx = i.piece == Piece::CompactDesk ? roomWidth / 2 - x : c.dx;
            all.chairs.push_back({x, i.flipped ? flipLine - i.y - c.y : i.y + c.y, dx, i.flipped ? -c.dy : c.dy});
        }
    }
    // A lounge: the sofas' four ends, then seats 4 and 5, and 6 and 7, which face each other across the table.
    if (layout.roomType(layout.roomAt(slot)) == RoomType::Lounge)
        for (int row : {56, 161, 91, 126}) {
            all.chairs.push_back({28, row, seatStep, 0});
            all.chairs.push_back({213, row, -seatStep, 0});
        }
    return all;
}

// Where a point stands in a room: free, or too close to a wall or furniture.
inline bool roomyAt(const std::vector<Block>& blocks, int x, int y) {
    constexpr int inset = 6 + iconReach;
    return x >= inset && x <= roomWidth - inset && y >= inset && y <= roomHeight - inset && std::none_of(blocks.begin(), blocks.end(), [&](const Block& b) {
        return x > b.l - iconReach && x < b.r + iconReach && y > b.t - iconReach && y < b.b + iconReach;
    });
}

// The seats in a slot's room: chairs and sofas first, then clear spots an agent can walk to, those nearest the middle first.
// Spots are 34 apart, like chairs, until the room is full, then 18. Takes 0.03 ms, so it isn't kept.
inline std::vector<Point> seats(const Layout& layout, int slot) {
    const auto all = furniture(layout, slot);
    constexpr int wide = roomWidth / 2 + 1, high = roomHeight / 2 + 1, doorX = roomWidth / 2, inset = 6 + iconReach;
    std::vector<char> reached(wide * high);  // Every second unit: the odd ones, which include the middle of the doorway.
    std::vector<int> todo;
    auto visit = [&](int c, int r) {
        if (c < 0 || r < 0 || c >= wide || r >= high || reached[r * wide + c] || !roomyAt(all.blocks, c * 2 + 1, r * 2 + 1)) return;
        reached[r * wide + c] = 1;
        todo.push_back(r * wide + c);
    };
    visit(doorX / 2, (layout.opensDown(slot) ? roomHeight - inset : inset) / 2);
    while (!todo.empty()) {
        const int at = todo.back();
        todo.pop_back();
        for (auto [c, r] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) visit(at % wide + c, at / wide + r);
    }
    std::vector<Point> found;
    for (const auto& c : all.chairs)  // The wall TV is in the way of one.
        if (roomyAt(all.blocks, c.x + c.dx, c.y + c.dy)) found.push_back({float(c.x), float(c.y)});
    auto rank = [&](Point p) {  // In front of the door goes last.
        return std::abs(p.x - doorX) + std::abs(p.y - roomHeight / 2) + (std::abs(p.x - doorX) < 36 ? 1000 : 0);
    };
    for (int gap : {34, 18}) {
        const auto first = found.size();
        for (int r = 0; r < high; ++r) for (int c = 0; c < wide; ++c) {
            const Point p{c * 2.f + 1, r * 2.f + 1};
            if (reached[r * wide + c] && p.y >= 37 + iconReach &&  // Never on the name sign.
                std::none_of(found.begin(), found.end(), [&](Point q) { return std::abs(q.x - p.x) < gap && std::abs(q.y - p.y) < gap; })) found.push_back(p);
        }
        std::stable_sort(found.begin() + first, found.end(), [&](Point a, Point b) { return rank(a) < rank(b); });
    }
    for (auto& p : found) { p.x += layout.room(slot).x; p.y += layout.room(slot).y; }
    return found;
}

// A room's numbered seat. With more agents than seats, two share one.
inline Point seatPoint(const Layout& layout, int room, int index) {
    const auto all = seats(layout, layout.slotFor(room));
    return all[index % all.size()];
}

// To 1/16 unit, so walks of equal length add up to exactly the same number.
inline Point snap(Point p) { return {std::round(p.x * 16) / 16, std::round(p.y * 16) / 16}; }

// The room a point is in or in front of the door of, or -1. Nobody walks through a room, so a hall counting as one does no harm.
inline int slotUnder(const Layout& layout, Point p) {
    for (int slot = 0; slot < layout.slotCount(); ++slot) {
        const auto r = layout.room(slot);
        const bool down = layout.opensDown(slot);
        if (p.x >= r.x && p.x <= r.x + r.w && p.y >= r.y - (down ? 0 : hallWidth / 2) && p.y <= r.y + r.h + (down ? hallWidth / 2 : 0)) return slot;
    }
    return -1;
}

// The shortest walk, then the one with fewest turns: straight lines only, down the middle of halls and doorways, around
// furniture, and into no room but the one the agent is in and the one it is going to. heading is the way it is already
// walking, so a tie carries on rather than turning back. Empty if it can't get there; then just put it at the goal.
inline std::vector<Point> walkingPath(const Layout& layout, Point start, Point heading, int to, Point goal) {
    struct RoomMap { int x, y; bool down; Furniture items; };
    std::vector<RoomMap> maps;
    std::set<float> xSet, ySet;
    const int from = slotUnder(layout, start), columns = layout.columns, rows = layout.slotCount() / columns;
    constexpr int stepX = roomWidth + hallWidth, stepY = roomHeight + hallWidth, half = hallWidth / 2, inset = 6 + iconReach;
    auto hallX = [&](int line) { return floorEdge + line * stepX - half; };  // Between columns line - 1 and line.
    auto hallLine = [&](int line) { return floorEdge + line * stepY - half; };
    const Point exactGoal = goal;
    start = snap(start);
    goal = snap(goal);
    for (Point p : {start, goal}) { xSet.insert(p.x); ySet.insert(p.y); }
    for (int line = 1; line <= columns; ++line) xSet.insert(float(hallX(line)));
    for (int line = 1; line <= rows; ++line) ySet.insert(float(hallLine(line)));
    for (int slot : {from, to}) {
        if (slot < 0 || (slot == from && !maps.empty())) continue;
        const auto r = layout.room(slot);
        RoomMap m{int(r.x), int(r.y), layout.opensDown(slot), furniture(layout, slot)};
        auto cut = [&](int x, int y) {
            if (x >= inset && x <= roomWidth - inset) xSet.insert(float(m.x + x));
            if (y >= inset && y <= roomHeight - inset) ySet.insert(float(m.y + y));
        };
        cut(inset, inset);
        cut(roomWidth - inset, roomHeight - inset);
        cut(roomWidth / 2, -1);
        for (const auto& b : m.items.blocks) { cut(b.l - iconReach, b.t - iconReach); cut(b.r + iconReach, b.b + iconReach); }
        maps.push_back(std::move(m));
    }
    const auto lit = layout.lit();
    auto isLit = [&](int column, int row) { return column >= 0 && row >= 0 && column < columns && row < rows && lit[row * columns + column]; };
    const bool lastHall = layout.opensDown(layout.slotCount() - 1);  // Only then is the hall below the bottom row needed.
    // Both points are neighbors on the grid below, so a stretch between them is all clear or it isn't.
    auto clear = [&](Point a, Point b) {
        const float x0 = std::min(a.x, b.x), x1 = std::max(a.x, b.x), y0 = std::min(a.y, b.y), y1 = std::max(a.y, b.y);
        for (const auto& m : maps) {
            const int l = m.x + inset, r = m.x + roomWidth - inset, t = m.y + inset, bottom = m.y + roomHeight - inset;
            if (x0 >= l && x1 <= r && y0 >= t && y1 <= bottom &&
                std::none_of(m.items.blocks.begin(), m.items.blocks.end(), [&](const Block& k) {
                    return x1 > m.x + k.l - iconReach && x0 < m.x + k.r + iconReach && y1 > m.y + k.t - iconReach && y0 < m.y + k.b + iconReach;
                })) return true;
            if (x0 == x1 && x0 == m.x + roomWidth / 2 && y0 >= (m.down ? bottom : m.y - half) &&
                y1 <= (m.down ? m.y + roomHeight + half : t)) return true;  // The doorway.
            for (const auto& c : m.items.chairs) {  // The straight step to a chair.
                const int x = m.x + c.x, y = m.y + c.y;
                if (x0 >= std::min(x, x + c.dx) && x1 <= std::max(x, x + c.dx) && y0 >= std::min(y, y + c.dy) && y1 <= std::max(y, y + c.dy)) return true;
            }
        }
        if (y0 == y1) {
            const int line = int(std::lround((y0 - hallLine(0)) / stepY)), column = int(std::floor((x0 - hallX(0)) / stepX));
            return y0 == hallLine(line) && line >= 1 && line <= rows - !lastHall && x0 >= floorEdge + half &&
                   x1 <= (columns == 1 ? hallX(1) : floorEdge + columns * stepX - hallWidth - half) && (isLit(column, line - 1) || isLit(column, line));
        }
        const int line = int(std::lround((x0 - hallX(0)) / stepX)), row = int(std::floor((y0 - hallLine(0)) / stepY));
        return x0 == hallX(line) && line >= 1 && line <= std::max(1, columns - 1) && y0 >= hallLine(1) && y1 <= hallLine(rows - !lastHall) &&
               (isLit(line - 1, row) || isLit(line, row));
    };

    const std::vector<float> xs(xSet.begin(), xSet.end()), ys(ySet.begin(), ySet.end());
    const int wide = int(xs.size()), high = int(ys.size());
    auto index = [&](Point p) {
        return int(std::lower_bound(ys.begin(), ys.end(), p.y) - ys.begin()) * wide + int(std::lower_bound(xs.begin(), xs.end(), p.x) - xs.begin());
    };
    auto at = [&](int node) { return Point{xs[node % wide], ys[node / wide]}; };
    static constexpr int dx[] = {1, 0, -1, 0}, dy[] = {0, 1, 0, -1};
    // One number holds the length, in 1/16 units, then the turns. A tie goes to the lower node, so the same walk always wins.
    std::vector<int64_t> best(wide * high * 4, INT64_MAX);
    std::vector<int> before(wide * high * 4, -1);
    std::priority_queue<std::pair<int64_t, int>, std::vector<std::pair<int64_t, int>>, std::greater<>> open;
    const int first = index(start), last = index(goal);
    if (first == last) return {exactGoal};
    int finish = -1;
    auto leave = [&](int node, int way, int64_t cost, int state) {
        for (int d = 0; d < 4; ++d) {
            const int c = node % wide + dx[d], r = node / wide + dy[d];
            if (c < 0 || r < 0 || c >= wide || r >= high || !clear(at(node), at(r * wide + c))) continue;
            const int turns = way < 0 || way == d ? 0 : (way + 2) % 4 == d ? 1000 : 1;  // Turning back is never worth it for a tie.
            const Point a = at(node), b = at(r * wide + c);
            const int64_t next = cost + (int64_t((std::abs(b.x - a.x) + std::abs(b.y - a.y)) * 16) << 16) + turns;
            const int s = (r * wide + c) * 4 + d;
            if (next >= best[s]) continue;
            best[s] = next;
            before[s] = state;
            open.push({next, s});
        }
    };
    leave(first, heading.x > 0 ? 0 : heading.y > 0 ? 1 : heading.x < 0 ? 2 : heading.y < 0 ? 3 : -1, 0, -1);
    while (!open.empty()) {
        const auto [cost, s] = open.top();
        open.pop();
        if (cost != best[s]) continue;
        if (s / 4 == last) { finish = s; break; }
        leave(s / 4, s % 4, cost, s);
    }
    std::vector<Point> path;
    for (int s = finish, later = -1; s >= 0; later = s, s = before[s])
        if (later < 0 || s % 4 != later % 4) path.push_back(later < 0 ? exactGoal : at(s / 4));
    std::reverse(path.begin(), path.end());
    return path;
}

struct Walker {
    Point position, goal, heading{0, 0};
    std::vector<Point> path{};
    size_t next = 0;
};

// Moves an agent toward its seat. If the seat changes on the way, it goes on from where it is. True while it is walking.
// When the floor changes: shift position if room 0 moved, then set goal to {-1, -1}, so it looks for a new way.
inline bool advanceWalker(Walker& walk, const Layout& layout, int slot, Point goal, float distance) {
    if (walk.goal.x != goal.x || walk.goal.y != goal.y) {
        walk.position = snap(walk.position);
        walk.path = walkingPath(layout, walk.position, walk.heading, slot, goal);
        walk.next = 0;
        walk.goal = goal;
        if (walk.path.empty()) walk.position = goal;
    }
    while (walk.next < walk.path.size()) {
        const Point next = walk.path[walk.next];
        const float dx = next.x - walk.position.x, dy = next.y - walk.position.y, length = std::hypot(dx, dy);
        if (length > 0) walk.heading = {dx / length, dy / length};
        if (length > distance) {
            walk.position.x += walk.heading.x * distance;
            walk.position.y += walk.heading.y * distance;
            return true;
        }
        walk.position = next;
        distance -= length;
        ++walk.next;
    }
    walk.heading = {0, 0};
    return false;
}

} // namespace office
