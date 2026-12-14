#pragma once

#include "board.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <istream>
#include <iterator>
#include <map>
#include <numeric>
#include <ostream>
#include <process.h>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace office {

constexpr int roleRooms = 6;
constexpr int maxRooms = 30;
constexpr int maxColumns = 8;
constexpr int paletteCount = 3;
// Every room is one size and every hall and doorway is one width. Hall centers fall on whole units.
constexpr int roomWidth = 242, roomHeight = 190, hallWidth = 56, floorEdge = 12;

// By app and agent, with every spelling of an app's folder as one.
struct ByAgent {
    using Key = std::pair<std::string, std::string>;
    bool operator()(const Key& a, const Key& b) const {
        const auto x = appKey(a.first), y = appKey(b.first);
        return x != y ? x < y : a.second < b.second;
    }
};

enum class RoomType { Unassigned, Office, MeetingRoom, Workshop, Lounge };
enum class Placing { Unchanged, Changed, FloorFull, NoSuchRoom };  // What became of an office record.

struct Room {
    float x, y, w, h;
};

struct Point {
    float x, y;
};

struct Layout {
    int columns;
    int count;
    int rows = 0;
    int palette = 0;

    Layout() : Layout(3, roleRooms) {}
    Layout(int columns, int count) : columns(columns), count(count) {
        roomSlots.fill(-1);
        std::iota(roomSlots.begin(), roomSlots.begin() + std::clamp(count, 0, maxRooms), 0);
    }

    bool valid() const {
        if (columns < 1 || columns > maxColumns || count < roleRooms || count > maxRooms ||
            rows < 0 || rows > slotLimit / columns || palette < 0 || palette >= paletteCount ||
            retainedSlots < 0 || retainedSlots > slotLimit) return false;
        std::array<bool, slotLimit> used{};
        int occupied = 0;
        for (int id = 0; id < maxRooms; ++id) {
            int slot = roomSlots[id];
            if (roomTypes[id] < RoomType::Unassigned || roomTypes[id] > RoomType::Lounge ||
                ((slot < 0 || id < roleRooms) && roomTypes[id] != RoomType::Unassigned)) return false;
            if (slot == -1 && id >= roleRooms) continue;
            if (slot < 0 || slot >= slotLimit || (rows && slot >= columns * rows) || used[slot]) return false;
            used[slot] = true;
            ++occupied;
        }
        for (const auto& [key, room] : offices)
            if (key.first.empty() || key.second.empty() || slotFor(room) < 0) return false;
        for (const auto& [key, date] : placed)
            if (key.first.empty() || key.second.empty() || date <= 0) return false;
        if (ownColumns < 0 || ownRows < 0 || ownLeft < 0 || ownTop < 0 || ownColumns > columns || ownLeft > columns - ownColumns ||
            (!ownColumns && (ownRows || ownLeft || ownTop)) || (ownColumns && !ownRows)) return false;
        return occupied == count && slotCount() <= slotLimit && (!ownRows || ownTop <= slotCount() / columns - ownRows);
    }

    int slotCount() const {
        if (rows) return columns * rows;
        int extent = std::max(retainedSlots, 1 + *std::max_element(roomSlots.begin(), roomSlots.end()));
        if (extent == count && count < maxRooms) ++extent;
        return (extent + columns - 1) / columns * columns;
    }

    bool setGrid(int width, int height) {
        if (width < 1 || width > maxColumns || height < 1 || height > slotLimit / width ||
            width * height < count) return false;
        // Rooms that are all back in the customer's own grid keep their places in it.
        if (ownColumns && std::all_of(roomSlots.begin(), roomSlots.end(), [&](int slot) { return slot < 0 || inOwnGrid(slot % columns, slot / columns); }))
            for (int& slot : roomSlots) if (slot >= 0) slot = (slot / columns - ownTop) * ownColumns + slot % columns - ownLeft;
        const int capacity = width * height;
        int firstFree = 0;
        for (int& slot : roomSlots) if (slot >= capacity) {
            while (roomAt(firstFree) >= 0) ++firstFree;
            slot = firstFree;
        }
        columns = width;
        rows = height;
        retainedSlots = 0;
        ownColumns = ownRows = ownLeft = ownTop = 0;
        return true;
    }

    bool inBox(int slot, int first, int last) const {
        const int col = slot % columns, row = slot / columns;
        return col >= std::min(first % columns, last % columns) &&
               col <= std::max(first % columns, last % columns) &&
               row >= std::min(first / columns, last / columns) &&
               row <= std::max(first / columns, last / columns);
    }

    int addOffices(int first, int last) {
        const int slots = slotCount();
        if (first < 0 || last < 0 || first >= slots || last >= slots) return 0;
        Layout next = *this;
        for (int slot = 0; slot < slots; ++slot) {
            if (!inBox(slot, first, last) || roomAt(slot) >= 0) continue;
            int id;
            if (!next.addRoom(slot, &id)) return -1;
            next.setRoomType(id, RoomType::Office);
        }
        const int added = next.count - count;
        *this = next;
        return added;
    }

    int roomAt(int slot) const {
        if (slot < 0) return -1;
        auto found = std::find(roomSlots.begin(), roomSlots.end(), slot);
        return found == roomSlots.end() ? -1 : int(found - roomSlots.begin());
    }

    int slotFor(int id) const {
        return id >= 0 && id < maxRooms ? roomSlots[id] : -1;
    }

    RoomType roomType(int id) const {
        return slotFor(id) >= 0 ? roomTypes[id] : RoomType::Unassigned;
    }

    bool setRoomType(int id, RoomType type) {
        if (id < roleRooms || slotFor(id) < 0 || type < RoomType::Unassigned || type > RoomType::Lounge) return false;
        roomTypes[id] = type;
        return true;
    }

    int officeFor(const std::string& workspace, const std::string& agent) const {
        const auto found = offices.find({workspace, agent});
        return found != offices.end() ? found->second : -1;
    }

    bool assignOffice(const std::string& workspace, const std::string& agent, int room) {
        if (workspace.empty() || agent.empty()) return false;
        if (room == -1) return offices.erase({workspace, agent}) > 0;
        if (slotFor(room) < 0 || officeFor(workspace, agent) == room) return false;
        offices.insert_or_assign({workspace, agent}, room);
        return true;
    }

    bool moveRoom(int sourceSlot, int targetSlot) {
        int source = roomAt(sourceSlot);
        if (source < 0 || sourceSlot == targetSlot || targetSlot < 0 || targetSlot >= slotCount()) return false;
        int target = roomAt(targetSlot);
        if (target >= 0) roomSlots[target] = sourceSlot;
        roomSlots[source] = targetSlot;
        return true;
    }

    bool addRoom(int slot = -1, int* addedId = nullptr) {
        if (count >= maxRooms) return false;
        if (slot == -1) {
            slot = 0;
            while (roomAt(slot) >= 0) ++slot;
        }
        if (slot < 0 || slot >= slotCount() || roomAt(slot) >= 0) return false;
        auto vacant = std::find(roomSlots.begin() + roleRooms, roomSlots.end(), -1);
        *vacant = slot;
        ++count;
        if (addedId) *addedId = int(vacant - roomSlots.begin());
        return true;
    }

    bool canDeleteRoom(int slot) const {
        return roomAt(slot) >= roleRooms;
    }

    bool deleteRoom(int slot) {
        int id = roomAt(slot);
        if (id < roleRooms) return false;
        roomSlots[id] = -1;
        roomTypes[id] = RoomType::Unassigned;
        std::erase_if(offices, [id](const auto& entry) { return entry.second == id; });
        retainedSlots = std::max(retainedSlots, slot + 1);
        --count;
        return true;
    }

    // A new room right of, below, left of or above this room, in that order; the nearest free cell if all four are taken.
    // False when the floor is full. Growing renumbers the slots and can shift every room by the same amount, so the caller
    // must not be holding a slot (a drag, an open menu), and must shift the walking agents too.
    bool addBeside(int id, RoomType type, int* addedId = nullptr) {
        if (count >= maxRooms || slotFor(id) < 0) return false;
        Layout next = *this;
        int added;
        if (!next.addRoom(next.cellBeside(id), &added)) return false;
        next.setRoomType(added, type);
        *this = next;
        if (addedId) *addedId = added;
        return true;
    }

    // Applies one office record from the Project Manager. Changed: the layout must be saved.
    // A record is used once, so the customer's later moves and deletions stand.
    Placing placeOffice(const std::string& workspace, const std::string& agent, int beside, int64_t date) {
        const auto key = std::pair{workspace, agent};
        const auto used = placed.find(key);
        const bool firstTime = used == placed.end();  // addBeside replaces the map.
        if (workspace.empty() || agent.empty() || date <= 0 || (!firstTime && date <= used->second)) return Placing::Unchanged;
        if (officeFor(workspace, agent) >= 0) {  // The customer's own choice of office wins.
            if (firstTime) return Placing::Unchanged;
            used->second = date;  // Or deleting the office later would bring it straight back.
            return Placing::Changed;
        }
        if (slotFor(beside) < 0) return Placing::NoSuchRoom;
        int office;
        if (!addBeside(beside, RoomType::Office, &office)) return Placing::FloorFull;
        assignOffice(workspace, agent, office);
        // A lounge with the 1st, 5th, 9th... office, unless the customer already has enough.
        const auto lounges = size_t(std::count(roomTypes.begin(), roomTypes.end(), RoomType::Lounge));
        if (firstTime && placed.size() % 4 == 0 && lounges <= placed.size() / 4) addBeside(office, RoomType::Lounge);
        placed[key] = date;
        return Placing::Changed;
    }

    // This app's own floor, from one that every app shared: without the other apps' agents, and without the offices their records
    // built. Every other room keeps its place, and so does the hall.
    // shortcut: the file does not say which room a record built, only whose office it is now. If the customer gave that agent
    // another room of type Office, that one goes. Save the built room's number if that ever matters.
    Layout forApp(const std::string& app) const {
        auto its = [own = appKey(app)](const auto& entry) { return appKey(entry.first.first) == own; };
        Layout next = *this;
        for (const auto& record : placed) {
            const int room = next.officeFor(record.first.first, record.first.second);
            const bool mine = its(record) || std::any_of(offices.begin(), offices.end(), [&](auto& o) { return its(o) && o.second == room; });
            if (!mine && next.roomType(room) == RoomType::Office) next.deleteRoom(next.slotFor(room));
        }
        std::erase_if(next.offices, [&](auto& o) { return !its(o); });
        std::erase_if(next.placed, [&](auto& p) { return !its(p); });
        return next;
    }

    // An empty cell the floor grew past, outside the grid the customer chose: drawn dark.
    bool grownPast(int slot) const { return roomAt(slot) < 0 && !inOwnGrid(slot % columns, slot / columns); }

    // The cells with hall on all sides: rooms, the customer's own grid, and enough cells between to join a room to it.
    std::vector<bool> lit() const {
        std::vector<bool> cells(slotCount());
        for (int slot = 0; slot < slotCount(); ++slot) cells[slot] = !grownPast(slot);
        for (int slot : roomSlots) if (slot >= 0)
            for (int column = slot % columns, row = slot / columns; !inOwnGrid(column, row); cells[row * columns + column] = true) {
                column += (column < ownLeft) - (column >= ownLeft + ownColumns);
                row += (row < ownTop) - (row >= ownTop + ownRows);
            }
        return cells;
    }

    // Rooms face the main hall, which stays below the customer's own first row: rooms down to there open down, the rest up.
    bool opensDown(int slot) const { return slot / columns <= ownTop; }

    Room room(int slot) const {
        return {float(floorEdge + slot % columns * (roomWidth + hallWidth)), float(floorEdge + slot / columns * (roomHeight + hallWidth)),
                float(roomWidth), float(roomHeight)};
    }

    // The middle of the hall this room opens onto.
    float hallY(int slot) const {
        const auto r = room(slot);
        return opensDown(slot) ? r.y + r.h + hallWidth / 2 : r.y - hallWidth / 2;
    }

    // Where its name goes: at the left end, or where the customer's own rooms start.
    Point mainHall() const {
        const int slot = ownTop * columns + ownLeft;
        return {room(slot).x + 12, hallY(slot)};
    }

    // The hall around a cell, as far as the outer wall.
    Room hall(int slot) const {
        const auto r = room(slot);
        const float x = std::max(float(floorEdge), r.x - hallWidth), y = std::max(float(floorEdge), r.y - hallWidth);
        return {x, y, std::min(width() - floorEdge, r.x + r.w + hallWidth) - x, std::min(height() - floorEdge, r.y + r.h + hallWidth) - y};
    }

    // The plants, at the ends of halls where nobody walks: beside an outermost room of the first or last row.
    std::vector<Point> hallPlants() const {
        const auto cells = lit();
        std::vector<Point> all;
        for (int slot = 0; slot < slotCount(); ++slot) {
            const bool first = slot < columns;
            if (slot % columns && (first || slot >= slotCount() - columns) && cells[slot] != cells[slot - 1])
                all.push_back({room(slot).x - hallWidth / 2 - 11, first ? floorEdge + 6 : height() - floorEdge - 30});
        }
        return all;
    }

    // Every room in view, however small that makes them.
    float zoom(float w, float h) const { return std::min(w / width(), h / height()); }

    float width() const {  // One column needs a hall down its side.
        const auto last = room(columns - 1);
        return last.x + last.w + floorEdge + (columns == 1 ? hallWidth : 0);
    }

    float height() const {  // One row needs a hall below it.
        const auto last = room(slotCount() - 1);
        return last.y + last.h + floorEdge + (opensDown(slotCount() - 1) ? hallWidth : 0);
    }

    friend std::istream& operator>>(std::istream& in, Layout& layout) {
        int columns, count;
        if (!(in >> columns >> count)) return in;
        Layout next(columns, count);
        if (!next.valid()) {
            in.setstate(std::ios::failbit);
            return in;
        }

        if (!in.eof()) in >> std::ws;
        if (!in.eof()) {
            int entries = count;
            std::string version;
            if (in.peek() == 'v') {
                if (!(in >> version >> next.retainedSlots)) return in;
                if (version.size() != 2 || version < "v2" || version > "v6") {
                    in.setstate(std::ios::failbit);
                    return in;
                }
                if (version >= "v4" && !(in >> next.rows >> next.palette)) return in;
                entries = maxRooms;
            }
            for (int id = 0; id < entries; ++id)
                if (!(in >> next.roomSlots[id])) return in;
            if (version >= "v3") {
                for (auto& type : next.roomTypes) {
                    int value;
                    if (!(in >> value)) return in;
                    type = static_cast<RoomType>(value);
                }
            }
            if (version >= "v5") {
                int assignments;
                if (!(in >> assignments)) return in;
                if (assignments < 0) in.setstate(std::ios::failbit);
                for (int i = 0; i < assignments; ++i) {
                    std::string workspace, agent;
                    int room;
                    if (!(in >> std::quoted(workspace) >> std::quoted(agent) >> room)) return in;
                    // Two spellings of one app used to be two apps. The first one saved counts.
                    if (const auto same = next.offices.find({workspace, agent}); same != next.offices.end() && same->first.first != workspace) continue;
                    if (next.officeFor(workspace, agent) >= 0 || room < 0 || !next.assignOffice(workspace, agent, room)) {
                        in.setstate(std::ios::failbit);
                        return in;
                    }
                }
            }
            if (version == "v6") {
                int records;
                if (!(in >> next.ownColumns >> next.ownRows >> next.ownLeft >> next.ownTop >> records)) return in;
                if (records < 0) in.setstate(std::ios::failbit);
                for (int i = 0; i < records; ++i) {
                    std::string workspace, agent;
                    int64_t date;
                    if (!(in >> std::quoted(workspace) >> std::quoted(agent) >> date)) return in;
                    const auto [same, added] = next.placed.insert({{workspace, agent}, date});
                    if (!added && same->first.first != workspace) same->second = std::max(same->second, date);
                    else if (!added) {
                        in.setstate(std::ios::failbit);
                        return in;
                    }
                }
            }
            if (!in.eof()) in >> std::ws;
        }
        if (in && in.eof() && next.valid()) layout = next;
        else in.setstate(std::ios::failbit);
        return in;
    }

    friend std::ostream& operator<<(std::ostream& out, const Layout& layout) {
        out << layout.columns << ' ' << layout.count << (layout.v6() ? "\nv6 " : "\nv5 ")  // v5 until it is needed.
            << layout.retainedSlots << ' '
            << layout.rows << ' ' << layout.palette << '\n';
        for (int slot : layout.roomSlots) out << slot << ' ';
        out << '\n';
        for (RoomType type : layout.roomTypes) out << static_cast<int>(type) << ' ';
        out << '\n' << layout.offices.size() << '\n';
        for (const auto& [key, room] : layout.offices)
            out << std::quoted(key.first) << ' ' << std::quoted(key.second) << ' ' << room << '\n';
        if (layout.v6()) {
            out << layout.ownColumns << ' ' << layout.ownRows << ' ' << layout.ownLeft << ' ' << layout.ownTop << ' ' << layout.placed.size() << '\n';
            for (const auto& [key, date] : layout.placed)
                out << std::quoted(key.first) << ' ' << std::quoted(key.second) << ' ' << date << '\n';
        }
        return out;
    }

private:
    // Leave space for empty cells beyond the 30-room limit.
    static constexpr int slotLimit = 36;
    std::array<int, maxRooms> roomSlots{};
    std::array<RoomType, maxRooms> roomTypes{};
    std::map<std::pair<std::string, std::string>, int, ByAgent> offices;
    int retainedSlots = 0;

    std::map<std::pair<std::string, std::string>, int64_t, ByAgent> placed;  // The last office record used, by workspace and agent.
    int ownColumns = 0, ownRows = 0, ownLeft = 0, ownTop = 0;  // The grid before it grew and where it is now; 0 until then.

    bool v6() const { return !placed.empty() || ownColumns; }

    bool inOwnGrid(int column, int row) const {
        return !ownColumns || (column >= ownLeft && column < ownLeft + ownColumns && row >= ownTop && row < ownTop + ownRows);
    }

    bool isRoom(int column, int row) const {
        return column >= 0 && column < columns && row >= 0 && roomAt(row * columns + column) >= 0;
    }

    void grow(int left, int top, int width, int height) {
        if (!ownColumns) {
            ownColumns = columns;
            ownRows = slotCount() / columns;
        }
        ownLeft += left;
        ownTop += top;
        for (int& slot : roomSlots) if (slot >= 0) slot = (slot / columns + top) * width + slot % columns + left;
        columns = width;
        if (rows) rows = height;
        else retainedSlots = width * height;
    }

    // Right, below, left, above. If none is open: the fewest steps away, then touching most rooms, then lowest, then farthest right.
    int cellBeside(int id) {
        const int atColumn = slotFor(id) % columns, atRow = slotFor(id) / columns, height = slotCount() / columns;
        auto open = [&](int column, int row) {
            const int w = std::max(columns, column + 1) - std::min(column, 0), h = std::max(height, row + 1) - std::min(row, 0);
            return !isRoom(column, row) && w <= maxColumns && w * h <= slotLimit;
        };
        int bestColumn = atColumn, bestRow = atRow, bestSteps = 99, bestWalls = 0;
        for (auto [x, y] : {std::pair{1, 0}, {0, 1}, {-1, 0}, {0, -1}})
            if (bestSteps == 99 && open(atColumn + x, atRow + y)) {
                bestColumn = atColumn + x;
                bestRow = atRow + y;
                bestSteps = 1;
            }
        if (bestSteps > 1) for (int row = -1; row <= height; ++row) for (int column = -1; column <= columns; ++column) {
            const int walls = isRoom(column, row + 1) + isRoom(column + 1, row) + isRoom(column - 1, row) + isRoom(column, row - 1);
            const int steps = std::abs(column - atColumn) + std::abs(row - atRow);
            if (!walls || !open(column, row) || steps > bestSteps || (steps == bestSteps && walls < bestWalls)) continue;
            bestColumn = column;  // Going down and right, so a tie goes to the later cell.
            bestRow = row;
            bestSteps = steps;
            bestWalls = walls;
        }
        const int left = bestColumn < 0, top = bestRow < 0, width = std::max(columns, bestColumn + 1) + left, high = std::max(height, bestRow + 1) + top;
        if (width > columns || high > height) grow(left, top, width, high);
        return (bestRow + top) * columns + bestColumn + left;
    }
};

constexpr const char* roomNames[roleRooms] = {"PROJECT MANAGEMENT", "DESIGN STUDIO", "ENGINEERING", "STUDENT OFFICE", "MEETING ROOM", "OPERATIONS"};
constexpr const char* roomTypeNames[] = {"Unassigned", "Office", "Meeting room", "Workshop", "Lounge"};

inline std::string upper(std::string s) { for (auto& c : s) c = char(std::toupper((unsigned char)c)); return s; }

// Keep the full name for placement records, menus and agent details.
inline std::string roomName(const Layout& layout, int id, const std::vector<OfficeRecord>& records) {
    if (id < roleRooms) return roomNames[id];
    const auto type = layout.roomType(id);
    if (type == RoomType::Office)
        for (const auto& r : records) if (layout.officeFor(r.workspace, r.agent) == id) return upper(r.name) + "'S OFFICE";
    const auto label = "ROOM " + std::to_string(id + 1);
    return type == RoomType::Unassigned ? label : label + " \xC2\xB7 " + roomTypeNames[int(type)];
}

inline std::string floorSign(const Layout& layout, int id, const std::vector<OfficeRecord>& records) {
    if (id >= roleRooms && layout.roomType(id) == RoomType::Office) return "Office";
    return roomName(layout, id, records);
}

// The room with this name, or with this number ("Room 9"), or -1.
inline int roomNamed(const Layout& layout, const std::string& name, const std::vector<OfficeRecord>& records) {
    for (int id = 0; id < maxRooms; ++id) if (layout.slotFor(id) >= 0) {
        const auto sign = upper(roomName(layout, id, records));
        if (sign == upper(name) || sign.starts_with(upper(name) + " \xC2\xB7")) return id;
    }
    return -1;
}

// What became of each office record. Each is used once, in order, so one new office can go beside another.
inline std::vector<Placing> placeOffices(Layout& layout, const std::vector<OfficeRecord>& records) {
    std::vector<Placing> all;
    for (const auto& r : records) all.push_back(layout.placeOffice(r.workspace, r.agent, roomNamed(layout, r.beside, records), r.date));
    return all;
}

// Each app's floor has its own file, named after the app's folder, beside the one floor every app used to share:
// office-layout.local.txt, then office-layout.f%3A%5Cmy_app.local.txt. The shared file is only ever read.
struct SavedFloor {
    std::filesystem::path shared, file;  // file: empty if the floor must not be saved.
    std::string app;
    Layout plan;
    bool unread = false;  // There is a saved floor, but it could not be read. The plan is a stand-in.
    bool inUse = false;   // Unread because it could not even be opened, so it may be perfectly good.
};
enum class Saving { Saved, Failed, Reread };  // Reread: the saved floor could be read after all. It is the plan now, and the change was dropped.

inline std::filesystem::path floorFile(const std::filesystem::path& shared, const std::string& app) {
    std::wstring name = shared.filename().wstring(), part = L".";
    for (unsigned char c : appKey(app)) {
        char code[4];
        std::snprintf(code, sizeof code, std::isalnum(c) || c == '_' || c == '-' || c == '.' ? "%c" : "%%%02X", c);
        for (const char* p = code; *p; ++p) part += wchar_t(*p);
    }
    return shared.parent_path() / name.insert(std::min(name.find(L'.'), name.size()), part);
}

// The app's own floor, or its part of the shared one until it has been changed.
inline SavedFloor readFloor(const std::filesystem::path& shared, const std::string& app) {
    SavedFloor floor;
    floor.shared = shared;
    floor.app = app;
    floor.file = floorFile(shared, app);
    auto read = [&](const std::filesystem::path& file) {  // False if there is no such file.
        std::error_code error;
        if (!std::filesystem::exists(file, error) && !error) return false;
        std::ifstream in(file);
        floor.unread = !(in >> floor.plan);
        floor.inUse = floor.unread && (!in.is_open() || in.bad());
        return true;
    };
    if (!read(floor.file) && read(shared)) floor.plan = floor.plan.forApp(app);
    return floor;
}

// Tries again to read a floor that could not be read. True if the saved one is now the plan.
inline bool rereadFloor(SavedFloor& floor) {
    if (!floor.unread) return false;
    auto again = readFloor(floor.shared, floor.app);
    floor.inUse = again.inUse;
    if (again.unread) return false;
    if (floor.file.empty()) again.file.clear();
    floor = std::move(again);
    return true;
}

// What the customer is told while the floor shown is a stand-in, or "".
inline std::string standInNotice(const SavedFloor& floor) {
    return !floor.unread ? "" : floor.inUse
        ? "Stand-in rooms: your saved floor is in use by another program. Changes can't be saved until it can be read."
        : "Stand-in rooms: your saved floor could not be read. If you change these, the damaged file is kept as a copy.";
}

// Failed: nothing was changed. A floor that could not be read is never written over for a record, or while it is in use.
// The customer's own change replaces a damaged one, once it has been copied to a new .bak file.
inline Saving saveFloor(SavedFloor& floor, const Layout& next, bool byCustomer) {
    namespace fs = std::filesystem;
    if (rereadFloor(floor)) return Saving::Reread;
    if (floor.unread && (!byCustomer || floor.inUse)) return Saving::Failed;
    if (!floor.file.empty()) {
        std::error_code error;
        const auto with = [&](const std::wstring& end) { return fs::path(floor.file.wstring() + end); };
        if (floor.unread && fs::exists(floor.file, error)) {
            int n = 1;
            auto copy = with(L".bak");
            while (fs::exists(copy, error) && !error) copy = with(L".bak" + std::to_wstring(++n));
            if (!error) fs::copy_file(floor.file, copy, error);  // Fails if that name has just been taken.
        }
        if (error) return Saving::Failed;
        const auto temp = with(L"." + std::to_wstring(_getpid()) + L".tmp");
        std::ofstream out(temp);
        out << next;
        out.close();
        if (out.good()) fs::rename(temp, floor.file, error);
        if (!out.good() || error) {
            fs::remove(temp, error);
            return Saving::Failed;
        }
    }
    floor.plan = next;
    floor.unread = floor.inUse = false;
    return Saving::Saved;
}

} // namespace office
