// R13: the floor's rules. Included into tests.cpp, which calls floorTests().
#include "floor_route.hpp"
#include "lounge.hpp"
#include "name_tags.hpp"
#include <random>

// Shaped like the customer's floor: a full 4 x 2 grid with eight rooms.
static office::Layout sampleFloor() {
    std::istringstream in("4 8\nv5 0 2 0\n0 3 2 1 6 7 5 4 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 \n"
                          "0 0 0 0 0 0 3 2 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 \n1\n\"X:\\\\Demo\" \"designer\" 1\n");
    office::Layout plan;
    CHECK(bool(in >> plan));
    return plan;
}
static std::string savedFloor(const office::Layout& layout) { std::ostringstream out; out << layout; return out.str(); }

static void floorSizes() {
    const office::Layout plan = sampleFloor();
    CHECK(plan.width() == 1160 && plan.height() == 460);
    const auto first = plan.room(0), next = plan.room(5);
    CHECK(first.x == 12 && first.y == 12 && first.w == 242 && first.h == 190);
    CHECK(next.x - first.x - first.w == 56 && next.y - first.y - first.h == 56);
    CHECK(plan.opensDown(3) && !plan.opensDown(4) && plan.hallY(0) == 230 && plan.hallY(4) == 230);
    // Hall on every side of a cell, as far as the outer wall.
    const auto corner = plan.hall(0), low = plan.hall(6);
    CHECK(corner.x == 12 && corner.y == 12 && corner.x + corner.w == 310 && corner.y + corner.h == 258);
    CHECK(low.x == 552 && low.y == 202 && low.x + low.w == 906 && low.y + low.h == 448);
    const auto lit = plan.lit();
    CHECK(lit.size() == 8 && std::count(lit.begin(), lit.end(), true) == 8);
    // One column needs a hall down its side; one row needs one below it.
    CHECK((office::Layout{1, 6}).hall(0).w == 298 && (office::Layout{1, 6}).width() == 322);
    office::Layout row{8, 8};
    CHECK(row.setGrid(8, 1) && row.height() == 270 && row.hall(0).h == 246);

    // The floor fits its space both ways, however small that makes it.
    CHECK(std::abs(plan.zoom(843, 432) - 843.f / 1160) < .001f && plan.zoom(1160, 230) == .5f);
    // The icon, the status dot (3.8 pixels past its edge) and the selected outline (3) stay within reach at any zoom.
    // Half a pixel is left for the dot's soft edge, down to where the smallest icon is 11 pixels.
    for (float k = .02f; k < 5; k += .001f) {
        const float half = office::iconHalf(k), shrink = office::iconShrink(k);
        CHECK(half <= 16.001f * k && (half + 3.8f * shrink) / k <= office::iconReach && (half + 3 * shrink) / k <= office::iconReach);
        CHECK(k < .35f || (half + 3.8f * shrink + .5f) / k <= office::iconReach);
        CHECK(half >= 11 ? shrink == 1 : shrink < 1);
    }
    CHECK(office::iconHalf(1) == 13.5f && office::iconHalf(2) == 18 && office::iconHalf(.72f) == 11 && office::iconHalf(.5f) == 8);
    CHECK(office::iconShrink(.5f) == 8 / 11.f && office::iconClickHalf(.5f) == 11 && office::iconClickHalf(2) == 18);
}

static int floorColumn(const office::Layout& l, int id) { return l.slotFor(id) % l.columns; }
static int floorRow(const office::Layout& l, int id) { return l.slotFor(id) / l.columns; }
static int floorSteps(const office::Layout& l, int a, int b) { return std::abs(floorColumn(l, a) - floorColumn(l, b)) + std::abs(floorRow(l, a) - floorRow(l, b)); }
static int lounges(const office::Layout& l) {
    int n = 0;
    for (int id = 0; id < office::maxRooms; ++id) n += l.roomType(id) == office::RoomType::Lounge;
    return n;
}
// No room moved against the others, changed its type or turned its door. The whole floor may shift.
static bool keptPlaces(const office::Layout& before, const office::Layout& after) {
    const int right = floorColumn(after, 0) - floorColumn(before, 0), down = floorRow(after, 0) - floorRow(before, 0);
    for (int id = 0; id < office::maxRooms; ++id)
        if (before.slotFor(id) >= 0 && (floorColumn(after, id) != floorColumn(before, id) + right || floorRow(after, id) != floorRow(before, id) + down ||
                                        before.roomType(id) != after.roomType(id) ||
                                        before.opensDown(before.slotFor(id)) != after.opensDown(after.slotFor(id)))) return false;
    return true;
}
// Saves and loads back to the same file.
static bool sound(const office::Layout& l) {
    std::istringstream in(savedFloor(l));
    office::Layout again;
    return l.valid() && in >> again && savedFloor(again) == savedFloor(l);
}

static void officesAreAdded() {
    using office::Placing, office::RoomType;
    const std::string app = "X:\\Demo";
    const office::Layout plan = sampleFloor();
    CHECK(sound(plan) && savedFloor(plan).find("v5") != std::string::npos);

    // Beside each of the eight rooms: right, below, left, above, whichever is free first.
    for (int id = 0; id < 8; ++id) {
        auto l = plan;
        int added = -1;
        CHECK(l.addBeside(id, RoomType::Office, &added) && floorSteps(l, id, added) == 1 && keptPlaces(plan, l) && sound(l) && l.officeFor(app, "designer") == 1);
    }
    for (auto [id, x, y] : {std::tuple{5, 1, 0}, {6, 0, 1}, {7, 0, 1}, {0, -1, 0}, {2, 0, -1}}) {
        auto l = plan;
        int added = -1;
        CHECK(l.addBeside(id, RoomType::Office, &added) && floorColumn(l, added) - floorColumn(l, id) == x && floorRow(l, added) - floorRow(l, id) == y);
    }
    // Boxed in: the nearest free cell.
    office::Layout boxed(3, 9);
    CHECK(boxed.setGrid(3, 3));
    auto past = boxed;
    int added = -1;
    CHECK(past.addBeside(4, RoomType::Office, &added) && keptPlaces(boxed, past) && floorSteps(past, 4, added) == 2);

    // Erlang beside Engineering: its only free side is above, where the door opens down, with the first lounge to the right.
    auto l = plan;
    CHECK(l.placeOffice(app, "erlang", 2, 100) == Placing::Changed);
    const int office = l.officeFor(app, "erlang");
    CHECK(l.columns == 4 && l.slotCount() == 12 && l.count == 10 && l.slotFor(office) == 2 && l.roomType(office) == RoomType::Office);
    CHECK(l.roomType(l.roomAt(3)) == RoomType::Lounge && keptPlaces(plan, l) && sound(l) && savedFloor(l).find("v6") != std::string::npos);
    CHECK(l.opensDown(2) && l.opensDown(7) && !l.opensDown(8) && l.grownPast(0) && l.grownPast(1) && !l.grownPast(2));
    CHECK(l.lit() == std::vector<bool>({false, false, true, true, true, true, true, true, true, true, true, true}));
    // An empty cell of the customer's own grid is not dark.
    auto gap = l;
    CHECK(gap.deleteRoom(gap.slotFor(7)) && !gap.grownPast(8) && gap.lit()[8]);

    // The same record again, or after a reload, changes nothing.
    const std::string once = savedFloor(l);
    CHECK(l.placeOffice(app, "erlang", 2, 100) == Placing::Unchanged && savedFloor(l) == once);

    // The customer moves it: it stays, even when a new record comes. Deleted, it stays deleted until a newer record.
    auto moved = l;
    CHECK(moved.moveRoom(moved.slotFor(office), moved.slotFor(0)));
    const int slot = moved.slotFor(office);
    CHECK(moved.placeOffice(app, "erlang", 2, 101) == Placing::Changed && moved.slotFor(office) == slot && moved.count == 10);
    CHECK(moved.deleteRoom(slot) && moved.placeOffice(app, "erlang", 2, 101) == Placing::Unchanged && moved.officeFor(app, "erlang") < 0);
    CHECK(moved.placeOffice(app, "erlang", 2, 102) == Placing::Changed && moved.officeFor(app, "erlang") >= 0 && lounges(moved) == 1 && sound(moved));
    // Assign office set back to Automatic counts the same way.
    moved = l;
    CHECK(moved.assignOffice(app, "erlang", -1) && moved.placeOffice(app, "erlang", 2, 100) == Placing::Unchanged);
    CHECK(moved.placeOffice(app, "erlang", 2, 103) == Placing::Changed && moved.count == 11);
    // The customer's own choice of office wins, and then a record waits for it to be cleared.
    auto own = plan;
    CHECK(own.assignOffice(app, "ada", 2) && own.placeOffice(app, "ada", 5, 100) == Placing::Unchanged && savedFloor(own).find("v5") != std::string::npos);
    CHECK(own.assignOffice(app, "ada", -1) && own.placeOffice(app, "ada", 5, 100) == Placing::Changed && own.count == 10);

    // Six offices in a row above the floor, all deleted but the last: the cells between keep their halls, so it can be reached.
    auto island = plan;
    int newest = 2;
    for (int i = 0; i < 6; ++i) CHECK(island.addBeside(newest, RoomType::Office, &newest));
    for (int id = 8; id < newest; ++id) CHECK(island.deleteRoom(island.slotFor(id)));
    const auto lit = island.lit();
    CHECK(sound(island) && island.columns == 8 && island.slotFor(newest) == 7);
    for (int slot = 0; slot < 24; ++slot) CHECK(lit[slot] == (slot == 7 || (slot >= 8 && slot < 15) || (slot >= 16 && slot < 20)));
}

static void floorFillsUp() {
    using office::Placing, office::RoomType;
    const std::string app = "X:\\Demo";
    const office::Layout plan = sampleFloor();
    auto placed = [&](office::Layout& l, const std::string& who, int beside) {
        const auto before = l;
        CHECK(l.placeOffice(app, who, beside, 100) == Placing::Changed && keptPlaces(before, l) && sound(l));
    };
    // A lounge with the 1st, 5th and 9th office.
    auto l = plan;
    for (int i = 1; i <= 9; ++i) {
        placed(l, "agent" + std::to_string(i), i % 6);
        CHECK(lounges(l) == (i + 3) / 4);
    }
    // None if the customer already has one per four offices, and one the customer deletes is not rebuilt.
    auto own = plan;
    CHECK(own.setRoomType(6, RoomType::Lounge));
    for (int i = 1; i <= 4; ++i) placed(own, "agent" + std::to_string(i), 5);
    CHECK(lounges(own) == 1);
    CHECK(own.deleteRoom(own.slotFor(own.officeFor(app, "agent1"))) && own.placeOffice(app, "agent1", 5, 101) == Placing::Changed && lounges(own) == 1);
    placed(own, "agent5", 5);
    CHECK(lounges(own) == 2);
    auto quiet = plan;
    placed(quiet, "ada", 2);
    CHECK(quiet.deleteRoom(3) && lounges(quiet) == 0);
    placed(quiet, "ben", 2);
    CHECK(lounges(quiet) == 0);

    // 30 rooms: the record waits, and is used once there is a place.
    office::Layout full(6, office::maxRooms);
    const auto before = savedFloor(full);
    CHECK(full.placeOffice(app, "ada", 5, 100) == Placing::FloorFull && savedFloor(full) == before);
    CHECK(full.deleteRoom(20) && full.placeOffice(app, "ada", 5, 100) == Placing::Changed && full.count == 30 && sound(full));
    // 8 columns and 36 cells: it grows only the ways it can, and not at all from 4 x 9.
    office::Layout wide(8, 8);
    CHECK(wide.setGrid(8, 1) && wide.addBeside(7, RoomType::Office) && wide.columns == 8 && wide.slotCount() == 16 && sound(wide));
    office::Layout cells(4, 29);
    CHECK(cells.setGrid(4, 9) && cells.addBeside(0, RoomType::Office) && cells.columns == 4 && cells.slotCount() == 36 && cells.slotFor(29) == 29);

    // Bad records are ignored.
    auto bad = plan;
    CHECK(bad.placeOffice("", "x", 5, 1) == Placing::Unchanged && bad.placeOffice(app, "", 5, 1) == Placing::Unchanged && bad.placeOffice(app, "x", 5, 0) == Placing::Unchanged);
    CHECK(bad.placeOffice(app, "x", 29, 1) == Placing::NoSuchRoom && savedFloor(bad) == savedFloor(plan));
    // A damaged file is refused whole.
    const auto once = savedFloor(l);
    for (const auto& text : {once.substr(0, once.size() - 5), once + "extra", once + once}) {
        std::istringstream in(text);
        auto kept = plan;
        CHECK(!(in >> kept) && savedFloor(kept) == savedFloor(plan));
    }
    // Grid setup still works, and still refuses a grid that is too small.
    auto reset = l, undone = l;
    for (int id = 8; id < office::maxRooms; ++id) undone.deleteRoom(undone.slotFor(id));
    CHECK(undone.setGrid(4, 2) && undone.count == 8 && keptPlaces(plan, undone));  // The same rows as before the floor grew.
    CHECK(!reset.setGrid(4, 2) && reset.setGrid(6, 5) && reset.slotCount() == 30 && !reset.grownPast(29) && sound(reset));

    // Every width, grown from every room until it is full: nothing existing moves, and each office is as near as it can be.
    for (int columns = 1; columns <= office::maxColumns; ++columns) for (bool fixed : {false, true}) {
        office::Layout f(columns, 8);
        if (fixed) CHECK(f.setGrid(columns, 7 / columns + 1));
        for (int i = 0, added = 0; f.count < office::maxRooms && added >= 0; ++i) {
            const auto was = f;
            added = -1;
            f.addBeside(i * 5 % f.count, RoomType::Office, &added);
            CHECK(added >= 0 && keptPlaces(was, f) && sound(f) && f.columns <= office::maxColumns && f.slotCount() <= 36 && floorSteps(f, i * 5 % was.count, added) < 8);
        }
        const auto was = savedFloor(f);
        CHECK(!f.addBeside(0, RoomType::Office) && savedFloor(f) == was);
    }
}

static void hallPlants() {
    auto at = [](const office::Layout& l) { std::string all; for (auto p : l.hallPlants()) all += std::to_string(int(p.x)) + "," + std::to_string(int(p.y)) + " "; return all; };
    auto l = sampleFloor();
    CHECK(at(l) == "" && l.mainHall().x == 24 && l.mainHall().y == 230);
    CHECK(l.placeOffice("X:\\Demo", "ada", 2, 100) == office::Placing::Changed);  // Ada's office and the lounge, above Engineering.
    CHECK(at(l) == "569,18 " && l.mainHall().y == 476);  // Only beside Ada's: the lounge is in the last column.
    CHECK(l.addBeside(1, office::RoomType::Office) && at(l) == "569,18 1165,18 1165,664 ");
    // The floor grew left: the name stays beside the customer's own rooms.
    office::Layout left(1, 6);
    CHECK(left.setGrid(1, 6));
    for (int id : {0, 0}) left.addBeside(id, office::RoomType::Office);
    CHECK(left.columns == 3 && left.mainHall().x == 322 && left.mainHall().y == 230);
}

static void roomSigns() {
    const std::string app = "X:\\Demo";
    auto l = sampleFloor();
    const std::vector<OfficeRecord> records{{"erlang", app, "Engineering", 100, "Erlang"}, {"ada", app, "Erlang's office", 100, "Ada"}};
    CHECK(office::roomName(l, 2, {}) == "ENGINEERING" && office::roomName(l, 6, {}) == "ROOM 7 \xC2\xB7 Workshop");
    for (const auto& [name, id] : {std::pair{"Engineering", 2}, {"project management", 0}, {"Room 8", 7}, {"room 7 \xC2\xB7 workshop", 6}, {"Room", -1}, {"Room 9", -1}, {"Erlang's office", -1}, {"", -1}})
        CHECK(office::roomNamed(l, name, records) == id);
    // In order, so one new office can be beside another.
    using office::Placing;
    const std::vector<Placing> twoPlaced{Placing::Changed, Placing::Changed}, twoUsed{Placing::Unchanged, Placing::Unchanged}, noRoom{Placing::NoSuchRoom}, full{Placing::FloorFull};
    CHECK(office::placeOffices(l, records) == twoPlaced && l.count == 11 && office::placeOffices(l, records) == twoUsed && l.count == 11);
    CHECK(office::placeOffices(l, {{"ben", app, "Nowhere", 100, "Ben"}}) == noRoom);
    office::Layout packed(6, office::maxRooms);
    CHECK(office::placeOffices(packed, {records[0]}) == full && packed.count == 30);
    const int erlang = l.officeFor(app, "erlang"), ada = l.officeFor(app, "ada");
    CHECK(office::roomName(l, erlang, records) == "ERLANG'S OFFICE" && office::roomName(l, ada, records) == "ADA'S OFFICE" && floorSteps(l, erlang, ada) == 1);
    CHECK(office::floorSign(l, erlang, records) == "Office" && office::floorSign(l, ada, records) == "Office");
    CHECK(office::floorSign(l, erlang, {}) == "Office" && office::floorSign(l, 2, records) == "ENGINEERING");
    CHECK(office::roomNamed(l, "Erlang's Office", records) == erlang);
    CHECK(office::roomNamed(l, "Ada's Office", records) == ada);
    // The record is gone, the customer changes the room's type, or Erlang moves out: the plain name.
    CHECK(office::roomName(l, erlang, {}) == "ROOM " + std::to_string(erlang + 1) + " \xC2\xB7 Office");
    auto changed = l;
    CHECK(changed.setRoomType(erlang, office::RoomType::Workshop) && office::roomName(changed, erlang, records) == "ROOM 9 \xC2\xB7 Workshop");
    CHECK(changed.setRoomType(erlang, office::RoomType::Unassigned) && office::roomName(changed, erlang, records) == "ROOM 9");
    changed = l;
    CHECK(changed.assignOffice(app, "erlang", 2) && office::roomName(changed, erlang, records) == "ROOM 9 \xC2\xB7 Office" && office::roomName(changed, 2, records) == "ENGINEERING");
}

// Every kind of room once: the six named rooms, then one of each type. The room asked for is in the first row, or the last.
static office::Layout roomOfEachKind(int id, bool down) {
    office::Layout l(6, 11);
    CHECK(l.setGrid(6, 3));
    for (int t = 0; t < 5; ++t) l.setRoomType(office::roleRooms + t, office::RoomType(t));
    if (l.opensDown(l.slotFor(id)) != down) CHECK(l.moveRoom(l.slotFor(id), down ? 0 : 17));
    return l;
}

static void furnitureOutlines() {
    using B = office::Block;
    using C = office::Chair;
    const B plant{213, 160, 234, 184};
    const std::vector<B> sofas{{6, 38, 39, 182}, {203, 38, 236, 182}, {87, 97, 156, 124}};
    // The four ends first, then two pairs who face each other.
    const std::vector<C> sofaSeats{{28, 56, 34, 0}, {213, 56, -34, 0}, {28, 161, 34, 0}, {213, 161, -34, 0}, {28, 91, 34, 0}, {213, 91, -34, 0}, {28, 126, 34, 0}, {213, 126, -34, 0}};
    const struct { int id; std::vector<B> blocks; std::vector<C> chairs; } down[] = {
        {0, {{43, 61, 141, 105}, {80, 106, 102, 128}, {162, 54, 213, 80}, {168, 9, 228, 53}, plant}, {{91, 117, 0, 34}}},
        {1, {{28, 61, 126, 105}, {65, 106, 87, 128}, {140, 61, 238, 105}, {177, 106, 199, 128}, plant}, {{76, 117, 0, 34}, {188, 117, 0, 34}}},
        {2, {{19, 61, 117, 105}, {56, 106, 78, 128}, {129, 61, 227, 105}, {166, 106, 188, 128}, plant}, {{67, 117, 0, 34}, {177, 117, 0, 34}}},
        {3, {{28, 63, 126, 107}, {65, 108, 87, 130}, {162, 64, 213, 90}, plant}, {{76, 119, 0, 34}}},
        {4, {{65, 70, 185, 118}, {77, 49, 167, 137}, {176, 9, 242, 51}, plant}, {{88, 126, 0, 34}, {156, 126, 0, 34}, {122, 126, 0, 34}}},
        {5, {{18, 63, 116, 107}, {55, 108, 77, 130}, {161, 62, 212, 88}, plant}, {{66, 119, 0, 34}}},
        {6, {plant}, {}},
        {7, {{22, 43, 86, 72}, {46, 72, 61, 87}, {155, 43, 219, 72}, {179, 72, 194, 87},
             {22, 109, 86, 138}, {46, 138, 61, 153}, {155, 109, 219, 138}, {179, 138, 194, 153}},
            {{53, 79, 68, 0}, {186, 79, -65, 0}, {53, 145, 68, 0}, {186, 145, -65, 0}}},
        {8, {{60, 70, 180, 118}, {72, 49, 162, 137}, plant}, {{83, 126, 0, 34}, {151, 126, 0, 34}, {117, 126, 0, 34}}},
        {9, {{39, 40, 206, 116}, {110, 116, 132, 138}, plant}, {{121, 127, 0, 34}}},
        {10, sofas, sofaSeats}};
    for (const auto& want : down) for (bool opensDown : {true, false}) {
        const auto l = roomOfEachKind(want.id, opensDown);
        const auto got = office::furniture(l, l.slotFor(want.id));
        auto blocks = want.blocks;
        auto chairs = want.chairs;
        // Where the door faces up, what stands on the floor is a mirror image 32 units lower. The plant, the wall and the lounge stay.
        if (!opensDown && want.id != 10) {
            for (auto& b : blocks) if (b != plant && b.t != 9) b = {b.l, 222 - b.b, b.r, 222 - b.t};
            for (auto& c : chairs) c = {c.x, 222 - c.y, c.dx, -c.dy};
        }
        CHECK(got.blocks == blocks && got.chairs == chairs);
        if (want.id == 7) {
            const int slot = l.slotFor(7);
            const auto r = l.room(slot);
            const office::Point hall{r.x + office::roomWidth / 2, l.hallY(slot)};
            auto assigned = office::seats(l, slot);
            CHECK(assigned.size() >= 4);
            for (size_t i = 0; i < chairs.size(); ++i) {
                const office::Point chair{r.x + chairs[i].x, r.y + chairs[i].y};
                CHECK(assigned.size() > i && assigned[i].x == chair.x && assigned[i].y == chair.y);
                const auto path = office::walkingPath(l, hall, {}, slot, chair);
                CHECK(!path.empty() && path.back().x == chair.x && path.back().y == chair.y);
            }
        }
        for (const auto& b : got.blocks) CHECK(b.l >= 6 && b.t >= 6 && b.b <= office::roomHeight - 6);
        for (const auto& i : office::roomItems(l, l.slotFor(want.id)))
            CHECK(i.flipped == (!opensDown && want.id != 10 && i.piece != office::Piece::Plant && i.piece != office::Piece::OrgChart && i.piece != office::Piece::WallTv));
    }
    office::Layout empty;
    CHECK(office::furniture(empty, 6).blocks.empty() && office::roomItems(empty, 6).empty());
}

// An agent's icon as it is drawn, in floor units around its middle: the tile, the selected outline and the status dot.
struct IconPart { float l, t, r, b; };
static std::array<IconPart, 3> iconParts(float zoom) {
    const float half = office::iconHalf(zoom) / zoom, px = office::iconShrink(zoom) / zoom;
    return {{{-half, -half, half, half}, {-half - 3 * px, -half - 3 * px, half + 3 * px, half + 3 * px},
             {half - 7.8f * px, -half - 3.8f * px, half + 3.8f * px, -half + 7.8f * px}}};
}
static bool iconTouches(const std::vector<office::Block>& blocks, float x, float y, float zoom) {
    for (const auto& part : iconParts(zoom)) for (const auto& b : blocks)
        if (x + part.r > b.l + .001f && x + part.l < b.r - .001f && y + part.b > b.t + .001f && y + part.t < b.b - .001f) return true;
    return false;
}
static float stepLength(office::Point a, office::Point b) { return std::abs(b.x - a.x) + std::abs(b.y - a.y); }
static float walkLength(office::Point at, const std::vector<office::Point>& path) {
    float sum = 0;
    for (auto p : path) { sum += stepLength(at, p); at = p; }
    return sum;
}

// In every kind of room, from the hall to every seat: no part of the icon touches a wall, even seated, or any furniture before
// the last step to a chair. 11 / 16 is the zoom where an icon covers most floor.
static void seatsAreClear() {
    for (int id = 0; id < office::roleRooms + 5; ++id) for (bool down : {true, false}) {
        const auto l = roomOfEachKind(id, down);
        const int slot = l.slotFor(id), e = down ? 184 : 0, other = 184 - e;
        const auto r = l.room(slot);
        auto items = office::furniture(l, slot);
        if (id == 4 && !down) items.chairs.erase(items.chairs.begin() + 1);  // The wall TV is in the way of that one.
        const std::vector<office::Block> walls{{0, 0, 6, 190}, {236, 0, 242, 190}, {0, other, 242, other + 6}, {0, e, 93, e + 6}, {149, e, 242, e + 6}};
        const auto all = office::seats(l, slot);
        CHECK(all.size() >= (id == 10 ? 8u : 5u) && all.size() >= items.chairs.size());
        for (size_t i = 0; i < all.size(); ++i) {
            for (size_t j = 0; j < i; ++j) CHECK(std::max(std::abs(all[i].x - all[j].x), std::abs(all[i].y - all[j].y)) >= (i < 5 || (id == 10 && i < 8) ? 34 : 18));
            const bool chair = i < items.chairs.size();
            const office::Point door{r.x + 121, l.hallY(slot)};
            const auto path = office::walkingPath(l, door, {}, slot, all[i]);
            CHECK(!path.empty() && path.back().x == all[i].x && path.back().y == all[i].y);
            if (path.empty()) continue;
            if (chair) {  // Desk chairs and sofas come first, with a straight last step from the aisle.
                const auto c = items.chairs[i];
                const auto before = path.size() > 1 ? path[path.size() - 2] : door;
                CHECK(all[i].x == r.x + c.x && all[i].y == r.y + c.y && stepLength(before, all[i]) >= 33);  // The right sofa is a unit nearer.
                CHECK(c.dx ? before.y == all[i].y && (before.x > all[i].x) == (c.dx > 0) : before.x == all[i].x && (before.y > all[i].y) == (c.dy > 0));
            } else CHECK(all[i].y - r.y >= 37 + office::iconReach);
            float left = walkLength(door, path);
            const int seatApproach = chair ? std::abs(items.chairs[i].dx) + std::abs(items.chairs[i].dy) : 0;
            auto otherDesks = items.blocks;
            if (id == 7 && chair) otherDesks.erase(otherDesks.begin() + 2*i, otherDesks.begin() + 2*i + 2);
            auto at = door;
            bool clear = true;
            for (auto next : path) {
                CHECK(at.x == next.x || at.y == next.y);
                const float n = stepLength(at, next);
                for (float d = 0; d <= n; ++d, --left) {
                    const float x = at.x + (n ? (next.x - at.x) * d / n : 0) - r.x, y = at.y + (n ? (next.y - at.y) * d / n : 0) - r.y;
                    for (float zoom : {11 / 16.f, .727f, 1.4f}) {
                        clear &= !iconTouches(walls, x, y, zoom);
                        if (left >= seatApproach) clear &= !iconTouches(items.blocks, x, y, zoom);
                        else if (id == 7) clear &= !iconTouches(otherDesks, x, y, zoom);
                    }
                }
                ++left;
                at = next;
            }
            CHECK(clear);
        }
    }
    const auto l = sampleFloor();
    const auto all = office::seats(l, l.slotFor(2));
    CHECK(office::seatPoint(l, 2, 1).x == all[1].x && office::seatPoint(l, 2, int(all.size())).x == all[0].x);
}

// The floor painted one unit at a time, worked out apart from the router. An agent may stand where its icon fits: 28 clear
// units each way in halls and doorways, which are 56 wide, so only the middle is left; 23 in the room it left or is going to.
struct PaintedFloor {
    const office::Layout& l;
    int w, h, a, b;
    std::vector<int> sum;
    struct Step { int l, t, r, b; };
    std::vector<Step> steps;  // The straight ones to chairs.
    PaintedFloor(const office::Layout& layout, int from, int to) : l(layout), w(int(l.width())), h(int(l.height())), a(from), b(to), sum((w + 1) * (h + 1)) {
        std::vector<char> floor(w * h);
        auto paint = [&](int x0, int y0, int x1, int y1, char on) {
            x0 = std::max(0, x0);
            x1 = std::min(w, x1);
            for (int y = std::max(0, y0); x0 < x1 && y < std::min(h, y1); ++y) std::fill_n(&floor[y * w + x0], x1 - x0, on);
        };
        const auto lit = l.lit();
        for (int slot = 0; slot < l.slotCount(); ++slot) if (lit[slot]) {
            const auto r = l.room(slot);
            paint(std::max(12, int(r.x) - 56), std::max(12, int(r.y) - 56), std::min(w - 12, int(r.x) + 298), std::min(h - 12, int(r.y) + 246), 1);
        }
        for (auto p : l.hallPlants()) paint(int(p.x), int(p.y), int(p.x) + 21, int(p.y) + 24, 0);
        for (int slot = 0; slot < l.slotCount(); ++slot) {
            const auto r = l.room(slot);
            const int x = int(r.x), y = int(r.y);
            paint(x, y, x + 242, y + 190, 0);
            if (slot != a && slot != b) continue;
            paint(x + 6, y + 6, x + 236, y + 184, 1);
            if (l.opensDown(slot)) paint(x + 93, y + 184, x + 149, y + 190, 1);
            else paint(x + 93, y, x + 149, y + 6, 1);
            const auto items = office::furniture(l, slot);
            for (const auto& f : items.blocks) paint(x + f.l, y + f.t, x + f.r, y + f.b, 0);
            for (const auto& c : items.chairs)
                steps.push_back({x + std::min(c.x, c.x + c.dx), y + std::min(c.y, c.y + c.dy), x + std::max(c.x, c.x + c.dx), y + std::max(c.y, c.y + c.dy)});
        }
        for (int y = 0; y < h; ++y) for (int x = 0, row = 0; x < w; ++x) sum[(y + 1) * (w + 1) + x + 1] = (row += floor[y * w + x]) + sum[y * (w + 1) + x + 1];
    }
    bool in(int x, int y, int slot) const {
        if (slot < 0) return false;
        const auto r = l.room(slot);
        return x >= r.x && x <= r.x + 242 && y >= r.y && y <= r.y + 190;
    }
    bool stands(int x, int y) const {
        for (const auto& s : steps) if (x >= s.l && x <= s.r && y >= s.t && y <= s.b) return true;
        for (int slot : {a, b}) if (in(x, y, slot)) {  // Going through the doorway, so in the middle of it.
            const auto r = l.room(slot);
            if ((y < r.y + 29 || y > r.y + 161) && x != r.x + 121) return false;
        }
        const int reach = in(x, y, a) || in(x, y, b) ? 23 : 28, x0 = x - reach, y0 = y - reach, x1 = x + reach, y1 = y + reach;
        if (x0 < 0 || y0 < 0 || x1 > w || y1 > h) return false;
        return sum[y1 * (w + 1) + x1] - sum[y0 * (w + 1) + x1] - sum[y1 * (w + 1) + x0] + sum[y0 * (w + 1) + x0] == 4 * reach * reach;
    }
    bool stands(office::Point p) const {
        return stands(int(std::floor(p.x)), int(std::floor(p.y))) && stands(int(std::ceil(p.x)), int(std::ceil(p.y)));
    }
    bool walks(office::Point at, const std::vector<office::Point>& path) const {
        for (const auto next : path) {
            if (next.x != at.x && next.y != at.y) return false;
            const int n = 1 + int(stepLength(at, next));
            for (int i = 0; i <= n; ++i) if (!stands({at.x + (next.x - at.x) * i / n, at.y + (next.y - at.y) * i / n})) return false;
            at = next;
        }
        return true;
    }
};

static office::Point wayFrom(office::Point a, office::Point b) { return {float((b.x > a.x) - (b.x < a.x)), float((b.y > a.y) - (b.y < a.y))}; }
static int turned(office::Point from, office::Point to) {  // Both are ways. Turning back is only right when it is shorter.
    const float dot = from.x * to.x + from.y * to.y;
    return (!from.x && !from.y) || dot > 0 ? 0 : dot < 0 ? 1000 : 1;
}
static int turnsOf(office::Point at, office::Point heading, const std::vector<office::Point>& path) {
    int turns = 0;
    for (auto next : path) {
        const auto way = wayFrom(at, next);
        if (!way.x && !way.y) continue;
        turns += turned(heading, way);
        heading = way;
        at = next;
    }
    return turns;
}
// The shortest walk and its fewest turns, by flooding the painted floor one unit at a time.
static std::pair<int, int> flooded(const PaintedFloor& floor, office::Point start, office::Point heading, office::Point goal) {
    const int w = floor.w, h = floor.h, first = int(start.y) * w + int(start.x), last = int(goal.y) * w + int(goal.x);
    static constexpr int dx[] = {1, -1, 0, 0}, dy[] = {0, 0, 1, -1};
    constexpr int never = 1 << 20;
    if (first == last) return {0, 0};
    static std::vector<int> length;
    static std::vector<std::array<int, 4>> turns;
    if (int(length.size()) < w * h) { length.resize(w * h, -1); turns.resize(w * h, {never, never, never, never}); }
    std::vector<int> order{first};
    length[first] = 0;
    for (size_t i = 0; i < order.size(); ++i) {
        const int at = order[i];
        if (length[last] >= 0 && length[at] >= length[last]) break;
        for (int d = 0; d < 4; ++d) {
            const int x = at % w + dx[d], y = at / w + dy[d], to = y * w + x;
            if (x < 0 || y < 0 || x >= w || y >= h || (length[to] >= 0 && length[to] != length[at] + 1) || !floor.stands(x, y)) continue;
            if (length[to] < 0) { length[to] = length[at] + 1; order.push_back(to); }
            if (at == first) turns[to][d] = turned(heading, {float(dx[d]), float(dy[d])});
            else for (int e = 0; e < 4; ++e) turns[to][d] = std::min(turns[to][d], turns[at][e] + (e != d));
        }
    }
    const std::pair<int, int> found{length[last], *std::min_element(turns[last].begin(), turns[last].end())};
    for (int at : order) { length[at] = -1; turns[at] = {never, never, never, never}; }
    return found;
}

static std::vector<int> roomSlots(const office::Layout& l) {
    std::vector<int> slots;
    for (int id = 0; id < office::maxRooms; ++id) if (l.slotFor(id) >= 0) slots.push_back(l.slotFor(id));
    return slots;
}
// Grown in every direction, then with rooms moved to far cells and others deleted.
static office::Layout unevenFloor(unsigned seed) {
    std::mt19937 random(seed);
    auto l = sampleFloor();
    for (int i = 0; i < 12; ++i) l.addBeside(l.roomAt(roomSlots(l)[random() % l.count]), office::RoomType(1 + random() % 4));
    for (int i = 0; i < 5; ++i) l.moveRoom(roomSlots(l)[random() % l.count], random() % l.slotCount());
    for (int i = 0; i < 8; ++i) l.deleteRoom(roomSlots(l)[random() % l.count]);
    CHECK(sound(l));
    return l;
}
static std::vector<office::Layout> floorsToWalk() {
    std::vector<office::Layout> floors{sampleFloor(), unevenFloor(1), unevenFloor(2), {1, 6}, {8, 8}, {2, 7}, {3, 6}};
    CHECK(floors[4].setGrid(8, 1));
    auto island = sampleFloor();  // A row of offices above the floor, all deleted but the last.
    int newest = 2;
    for (int i = 0; i < 6; ++i) island.addBeside(newest, office::RoomType::Lounge, &newest);
    for (int id = 8; id < newest; ++id) island.deleteRoom(island.slotFor(id));
    floors.push_back(island);
    // Two rooms the floor grew up to, with dark cells between them: there is no hall there, so the way is round.
    std::istringstream apart("4 8\nv6 0 5 0\n12 13 14 15 16 17 0 3 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1\n"
                             "0 0 0 0 0 0 1 1 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0\n0\n4 2 0 3 0\n");
    office::Layout gap;
    CHECK(bool(apart >> gap));
    const auto round = office::walkingPath(gap, office::seats(gap, 0)[0], {}, 3, office::seats(gap, 3)[0]);
    CHECK(std::any_of(round.begin(), round.end(), [](auto p) { return p.y == 722; }));
    floors.push_back(gap);
    for (auto [columns, rows] : {std::pair{8, 4}, {6, 5}}) {  // All 30 rooms.
        office::Layout full(columns, 30);
        CHECK(full.setGrid(columns, rows));
        for (int id = office::roleRooms; id < 30; ++id) full.setRoomType(id, office::RoomType(id % 5));
        floors.push_back(full);
    }
    return floors;
}

// Every walk is as short as the flood's, with no more turns, and stays where an icon fits. So is one that changes its mind on the way.
static int walksAreShortest(const std::vector<office::Layout>& floors, int each) {
    std::mt19937 random(11);
    int back = 0;
    for (const auto& l : floors) {
        const auto slots = roomSlots(l);
        auto anyRoom = [&] { return slots[random() % slots.size()]; };
        auto anySeat = [&](int slot) { const auto all = office::seats(l, slot); return all[random() % all.size()]; };
        for (int i = 0; i < each; ++i) {
            const int a = anyRoom(), b = anyRoom(), c = anyRoom();
            const auto start = anySeat(a), goal = anySeat(b), other = anySeat(c);
            const auto path = office::walkingPath(l, start, {}, b, goal), again = office::walkingPath(l, start, {}, b, goal);
            const PaintedFloor floor(l, a, b);
            CHECK(!path.empty() && floor.walks(start, path) && std::pair(int(walkLength(start, path)), turnsOf(start, {}, path)) == flooded(floor, start, {}, goal));
            CHECK(std::equal(path.begin(), path.end(), again.begin(), again.end(), [](auto p, auto q) { return p.x == q.x && p.y == q.y; }));
            // Part of the way along, it is sent somewhere else.
            int left = random() % (1 + int(walkLength(start, path)));
            office::Point at = start, heading{0, 0};
            for (auto next : path) {
                const auto way = wayFrom(at, next);
                const int go = std::min(left, int(stepLength(at, next)));
                if (go) heading = way;
                at = {at.x + way.x * go, at.y + way.y * go};
                if (!(left -= go)) break;
            }
            const auto rest = office::walkingPath(l, at, heading, c, other);
            const PaintedFloor now(l, office::slotUnder(l, at), c);
            CHECK((!rest.empty() || (at.x == other.x && at.y == other.y)) && now.walks(at, rest));
            CHECK(std::pair(int(walkLength(at, rest)), turnsOf(at, heading, rest)) == flooded(now, at, heading, other));
            back += !rest.empty() && turned(heading, wayFrom(at, rest[0])) == 1000;
        }
    }
    return back;
}

// From every room to every other, on floors with rooms added, moved and deleted.
static void roomsAreReachable() {
    auto floors = floorsToWalk();
    for (unsigned seed = 3; seed < 12; ++seed) floors.push_back(unevenFloor(seed));
    for (const auto& l : floors) {
        const auto slots = roomSlots(l);
        for (size_t i = 0; i < slots.size(); ++i) {
            const int to = slots[(i + 1) % slots.size()];  // Around them all, so each can reach every other.
            const auto goal = office::seats(l, to)[0];
            CHECK(!office::walkingPath(l, office::seats(l, slots[i])[0], {}, to, goal).empty());
        }
    }
}

// Frame by frame, with seats that change at any moment and a floor that grows under the agent's feet. It never jumps.
static void walksFollowChanges() {
    std::mt19937 random(3);
    auto l = sampleFloor();
    int grew = 0, arrived = 0;
    auto goal = office::seats(l, 0)[0];
    office::Walker walk{goal, goal};
    for (int change = 0; change < 80; ++change) {
        if (change % 16 == 15) {
            const auto before = l.room(l.slotFor(0));
            grew += l.addBeside(random() % 6, office::RoomType::Office);
            const auto after = l.room(l.slotFor(0));
            walk.position = {walk.position.x + after.x - before.x, walk.position.y + after.y - before.y};
            walk.goal = {-1, -1};
        }
        const auto slots = roomSlots(l);
        const int slot = slots[random() % slots.size()];
        const auto all = office::seats(l, slot);
        goal = all[random() % all.size()];
        const PaintedFloor floor(l, office::slotUnder(l, walk.position), slot);
        bool fine = true, moving = true;
        for (int frame = random() % 500; frame >= 0 && moving; --frame) {
            const auto was = walk.position;
            moving = office::advanceWalker(walk, l, slot, goal, 4.48f);  // 16 ms.
            fine &= stepLength(was, walk.position) <= 4.48f + .1f && floor.stands({std::round(walk.position.x * 64) / 64, std::round(walk.position.y * 64) / 64});
        }
        CHECK(fine && (moving || (walk.position.x == goal.x && walk.position.y == goal.y && !office::advanceWalker(walk, l, slot, goal, 4.48f))));
        arrived += !moving;
    }
    CHECK(grew == 5 && arrived > 10 && arrived < 70);
    // A seat nobody can walk to: it is put there.
    CHECK(!office::advanceWalker(walk, l, 0, {1, 1}, 4.48f) && walk.position.x == 1 && walk.position.y == 1);
}

// One made-up app. Times are in seconds.
struct LoungeApp {
    Snapshot s;
    office::IdleSince idle;
    int64_t now = 1000000000;
    LoungeApp() {
        s.primary = "X:\\Demo";
        s.projects.resize(2);
        s.projects[0].path = s.primary;
        s.projects[1].path = "X:\\Other";
        s.projects[1].roster.push_back({"X:\\Other", "claude", "general-purpose", ""});
        for (auto role : {"designer", "programmer", "student", "project-lead"}) s.projects[0].roster.push_back({s.primary, "claude", role, ""});
    }
    Session& add(const std::string& id, const std::string& role, const std::string& state, int ago, const std::string& parentSession = "") {
        Session x;
        x.id = id; x.role = x.name = role; x.workspace = s.primary; x.state = state; x.active = state == "working"; x.time = now - ago * 1000; x.parentSession = parentSession;
        s.sessions.push_back(x);
        return s.sessions.back();
    }
    std::string resting(int later = 0, bool connected = true) {  // "designer student "
        now += later * 1000;
        s.updated = connected ? now : now - 60000;
        office::trackIdle(idle, s);
        const View v = buildView(s, s.primary, now);
        std::string out;
        for (const auto& r : office::residents(s, v, sampleFloor(), idle, now)) if (r.rests) out += r.id + " ";
        return out;
    }
};

static void loungeRule() {
    LoungeApp app;
    app.add("d", "designer", "finished", 180, "L");
    app.add("p", "programmer", "working", 180, "L");        // Quiet, but not finished.
    app.add("s", "student", "stopped", 60, "L");            // A minute ago.
    app.add("h", "general-purpose", "finished", 900, "L");  // Its agent file is in another app.
    app.add("L", "Project lead", "finished", 900, "L");     // Its programmer is still running.
    CHECK(app.resting() == "designer ");
    CHECK(app.resting(59) == "designer " && app.resting(1) == "designer student ");
    // No record for 15 minutes, so the watcher stops calling it working. It only went quiet: it stays.
    app.s.sessions[1].active = false;
    app.s.sessions[1].state = "";
    CHECK(app.resting(900) == "designer project lead student ");
    app.s.sessions[1].state = "finished";
    CHECK(app.resting() == "designer programmer project lead student ");

    // A message moves nobody, even one that shows as Collaborating.
    for (auto& x : app.s.sessions) x.time = app.now;
    app.s.events.push_back({app.now, "d", "s", "Hello"});
    CHECK(app.resting(1) == "designer programmer project lead student ");
    CHECK(buildView(app.s, app.s.primary, app.now).agents[0].status == "Collaborating");
    // A question, work, then two minutes from the new finish.
    app.s.sessions[0].request.text = "May I?";
    CHECK(app.resting(300) == "programmer project lead student ");
    app.s.sessions[0].request.text = "";
    app.s.sessions[0].active = true;
    app.s.sessions[0].state = "working";
    CHECK(app.resting(300) == "programmer student ");  // Its lead has a helper again.
    app.s.sessions[0].active = false;
    app.s.sessions[0].state = "finished";
    app.s.sessions[0].time = app.now;
    CHECK(app.resting(119) == "programmer project lead student " && app.resting(1) == "designer programmer project lead student ");

    // The newest session decides, and none may be running. Codex helpers name their parent.
    LoungeApp two;
    two.add("old", "designer", "finished", 900);
    two.add("new", "designer", "", 600);
    two.add("done", "programmer", "finished", 600);
    two.add("open", "programmer", "working", 900);
    two.add("lead", "student", "finished", 900);
    two.add("helper", "github", "working", 1).parent = "lead";
    CHECK(two.resting() == "");
    two.s.sessions[1].time -= 600000;
    two.s.sessions[3].active = false;
    two.s.sessions[5].active = false;
    CHECK(two.resting() == "designer programmer student ");
    // Another app's agents, and one with no file there.
    two.s.sessions[0].workspace = two.s.sessions[1].workspace = "X:\\Other";
    CHECK(two.resting() == "programmer student ");

    // One icon for each agent file, however its name is spelled.
    LoungeApp twins;
    twins.add("a", "Project lead", "finished", 300);
    twins.add("b", "project-lead", "finished", 600);
    CHECK(twins.resting() == "project-lead ");
    twins.s.sessions[1].active = true;
    CHECK(twins.resting() == "");

    // Half a minute's work and a minute's pause, for an hour: it never leaves its office. A five minute pause: there and back once.
    for (auto [work, pause, moves] : {std::tuple{30, 60, 0}, {3300, 300, 1}}) {
        LoungeApp busy;
        auto& x = busy.add("d", "designer", "working", 0);
        int count = 0;
        bool was = false;
        for (int t = 0; t < 3600; t += 2) {
            x.active = t % (work + pause) < work;
            x.state = x.active ? "working" : "finished";
            if (x.active) x.time = busy.now;
            const bool rests = busy.resting(2) != "";
            count += rests != was;
            was = rests;
        }
        CHECK(count == moves);
    }

    // Where each works: the office the customer or the Project Manager gave it, or its usual room. Sessions are found by name.
    LoungeApp named;
    named.add("d", "designer", "working", 1).task = "Lounge session: shift plan";
    named.add("p", "programmer", "finished", 900).task = "Lounge session: shift plan";
    auto plan = sampleFloor();
    CHECK(plan.assignOffice(named.s.primary, "designer", 7));
    const View v = buildView(named.s, named.s.primary, named.now);
    for (const auto& r : office::residents(named.s, v, plan, {}, named.now))
        CHECK(r.home == (r.id == "designer" ? 7 : 2) && r.session == (r.id == "designer") && !r.rests);
}

static void loungeSeats() {
    office::Layout l(3, 7);
    CHECK(l.setRoomType(6, office::RoomType::Lounge));
    std::map<std::string, office::Seat> kept;
    std::vector<office::Resident> people;
    auto seat = [&](bool fresh = true) {
        office::seatAgents(kept, people, l, fresh);
        std::set<std::pair<int, int>> places;
        for (const auto& [id, at] : kept) places.insert({at.room, at.index});
        CHECK(kept.size() == people.size() && places.size() == people.size());  // Nobody shares a seat.
    };
    auto in = [&](int room) {  // "a0 b1 ": who is where in a room, in seat order.
        std::map<int, std::string> seated;
        for (const auto& [id, at] : kept) if (at.room == room) seated[at.index] = id;
        std::string out;
        for (const auto& [index, id] : seated) out += id + std::to_string(index) + " ";
        return out;
    };
    auto set = [&](const std::string& id) -> office::Resident& { return *std::find_if(people.begin(), people.end(), [&](auto& p) { return p.id == id; }); };

    // The four ends first. Seats are kept when others come and go.
    for (auto id : {"a", "b", "c"}) people.push_back({id, 2, true, false, 100});
    seat();
    CHECK(in(6) == "a0 b1 c2 " && in(2) == "");
    people.push_back({"0", 2, true, false, 50});
    set("a").rests = false;
    seat();
    CHECK(in(6) == "00 b1 c2 " && in(2) == "a0 ");  // Back at its desk.
    // Full: the latest to finish takes the seat of whoever has been idle longest. The others keep theirs.
    people.clear();
    for (int i = 0; i < 8; ++i) people.push_back({std::string(1, char('a' + i)), i % 6, true, false, 100 + i * 10});
    kept.clear();
    seat();
    CHECK(in(6) == "h0 g1 f2 e3 d4 c5 b6 a7 ");
    people.push_back({"new", 5, true, false, 500});
    seat();
    CHECK(in(6) == "h0 g1 f2 e3 d4 c5 b6 new7 " && kept["a"] == (office::Seat{0, 0}));
    seat();
    CHECK(in(6) == "h0 g1 f2 e3 d4 c5 b6 new7 ");
    people.push_back({"older", 5, true, false, 1});  // It has been idle longest, so it stays where it is.
    seat();
    CHECK(in(6) == "h0 g1 f2 e3 d4 c5 b6 new7 " && kept["older"].room == 5);
    set("e").rests = false;  // A seat comes free: the next one in gets it.
    seat();
    CHECK(in(6) == "h0 g1 f2 a3 d4 c5 b6 new7 " && kept["e"].room == 4);
    // Disconnected: nobody moves, whatever the old information says. Someone new is at home.
    set("h").rests = false;
    set("g").session = true;
    people.push_back({"late", 5, true, false, 900});
    const auto before = kept;
    seat(false);
    for (const auto& [id, at] : before) CHECK(kept[id] == at);
    CHECK(kept["late"].room == 5);
    set("g").session = false;
    seat();
    CHECK(in(6) == "late0 g1 f2 a3 d4 c5 b6 new7 ");
    // A second lounge takes the rest. With none, all go home; even disconnected, nobody sits in a deleted room.
    CHECK(l.addRoom() && l.setRoomType(7, office::RoomType::Lounge));
    seat();
    CHECK(in(6) == "late0 g1 f2 a3 d4 c5 b6 new7 " && in(7) == "older0 ");
    CHECK(l.deleteRoom(l.slotFor(7)));
    seat(false);
    CHECK(in(7) == "" && kept["older"].room == 5);
    CHECK(l.setRoomType(6, office::RoomType::Office));
    seat();
    CHECK(in(6) == "");
    // At home, whoever is working gets the desk chair, and keeps it.
    kept.clear();
    people = {{"a", 2, false, false, 100}, {"b", 2}};
    seat();
    CHECK(in(2) == "b0 a1 ");
    people.push_back({"0", 2});
    seat();
    CHECK(in(2) == "b0 a1 02 ");
}

static void loungeSessions() {
    office::Layout l(3, 7);
    CHECK(l.setRoomType(6, office::RoomType::Lounge));
    std::map<std::string, office::Seat> kept;
    std::vector<office::Resident> people;
    for (int i = 0; i < 8; ++i) people.push_back({std::string(1, char('a' + i)), 0, true, false, 100 + i});
    office::seatAgents(kept, people, l, true);
    CHECK(kept["a"].index == 7 && kept["d"].index == 4 && kept["c"].index == 5);
    // Two agents in a session, in the middle, face to face. Idle agents there move to a free seat; the longest idle goes home.
    people.push_back({"x", 1, false, true});
    people.push_back({"y", 2, false, true});
    people[1] = {"b", 0, true, false, 100};  // As long idle as a, and after it by name.
    office::seatAgents(kept, people, l, true);
    CHECK(kept["x"] == (office::Seat{6, 4, true}) && kept["y"] == (office::Seat{6, 5, true}));
    std::set<int> free;
    for (auto id : {"c", "d", "e", "f", "g", "h"}) { CHECK(kept[id].room == 6 && !kept[id].session); free.insert(kept[id].index); }
    CHECK(free == std::set<int>({0, 1, 2, 3, 6, 7}) && kept["a"].room == 0 && kept["b"].room == 0 && kept["h"].index == 0);
    // Another joins, and one leaves: the rest stay.
    people.push_back({"0", 2, false, true});
    office::seatAgents(kept, people, l, true);
    CHECK(kept["x"].index == 4 && kept["y"].index == 5 && kept["0"] == (office::Seat{6, 6, true}));
    std::erase_if(people, [](auto& p) { return p.id == "x"; });
    office::seatAgents(kept, people, l, true);
    CHECK(kept["y"].index == 5 && kept["0"].index == 6);
    // Over: its agents go back to their offices.
    for (auto& p : people) p.session = false;
    office::seatAgents(kept, people, l, true);
    CHECK(kept["y"].room == 2 && kept["0"].room == 2 && !kept["y"].session);
    // One who was idle at an end seat moves to the middle.
    kept.clear();
    people = {{"a", 0, true, false, 100}, {"b", 1}};
    office::seatAgents(kept, people, l, true);
    CHECK(kept["a"] == (office::Seat{6, 0}));
    people = {{"a", 0, false, true}, {"b", 1, false, true}};
    office::seatAgents(kept, people, l, true);
    CHECK(kept["a"] == (office::Seat{6, 4, true}) && kept["b"] == (office::Seat{6, 5, true}));
    // No lounge: the Meeting Room.
    CHECK(l.setRoomType(6, office::RoomType::Office));
    office::seatAgents(kept, people, l, true);
    CHECK(kept["a"] == (office::Seat{4, 0}) && kept["b"] == (office::Seat{4, 1}));
}

// What the lounge says, and where everyone is when the viewer starts.
static void loungeWords() {
    CHECK(office::joined({"Ada"}) == "Ada" && office::joined({"Ada", "Ben"}) == "Ada and Ben" && office::joined({"Ada", "Ben", "Cara"}) == "Ada, Ben and Cara");
    CHECK(office::sessionSign({"Ada", "Ben"}, 22) == "SESSION: ADA AND BEN");
    CHECK(office::sessionSign({"Ada", "Ben", "Cara"}, 26) == "SESSION: ADA, BEN AND CARA");
    CHECK(office::sessionSign({"Ada", "Ben", "Cara"}, 25) == "SESSION: ADA, BEN + 1" && office::sessionSign({"Ada", "Ben", "Cara", "Dev"}, 20) == "SESSION: ADA + 3");
    CHECK(office::sessionSign({"Researcher lead", "Visual designer"}, 22) == "SESSION: 2 AGENTS" && office::sessionSign({"A very long name indeed"}, 22) == "SESSION: 1 AGENT");

    CHECK(office::loungeTip({}, 4, true, 1, true) == "Lounge \xC2\xB7 4 idle agents\nOpen team ideas: 1 \xC2\xB7 click for the idea board");
    CHECK(office::loungeTip({}, 1, true, 0, false) == "Lounge \xC2\xB7 1 idle agent\nNo team ideas yet");
    CHECK(office::loungeTip({}, 0, true, 0, true) == "Lounge \xC2\xB7 nobody here\nNo open team ideas");
    CHECK(office::loungeTip({"Ada", "Ben"}, 2, true, 0, false) == "Lounge session \xC2\xB7 Ada and Ben\n2 idle agents\nNo team ideas yet");
    CHECK(office::loungeTip({"Ada", "Ben"}, 0, true, 0, false) == "Lounge session \xC2\xB7 Ada and Ben\nNo team ideas yet");
    CHECK(office::loungeTip({}, 2, false, 0, false) == "Lounge \xC2\xB7 2 agents\nNo team ideas yet");  // Disconnected: they may be working.

    Agent a;
    a.id = "designer"; a.name = "Designer"; a.person = "Gauss";  // A nickname Codex picked.
    CHECK(office::signName(a) == "Designer");
    a.id = "ada"; a.name = "Programmer Ada"; a.person = "Ada";
    CHECK(office::signName(a) == "Ada");

    // In a session, a message shows nobody as Collaborating.
    LoungeApp app;
    app.add("d", "designer", "working", 1).task = "Lounge session: shift plan";
    app.add("p", "programmer", "working", 1);
    for (auto& x : app.s.sessions) x.handoff = app.now;
    app.s.events.push_back({app.now, "d", "p", "Hello"});
    app.s.updated = app.now;
    const View v = buildView(app.s, app.s.primary, app.now);
    CHECK(v.agents[0].id == "designer" && v.agents[0].status == "Working" && v.agents[0].room == 1);
    CHECK(v.agents[1].status == "Collaborating" && v.agents[1].room == 4);

    // Started while disconnected: everyone is where they were last known to be. Nobody moves after that.
    office::Layout l(3, 7);
    CHECK(l.setRoomType(6, office::RoomType::Lounge));
    std::map<std::string, office::Seat> kept;
    office::seatAgents(kept, {{"a", 0, true, false, 100}, {"b", 1}}, l, false);
    CHECK(kept["a"] == (office::Seat{6, 0}) && kept["b"].room == 1);
    office::seatAgents(kept, {{"a", 0}, {"b", 1, true, false, 100}}, l, false);
    CHECK(kept["a"] == (office::Seat{6, 0}) && kept["b"].room == 1);
}

// The acceptance tests for R13 and R14, but for what they look like: prototypes/living-office/acceptance does that.
static void acceptance() {
    LoungeApp app;
    app.add("a", "ada", "working", 0);
    app.add("b", "ben", "working", 0);
    for (auto role : {"ada", "ben"}) app.s.projects[0].roster.push_back({app.s.primary, "claude", role, ""});
    auto plan = sampleFloor();
    std::map<std::string, office::Seat> seats;
    auto look = [&](int later) {
        app.now += later * 1000;
        app.s.updated = app.now;
        office::trackIdle(app.idle, app.s);
        const View v = buildView(app.s, app.s.primary, app.now);
        office::seatAgents(seats, office::residents(app.s, v, plan, app.idle, app.now), plan, v.fresh);
    };
    auto work = [&](int who, bool on, const std::string& task) {
        auto& x = app.s.sessions[who];
        x.active = on;
        x.state = on ? "working" : "finished";
        x.task = task;
        x.time = app.now;
    };
    auto walks = [&] {  // From Ada's desk to every lounge seat and back, touching nothing.
        const int home = plan.slotFor(8), lounge = plan.slotFor(9);
        const PaintedFloor floor(plan, home, lounge);
        for (int i = 0; i < office::loungeSeats; ++i) {
            const auto desk = office::seatPoint(plan, 8, 0), sofa = office::seatPoint(plan, 9, i);
            for (auto [from, slot, to] : {std::tuple{desk, lounge, sofa}, {sofa, home, desk}}) {
                const auto path = office::walkingPath(plan, from, {}, slot, to);
                CHECK(!path.empty() && floor.walks(from, path) && std::pair(int(walkLength(from, path)), turnsOf(from, {}, path)) == flooded(floor, from, {}, to));
            }
        }
    };
    CHECK(plan.placeOffice(app.s.primary, "ada", 2, 100) == office::Placing::Changed && keptPlaces(sampleFloor(), plan) && plan.roomType(9) == office::RoomType::Lounge);
    look(0);
    CHECK(seats["ada"] == (office::Seat{8, 0}));
    work(0, false, "");
    look(119);
    CHECK(seats["ada"].room == 8);
    look(1);
    CHECK(seats["ada"] == (office::Seat{9, 0}) && !seats["ada"].session && seats["ben"].room != 9);  // Alone, and in no session.
    walks();
    work(0, true, "");
    look(2);
    CHECK(seats["ada"].room == 8);
    // The customer moves the office and restarts. The record is still there.
    CHECK(plan.moveRoom(plan.slotFor(8), 0));
    std::istringstream saved(savedFloor(plan));
    office::Layout restarted;
    CHECK(bool(saved >> restarted) && restarted.placeOffice(app.s.primary, "ada", 2, 100) == office::Placing::Unchanged && restarted.slotFor(8) == 0 && restarted.officeFor(app.s.primary, "ada") == 8);
    walks();
    // R14: together while the session runs, then back to their offices.
    for (int who : {0, 1}) work(who, true, "Lounge session: shift plan");
    look(2);
    CHECK(seats["ada"] == (office::Seat{9, 4, true}) && seats["ben"] == (office::Seat{9, 5, true}));
    for (int who : {0, 1}) work(who, false, "Lounge session: shift plan");
    look(2);
    CHECK(seats["ada"].room == 8 && seats["ben"].room != 9);
}

static bool keeps(office::SavedFloor& floor, const office::Layout& next, bool byCustomer) { return office::saveFloor(floor, next, byCustomer) == office::Saving::Saved; }

// R13 revision 4: each app has its own floor, and an office exists only on the floor of the app whose board records it.
static void separateFloors() {
    namespace fs = std::filesystem;
    const auto folder = fs::temp_directory_path() / ("agenthub-floor-test-" + std::to_string(_getpid()));
    const auto shared = folder / "office-layout.local.txt";
    const std::string hub = "F:\\Maple_Office", sim = "F:\\Sample_Lab";
    fs::create_directories(folder);
    auto put = [](const fs::path& file, const std::string& text) { std::ofstream(file) << text; };
    auto get = [](const fs::path& file) { std::ostringstream text; text << std::ifstream(file).rdbuf(); return text.str(); };
    // Named after the whole path, so two folders with one name don't share a floor. Still *.local.txt, which .gitignore covers.
    CHECK(office::floorFile(shared, hub) == folder / "office-layout.f%3A%5Cmaple_office.local.txt");
    CHECK(office::floorFile(shared, "F:\\a\\b") != office::floorFile(shared, "F:\\a-b"));

    // Ada's office is in Alpha's board and Ben's is in Beta's.
    put(shared, savedFloor(sampleFloor()));
    Snapshot s;
    std::map<std::string, office::SavedFloor> floors;
    for (auto [app, who, agent] : {std::tuple{"F:\\Alpha", "Ada", "ada"}, {"F:\\Beta", "Ben", "ben"}, {"F:\\Gamma", "", ""}}) {
        Project p;
        p.path = app;
        for (auto file : {"ada", "ben"}) p.roster.push_back({app, "claude", file, ""});
        if (*who) {
            p.board.promotions = {{who, "student", app, "Student", "Specialist"}};
            p.board.offices = {{agent, app, "Engineering", 100}};
        }
        s.projects.push_back(p);
        floors[app] = office::readFloor(shared, app);
    }
    for (auto& p : s.projects) {
        const auto records = promotedOffices(s, p.board, p.path, p.board.problems);
        auto next = floors[p.path].plan;
        CHECK(records.size() == p.board.offices.size() && p.board.problems.empty());
        if (!records.empty()) CHECK(office::placeOffices(next, records) == std::vector{office::Placing::Changed} && keeps(floors[p.path], next, false));
    }
    auto names = [](const office::Layout& l, const std::vector<OfficeRecord>& records) {
        std::string all;
        for (int id = office::roleRooms; id < office::maxRooms; ++id) if (l.slotFor(id) >= 0) all += office::roomName(l, id, records) + "|";
        return all;
    };
    const auto alpha = office::readFloor(shared, "F:\\Alpha"), beta = office::readFloor(shared, "F:\\Beta"), gamma = office::readFloor(shared, "F:\\Gamma");
    const std::string before = "ROOM 7 \xC2\xB7 Workshop|ROOM 8 \xC2\xB7 Meeting room|", lounge = "|ROOM 10 \xC2\xB7 Lounge|";
    const std::vector<OfficeRecord> adas{{"ada", "F:\\Alpha", "", 100, "Ada"}}, bens{{"ben", "F:\\Beta", "", 100, "Ben"}};
    CHECK(names(alpha.plan, adas) == before + "ADA'S OFFICE" + lounge && alpha.plan.officeFor("F:\\Beta", "ben") < 0);
    CHECK(names(beta.plan, bens) == before + "BEN'S OFFICE" + lounge && beta.plan.officeFor("F:\\Alpha", "ada") < 0);
    CHECK(names(gamma.plan, {}) == before && !fs::exists(gamma.file) && get(shared) == savedFloor(sampleFloor()));

    // A change on one floor is only on that floor, and is there after a restart. A deleted office stays deleted.
    auto alphaNow = alpha;
    auto next = alpha.plan;
    CHECK(next.deleteRoom(next.slotFor(8)) && next.setGrid(6, 3) && next.moveRoom(next.slotFor(1), 17));
    next.palette = 2;
    CHECK(keeps(alphaNow, next, true) && savedFloor(office::readFloor(shared, "F:\\Alpha").plan) == savedFloor(next));
    CHECK(next.placeOffice("F:\\Alpha", "ada", 2, 100) == office::Placing::Unchanged);
    CHECK(savedFloor(office::readFloor(shared, "F:\\Beta").plan) == savedFloor(beta.plan) && savedFloor(office::readFloor(shared, "F:\\Gamma").plan) == savedFloor(gamma.plan));

    // Moving over a floor like the customer's on 2026-12-11: rooms moved by hand, then Erlang's office and its lounge, which grew the floor up a row.
    const std::string saved = "4 10\nv6 0 3 0\n4 7 6 5 10 11 9 8 2 3 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 \n"
        "0 0 0 0 0 0 3 2 1 4 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 \n5\n\"F:\\\\Maple_Office\" \"designer\" 1\n\"F:\\\\Maple_Office\" \"erlang\" 8\n"
        "\"F:\\\\Maple_Office\" \"general-purpose\" 6\n\"F:\\\\Maple_Office\" \"project lead\" 0\n\"F:\\\\Maple_Office\" \"student\" 3\n"
        "4 2 0 1 1\n\"F:\\\\Maple_Office\" \"erlang\" 1796947200000\n";
    put(shared, saved);
    office::Layout was;
    CHECK(bool(std::istringstream(saved) >> was));
    auto own = office::readFloor(shared, hub), other = office::readFloor(shared, sim);
    CHECK(!own.unread && !other.unread && savedFloor(own.plan) == saved);
    CHECK(own.plan.placeOffice(hub, "erlang", 2, 1796947200000) == office::Placing::Unchanged);
    auto sameRooms = [&](const office::Layout& l) {  // All but Erlang's: same cell, type, door and hall.
        bool same = l.slotFor(8) < 0 && l.count == 9 && l.columns == was.columns && l.slotCount() == was.slotCount() && l.palette == was.palette && l.mainHall().y == was.mainHall().y;
        for (int id = 0; id < office::maxRooms; ++id)
            if (id != 8) same &= l.slotFor(id) == was.slotFor(id) && l.roomType(id) == was.roomType(id) && (l.slotFor(id) < 0 || l.opensDown(l.slotFor(id)) == was.opensDown(was.slotFor(id)));
        return same;
    };
    CHECK(sameRooms(other.plan) && other.plan.valid() && other.plan.officeFor(hub, "erlang") < 0 && other.plan.officeFor(hub, "designer") < 0);
    CHECK(keeps(other, other.plan, true) && sameRooms(office::readFloor(shared, sim).plan) && get(shared) == saved);  // Also once it is saved.
    // The first office recorded for the other app goes in without moving a room, and no second lounge comes with it.
    const auto untouched = other.plan;
    CHECK(other.plan.placeOffice(sim, "ada", 2, 100) == office::Placing::Changed && keptPlaces(untouched, other.plan) && lounges(other.plan) == 1 && other.plan.count == 10);
    // An office that another app's own agent also uses, or that the customer made something else, stays. So does a department.
    auto mixed = was;
    CHECK(mixed.assignOffice(sim, "ada", 8) && mixed.forApp(sim).officeFor(sim, "ada") == 8 && mixed.forApp("F:\\Third").slotFor(8) < 0);
    mixed = was;
    CHECK(mixed.setRoomType(8, office::RoomType::Workshop) && mixed.forApp(sim).count == 10);
    mixed = was;
    CHECK(mixed.assignOffice(hub, "erlang", 2) && mixed.forApp(sim).count == 10 && mixed.forApp(sim).slotFor(2) == was.slotFor(2));

    // Every spelling of an app's folder is one floor, one file and one set of assignments, whichever spelling saved them.
    for (const std::string spelling : {"f:\\maple_office", "F:/Maple_Office/", "f:/MAPLE_office"}) {
        auto floor = office::readFloor(shared, spelling);
        CHECK(floor.file == own.file && savedFloor(floor.plan) == saved && floor.plan.officeFor(spelling, "erlang") == 8 && floor.plan.officeFor(spelling, "designer") == 1);
        CHECK(floor.plan.placeOffice(spelling, "erlang", 2, 1796947200000) == office::Placing::Unchanged && floor.plan.moveRoom(4, 7) && keeps(floor, floor.plan, true));
        const auto reopened = office::readFloor(shared, hub);
        CHECK(reopened.plan.count == 10 && reopened.plan.officeFor(hub, "erlang") == 8 && reopened.plan.officeFor(hub, "student") == 3 && reopened.plan.slotFor(0) == 7);
        fs::remove(floor.file);
    }
    // A file with both spellings, from before: the first assignment counts, and a deleted office stays deleted.
    office::Layout both;
    std::istringstream twice("4 10\nv6 0 3 0\n4 7 6 5 10 11 9 8 2 3 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1\n"
        "0 0 0 0 0 0 3 2 1 4 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0\n2\n\"F:\\\\App\" \"designer\" 1\n\"f:\\\\app\" \"designer\" 6\n4 2 0 1 2\n\"F:\\\\App\" \"erlang\" 100\n\"f:\\\\app\" \"erlang\" 200\n");
    CHECK(bool(twice >> both) && both.officeFor("f:/app", "designer") == 1 && both.placeOffice("F:\\App", "erlang", 2, 200) == office::Placing::Unchanged);
    std::istringstream repeated("3 6\nv5 0 0 0\n0 1 2 3 4 5 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1\n"
        "0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0\n2\n\"F:\\\\App\" \"designer\" 1\n\"F:\\\\App\" \"designer\" 2\n");
    CHECK(!(repeated >> both));

    // A floor that can't be read is not written over for a record. The customer's own change keeps a copy of it first.
    const auto file = office::floorFile(shared, sim);
    put(file, "half a fl");
    auto damaged = office::readFloor(shared, sim);
    CHECK(damaged.unread && !keeps(damaged, was, false) && damaged.unread && get(file) == "half a fl");
    auto backup = file;
    backup += ".bak";
    CHECK(office::standInNotice(damaged).starts_with("Stand-in rooms: your saved floor could not be read."));
    CHECK(keeps(damaged, was, true) && !damaged.unread && get(backup) == "half a fl" && get(file) == savedFloor(was) && office::standInNotice(damaged).empty());
    // The next damaged file gets its own copy.
    put(file, "another");
    damaged = office::readFloor(shared, sim);
    auto second = backup;
    second += "2";
    CHECK(keeps(damaged, was, true) && get(backup) == "half a fl" && get(second) == "another");
    // A good floor that another program is holding: stand-in rooms are never saved over it, and it comes back by itself.
    auto hold = [](const fs::path& held) { return CreateFileW(held.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr); };
    HANDLE lock = hold(file);
    auto held = office::readFloor(shared, sim);
    CHECK(held.unread && held.inUse && office::standInNotice(held).starts_with("Stand-in rooms: your saved floor is in use by another program."));
    CHECK(office::saveFloor(held, office::Layout{}, true) == office::Saving::Failed && !office::rereadFloor(held) && held.inUse);
    CloseHandle(lock);
    auto waited = held;
    CHECK(office::rereadFloor(waited) && !waited.unread && savedFloor(waited.plan) == savedFloor(was) && !office::rereadFloor(waited));
    CHECK(office::saveFloor(held, office::Layout{}, true) == office::Saving::Reread && savedFloor(held.plan) == savedFloor(was) && get(file) == savedFloor(was));
    CHECK(get(backup) == "half a fl" && get(second) == "another" && !fs::exists(fs::path(backup) += "3"));
    // The same on the first start, when only the shared floor is there.
    put(shared, saved);
    lock = hold(shared);
    auto first = office::readFloor(shared, "F:\\First");
    CHECK(first.inUse && office::saveFloor(first, office::Layout{}, true) == office::Saving::Failed && !fs::exists(first.file));
    CloseHandle(lock);
    CHECK(office::saveFloor(first, office::Layout{}, true) == office::Saving::Reread && sameRooms(first.plan) && !fs::exists(first.file) && get(shared) == saved);
    // The same for the shared one, which is never written at all.
    put(shared, "half a fl");
    auto lost = office::readFloor(shared, "F:\\New");
    CHECK(lost.unread && !keeps(lost, was, false) && !fs::exists(lost.file) && keeps(lost, was, true) && fs::exists(lost.file) && get(shared) == "half a fl");
    // No floor yet, and a floor that must not be saved.
    auto fresh = office::readFloor(folder / "none.local.txt", sim);
    CHECK(!fresh.unread && savedFloor(fresh.plan) == savedFloor(office::Layout{}));
    fresh.file.clear();
    CHECK(keeps(fresh, was, false) && savedFloor(fresh.plan) == savedFloor(was));
    fs::remove_all(folder);
}

// R25: how wide DirectWrite draws each text the rules below try, in Segoe UI Semibold 10. Recorded by
// prototypes/R25-names-on-the-floor/build-check/tally.cpp, because these tests do not link DirectWrite.
static float tagWidth(const std::string& s) {
    static const std::map<std::string, float> recorded{
        {"E. D. Keeper", 53.755f}, {"E. D. Keepe…", 58.188f}, {"E. D. Keep…", 52.876f}, {"E. D. Kee…", 46.851f}, {"E. D. Ke…", 41.538f},
        {"E. D. K…", 36.343f}, {"E. D.…", 27.485f}, {"E. Document Keeper", 92.041f}, {"E. D…", 25.073f}, {"E.…", 15.723f}, {"Erlang", 28.569f},
        {"Erlan…", 30.679f}, {"Erla…", 24.844f}, {"Erl…", 19.624f}, {"Executive Document Keeper", 126.899f}, {"P. Manager", 50.015f},
        {"P. Manage…", 54.448f}, {"P. Manag…", 49.136f}, {"P. Mana…", 43.110f}, {"P. Man…", 37.891f}, {"P. Ma…", 32.056f}, {"P. M…", 26.836f},
        {"P. Peterkin", 46.543f}, {"P. Peterki…", 48.843f}, {"P. Peterk…", 46.597f}, {"P. Peterson", 49.028f}, {"P. Peterso…", 51.328f},
        {"P. Peters…", 45.356f}, {"P. Peter…", 40.229f}, {"P. Pete…", 37.280f}, {"P. Pet…", 32.026f}, {"P. Pe…", 28.413f}, {"P. P…", 21.997f},
        {"P. Two", 27.964f}, {"P. Tw…", 29.712f}, {"P. T…", 22.314f}, {"P.…", 14.844f}, {"Peirce", 27.061f}, {"Peirc…", 29.883f}, {"Peir…", 24.517f},
        {"Pei…", 21.567f}, {"Programmer", 57.104f}, {"Programmer Peterkin", 96.938f}, {"Programmer Peterson", 99.424f}, {"Programmer Two", 78.359f},
        {"Programme…", 61.538f}, {"Programm…", 56.226f}, {"Program…", 47.368f}, {"Progra…", 38.511f}, {"Progr…", 32.539f}, {"Prog…", 29.590f},
        {"Project Manager", 74.976f}, {"Pro…", 23.564f}, {"Student", 35.391f}, {"Studen…", 39.912f}, {"Stude…", 34.077f}, {"Stud…", 28.765f},
        {"Stu…", 22.739f}, {"V. Designer", 50.796f}, {"V. Designe…", 55.229f}, {"V. Design…", 49.917f}, {"V. Desig…", 44.082f}, {"V. Desi…", 38.057f},
        {"V. Des…", 35.444f}, {"V. De…", 31.133f}, {"V. D…", 25.249f}, {"V.…", 15.898f}, {"Visual Designer", 70.039f}};
    const auto found = recorded.find(s);
    if (found == recorded.end()) { CHECK(!"No width recorded"); std::cout << "  for: " << s << "\n"; return 1000; }
    return found->second;
}

// Worked out apart from the placing: a tag on a badge, its round status mark, another tag, a room's name, MAIN HALL or the floor's edge?
static bool tagsCover(const office::Layout& l, const std::vector<office::Sitter>& who, const std::vector<office::Tag>& tags, float k) {
    const float half = office::iconHalf(k), dot = 5.8f * office::iconShrink(k), in = 2 * office::iconShrink(k), slack = .02f;
    for (size_t i = 0; i < tags.size(); ++i) if (!tags[i].text.empty()) {
        const auto& t = tags[i].box;
        auto on = [&](float x0, float y0, float x1, float y1) { return std::min(t.r, x1) - std::max(t.l, x0) > slack && std::min(t.b, y1) - std::max(t.t, y0) > slack; };
        if (t.l < 0 || t.t < 0 || t.r > l.width() * k + slack || t.b > l.height() * k + slack) return true;
        for (const auto& s : who) {
            const float x = s.seat.x * k, y = s.seat.y * k, dotX = x + half - in, dotY = y - half + in;
            if (on(x - half, y - half, x + half, y + half)) return true;
            if (std::hypot(std::clamp(dotX, t.l, t.r) - dotX, std::clamp(dotY, t.t, t.b) - dotY) < dot - slack) return true;
        }
        for (size_t j = 0; j < i; ++j) if (!tags[j].text.empty() && on(tags[j].box.l, tags[j].box.t, tags[j].box.r, tags[j].box.b)) return true;
        for (int slot = 0; slot < l.slotCount(); ++slot) if (l.roomAt(slot) >= 0) {  // The sign is 13 units in from the sides, and 22 high.
            const auto r = l.room(slot);
            if (on((r.x + 13) * k, (r.y + 15) * k, (r.x + r.w - 13) * k, (r.y + 37) * k)) return true;
        }
        const auto hall = l.mainHall();
        if (on(hall.x * k, (hall.y - 11) * k, (hall.x + 100) * k, (hall.y + 11) * k)) return true;
    }
    return false;
}

// R25's agreed test, but for the first-time user. Both zooms are for a 4 x 3 floor, as the prototype worked them out from the window's size.
static void nameTags() {
    constexpr float wide = .625f, narrow = 500 / 1160.f;  // 1240 x 880 and 860 x 880.
    const std::vector<std::string> names{"Erlang", "Peirce", "Programmer", "Programmer Two", "Executive Document Keeper", "Visual Designer", "Student", "Project Manager"};
    // How many have a tag. At both sizes, no tag may cover anything, and no two may read the same.
    auto shown = [](const office::Layout& l, int slot, const std::vector<office::Sitter>& who, float k) {
        const auto tags = office::placeTags(l, slot, who, k, tagWidth);
        std::set<std::string> texts;
        size_t n = 0;
        for (const auto& t : tags) if (!t.text.empty()) { ++n; texts.insert(t.text); }
        CHECK(tags.size() == who.size() && texts.size() == n && !tagsCover(l, who, tags, k));
        return n;
    };
    // Every order of so many of the eight names.
    auto orders = [&](size_t n, auto use) {
        std::vector<int> pick(names.size());
        std::iota(pick.begin(), pick.end(), 0);
        do {
            use(pick);
            std::reverse(pick.begin() + n, pick.end());  // On to the next choice of the first n.
        } while (std::next_permutation(pick.begin(), pick.end()));
    };
    // Every kind of room, in the corners and the middle of the first and last rows. 4: the Meeting Room, 7: a shared office, 10: a lounge.
    for (int id = 0; id < office::roleRooms + 5; ++id) for (int slot : {0, 2, 5, 12, 14, 17}) {
        auto l = roomOfEachKind(id, slot < 6);
        l.moveRoom(l.slotFor(id), slot);
        CHECK(l.roomAt(slot) == id);
        const auto seats = office::seats(l, slot);
        auto sit = [&](const std::vector<int>& pick, size_t n) {
            std::vector<office::Sitter> who;
            for (size_t i = 0; i < n; ++i) who.push_back({seats[i], names[pick[i]]});
            return who;
        };
        for (size_t n : {1, 2}) orders(n, [&](auto& pick) {
            CHECK(shown(l, slot, sit(pick, n), wide) == n);
            shown(l, slot, sit(pick, n), narrow);
        });
        if (id == 7) orders(4, [&](auto& pick) { CHECK(shown(l, slot, sit(pick, 4), wide) == 4); shown(l, slot, sit(pick, 4), narrow); });
        // Not so in a room added as a Meeting room: facing up, its chairs leave some orders of six only one free place.
        if (id == 4 && (slot == 0 || slot == 17)) orders(6, [&](auto& pick) {
            CHECK(shown(l, slot, sit(pick, 6), wide) >= 3);
            if (pick[0] == 0) shown(l, slot, sit(pick, 6), narrow);
        });
        // In a lounge a tag depends only on its own seat and the names there, so each name in each seat is every order.
        if (id == 10) for (int turn = 0; turn < 8; ++turn) {
            std::vector<int> pick(8);
            for (int i = 0; i < 8; ++i) pick[i] = (i + turn) % 8;
            CHECK(shown(l, slot, sit(pick, 8), wide) == 8);
            shown(l, slot, sit(pick, 8), narrow);
        }
    }

    const auto l = roomOfEachKind(10, true);
    const int lounge = l.slotFor(10), engineering = l.slotFor(2);
    auto at = [&](int slot, const std::vector<std::string>& who) {
        std::vector<office::Sitter> all;
        for (size_t i = 0; i < who.size(); ++i) all.push_back({office::seats(l, slot)[i], who[i]});
        return all;
    };
    // The check above does find a tag on a badge, a mark, another tag, a sign or the edge.
    for (auto [x, y] : {std::pair{0.f, 0.f}, {11.f, -11.f}}) {
        auto who = at(engineering, {"Erlang"});
        const float px = who[0].seat.x * wide + x, py = who[0].seat.y * wide + y;
        CHECK(tagsCover(l, who, {{{px - 1, py - 1, px + 1, py + 1}, "Erlang"}}, wide));
    }
    const auto r = l.room(lounge);
    CHECK(tagsCover(l, {}, {{{100, 300, 120, 312}, "a"}, {{119, 311, 130, 323}, "b"}}, 1) && !tagsCover(l, {}, {{{100, 300, 120, 312}, "a"}, {{120, 300, 130, 312}, "b"}}, 1));
    CHECK(tagsCover(l, {}, {{{r.x + 20, r.y + 30, r.x + 40, r.y + 42}, "a"}}, 1) && tagsCover(l, {}, {{{-1, 300, 20, 312}, "a"}}, 1));

    // The short forms. Two that match are both left out, and so is one with fewer than three letters.
    auto says = [&](int slot, const std::vector<std::string>& who, float k) {
        std::vector<std::string> all;
        for (const auto& t : office::placeTags(l, slot, at(slot, who), k, tagWidth)) all.push_back(t.text);
        return all;
    };
    using Texts = std::vector<std::string>;
    CHECK(says(engineering, {"Programmer", "Programmer Two"}, wide) == (Texts{"Programmer", "P. Two"}));
    CHECK(says(lounge, {"Executive Document Keeper", "Programmer"}, wide) == (Texts{"E. D. K\xE2\x80\xA6", "Progr\xE2\x80\xA6"}));
    CHECK(says(lounge, {"Programmer Peterson", "Erlang", "Programmer Peterkin"}, wide) == (Texts{"", "Erlang", ""}));
    CHECK(says(lounge, {"Programmer Peterson", "Erlang"}, wide)[0] == "P. Pete\xE2\x80\xA6");
    CHECK(says(lounge, {"Project Manager", "Erlang"}, narrow) == (Texts{"", "Erl\xE2\x80\xA6"}));
    auto perLetter = [](const std::string& s) { return float(s.size()); };  // A letter beyond ASCII is never cut in half.
    CHECK(office::shortName("\xC3\x89lodie Ann", 8, perLetter) == "\xC3\x89. Ann" && office::shortName("Jos\xC3\xA9phine", 8, perLetter) == "Jos\xC3\xA9\xE2\x80\xA6");
    CHECK(office::shortName("Jos\xC3\xA9phine", 7, perLetter) == "Jos\xE2\x80\xA6" && office::shortName("Al", 2, perLetter) == "Al" && office::shortName("", 9, perLetter).empty());

    // Nobody's tag changes in any frame of a walk into a full Meeting Room. As drawMap does, places come from where each walk ends.
    {
        const auto plan = roomOfEachKind(4, true);
        const int room = plan.slotFor(4);
        const auto chairs = office::seats(plan, room);
        const auto start = office::seats(plan, plan.slotFor(2))[0];
        office::Walker walk{start, start};
        std::vector<office::Tag> before;
        int frames = 0;
        for (bool moving = true; moving; ++frames) {
            moving = office::advanceWalker(walk, plan, room, chairs[5], .28f * 16);
            std::vector<office::Sitter> who;
            for (int i = 0; i < 6; ++i) who.push_back({i < 5 ? chairs[i] : walk.goal, names[i]});
            const auto tags = office::placeTags(plan, room, who, wide, tagWidth);
            if (frames) CHECK(tags == before);
            before = tags;
        }
        CHECK(frames > 50 && std::count_if(before.begin(), before.end(), [](auto& t) { return !t.text.empty(); }) >= 3);
    }

    // A role's nickname in Codex never shows. A promoted agent's own name does.
    LoungeApp app;
    for (auto [role, name] : {std::pair{"designer", "Gauss"}, {"programmer-two", "Dewey"}, {"student", "student"}, {"ada", "Ada"}}) app.add(role, role, "working", 1).name = name;
    app.s.projects[0].board.promotions = {{"Ada", "programmer", app.s.primary, "Student", "Specialist"}};
    app.s.updated = app.now;
    std::set<std::string> said;
    for (const auto& a : buildView(app.s, app.s.primary, app.now).agents) said.insert(office::tagName(a));
    CHECK(said == (std::set<std::string>{"Designer", "Programmer Two", "Student", "Ada"}));
    Agent a;
    a.id = "programmer two"; a.name = "Programmer"; a.person = "Programmer-two";
    CHECK(office::tagName(a) == "Programmer Two");
    Agent lead, same;  // Two agents on one floor had these names, and their tags read alike.
    lead.name = "Project lead", same.name = "Project-lead";
    CHECK(office::tagName(lead) == "Project Lead" && office::tagName(same) == "Project Lead");
    const Git git;
    a.git = &git;
    CHECK(office::tagName(a) == "Git check");
}

static void floorTests() {
    separateFloors();
    acceptance();
    loungeWords();
    loungeRule();
    loungeSeats();
    loungeSessions();
    seatsAreClear();
    walksAreShortest(floorsToWalk(), 10);
    walksFollowChanges();
    roomsAreReachable();
    furnitureOutlines();
    roomSigns();
    hallPlants();
    floorSizes();
    officesAreAdded();
    floorFillsUp();
    nameTags();
}
