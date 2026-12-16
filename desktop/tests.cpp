// Checks the snapshot rules. With a file argument, also prints what the window would show for it.
#include "board.hpp"
#include "find.hpp"
#include "json.hpp"
#include "live.hpp"
#include "manage.hpp"
#include "model.hpp"
#include "office_layout.hpp"
#include "run_stats.hpp"
#include "secrets.hpp"
#include "studio.hpp"
#include "studio_skills.hpp"
#include "waiting.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <windows.h>

static int failures = 0;
#define CHECK(x) do { if (!(x)) { ++failures; std::cout << "FAIL line " << __LINE__ << ": " #x "\n"; } } while (0)

#include "floor_tests.inl"
#include "away_tests.inl"

// R26: what Find matches, in what order, and what it says, on made-up records in three apps.
static void testFind() {
    const std::string bakery = "F:\\Bakery", garden = "F:\\Garden", library = "F:\\Library";
    const int64_t now = parseTime("2026-01-06T12:00:00Z");
    Snapshot s;
    s.updated = now;
    s.primary = bakery;
    auto agent = [&](const std::string& app, const std::string& role, const std::string& name) {
        Session x;
        x.id = app + role; x.role = role; x.name = name; x.workspace = app; x.provider = "claude"; x.time = now;
        x.task = "Order more cinnamon"; x.lastResult = "The zeppelin landed";
        s.sessions.push_back(x);
    };
    agent(bakery, "designer", "designer"); agent(bakery, "programmer", "Noor");
    agent(library, "designer", "designer"); agent(library, "archivist", "Élodie");
    s.projects.resize(3);
    auto &b = s.projects[0], &g = s.projects[1], &l = s.projects[2];
    b.path = bakery; g.path = garden; l.path = library;
    b.tasks = {{"b-1", "Noor", "Finish the crème brûlée counter", "complete"}, {"b-2", "Noor", "Wash the trays", "active", "", "Trays"}, {"b-3", "Ada", "Wash the trays", "complete", "", "Trays"},
        {"b-10", "Ada", "Rotate the oven lock pwd=swordfish77 before Friday", "active"}, {"R2-labels", "Ada", "R2 labels for the window", "planned"}};
    g.tasks = {{"g-1", "Iris", "Test the label printer", "blocked"}};
    for (int i = 1; i <= 12; ++i) l.tasks.push_back({"l-" + std::to_string(i), "Archivist", "Dust shelf " + std::to_string(i), "complete"});
    b.requirements = {{"R2", "Café menu in two languages", false, "Must"}, {"R20", "Count the trays", true, "Should"}};
    g.requirements = {{"R2", "Warn about frost", true, "Must"}};
    l.requirements = {{"R2", "Remind people about late books", false, "Must"}};
    g.board.ideas = {{"20260106-seeds", "Élan: sort the seeds by month", "Ask the quokka", "", "under review"}};

    const auto items = finder::build(s, buildView(s, bakery, now), now);
    CHECK(items.size() == 4 + 18 + 4 + 1);
    auto find = [&](const wchar_t* words, const std::string& here = "F:\\Bakery") {   // "Type App ID" for each result.
        std::string out;
        const auto f = finder::search(items, words, here);
        for (auto* i : f.shown) out += std::string(finder::kindName[int(i->kind)]) + " " + workspaceName(i->app) + " " + i->id + "\n";
        return out + (f.more ? "+" + std::to_string(f.more) : "");
    };
    // Each type by part of its name, in any capitals, with or without its accents, typed as one letter or two.
    for (auto* w : {L"lodi", L"\u00c9LOD", L"e\u0301lodie", L"ELODIE"}) CHECK(find(w) == "Agent Library archivist\n");
    for (auto* w : {L"brulee", L"CR\u00c8ME", L"creme br\u00fb"}) CHECK(find(w) == "Task Bakery b-1\n");
    for (auto* w : {L"cafe", L"CAF\u00c9", L"two lang"}) CHECK(find(w) == "Requirement Bakery R2\n");
    for (auto* w : {L"elan", L"SEEDS"}) CHECK(find(w) == "Idea Garden 20260106-seeds\n");
    // An exact ID, then the start of a title, then the rest. The app on screen comes first in each, and a tie is always settled the same way. Garden is last: no agent has worked there.
    CHECK(find(L"r2") == "Requirement Bakery R2\nRequirement Library R2\nRequirement Garden R2\nTask Bakery R2-labels\nRequirement Bakery R20\n");
    CHECK(find(L"r2", library).starts_with("Requirement Library R2\nRequirement Bakery R2\nRequirement Garden R2\n"));
    CHECK(find(L"B-1") == "Task Bakery b-1\nTask Bakery b-10\n");
    CHECK(find(L"designer") == "Agent Bakery designer\nAgent Library designer\n" && find(L"designer", library) == "Agent Library designer\nAgent Bakery designer\n");
    CHECK(find(L"noor") == "Agent Bakery programmer\n" && find(L"re").starts_with("Requirement Library R2\n"));
    // Several words: each in any order, one of them perhaps in the ID.
    CHECK(find(L" printer  test ") == "Task Garden g-1\n" && find(L"menu r2") == "Requirement Bakery R2\n" && find(L"printer zeppelin").empty());
    // Only in a chat, a result or a description, or part of a hidden password.
    for (auto* w : {L"cinnamon", L"zeppelin", L"quokka", L"swordfish77", L"fish7"}) CHECK(find(w).empty());
    CHECK(find(L"rotate") == "Task Bakery b-10\n" && finder::search(items, L"rotate", "").shown[0]->title == "Rotate the oven lock pwd=[hidden password] before Friday");
    for (auto* w : {L"", L"  ", L"\u00ad"}) CHECK(find(w).empty());
    auto status = [&](const wchar_t* words) { const auto f = finder::search(items, words, ""); return f.shown.empty() ? "" : f.shown[0]->status; };
    CHECK(status(L"cafe") == "Test pending" && status(L"frost") == "Test passed" && status(L"b-2") == "In progress" && status(L"elan") == "Under review" && status(L"noor") == "Idle");

    auto says = [&](const wchar_t* words) { return finder::summary(finder::search(items, words, bakery), "zebra"); };
    CHECK(says(L"dust") == "First 10 matches. There are 2 more: type more to narrow them down." && find(L"dust").ends_with("l-10\n+2"));
    CHECK(says(L"zebra") == "No name, title or ID matches “zebra”." && says(L"frost") == "1 match" && says(L"designer") == "2 matches");
    CHECK(says(L" ") == "Looks at the names, titles and IDs of agents, tasks, requirements and ideas in every app.");
    l.tasks.pop_back();
    const auto eleven = finder::build(s, buildView(s, bakery, now), now);
    CHECK(finder::summary(finder::search(eleven, L"dust", ""), "").starts_with("First 10 matches. There is 1 more:"));

    // Files that could not be read. Find doesn't look in the project log.
    CHECK(finder::unreadLines(s).empty());
    g.unreadable = {"project/log.md (locked)", "dashboard/tasks.json (The file is (still) locked)", "project/requirements.md (invalid text encoding)"};
    g.board.unreadable = {"board/ideas/plan (1).json (not valid JSON)"};
    CHECK(finder::unreadLines(s) == "Could not read Garden: dashboard/tasks.json. Its tasks are not searched.\nCould not read Garden: project/requirements.md. Its requirements are not searched.\n"
        "Could not read Garden: board/ideas/plan (1).json. That idea is not searched.");
    l.unreadable = {"app folder (not found)", "board/pm-record.json (locked)"};
    CHECK(finder::unreadLines(s).ends_with("Could not read Library: app folder. Its records are not searched.\n1 more could not be read. Management, Overview names them all."));

    // Two tasks that read alike, in one row with another title, each keep their own line.
    const auto m = buildManagement(s, now, [](int64_t) { return std::string(); });
    auto at = [&](const std::string& id) { return finder::locate(s, m, {finder::Kind::Task, id, "", bakery, "", {}}); };
    CHECK(at("b-2") == "group/F:\\Bakery/Trays" && at("b-3") == at("b-2") && at("gone").empty() && at("l-1").empty());
    for (auto& r : m.groups.rows) if (r.key == at("b-2"))
        CHECK(r.tasks.size() == 2 && r.extra.substr(r.tasks[0].at, r.tasks[0].size) == "Noor · Wash the trays · In progress" && r.extra.substr(r.tasks[1].at, r.tasks[1].size) == "Ada · Wash the trays · Complete");
    CHECK(finder::locate(s, m, {finder::Kind::Requirement, "R2", "", garden, "", {}}) == "req/F:\\Garden/R2" && finder::locate(s, m, {finder::Kind::Idea, "20260106-seeds", "", garden, "", {}}) == "idea|F:\\Garden|20260106-seeds");
}

static void testOverview() {
    Snapshot s;
    s.primary = "F:\\Coffee_Shop_App";
    s.projects = {{s.primary}, {"F:\\Garden"}};
    auto& coffee = s.projects[0];
    s.projects[1].tasks = {{"other", "Jo", "Plant", "complete"}};
    s.projects[1].requirements = {{"R9", "Soil", true, "Must", "none", 0}};
    s.projects[1].deliveries = {{"", "Plants", "Awaiting customer review"}};
    auto cards = [&] { return buildManagement(s, 0, [](int64_t) { return std::string(); }).metrics; };
    auto c = cards();
    CHECK(c.size() == 5);
    for (auto& card : c) CHECK(card.value == "—" && card.part < 0 && !card.detail.empty());
    CHECK(c[0].detail == "The requirements list is missing, empty or could not be read.");
    CHECK(c[3].detail == "The assignment list is missing, empty or could not be read.");
    CHECK(c[4].detail.starts_with("No delivery records found."));

    s.dashboard.issues = {"requirements.md: Cannot find path 'file' because it does not exist.", "tasks.json: Cannot find path 'file'."};
    c = cards();
    CHECK(c[0].detail == "The requirements list is missing." && c[3].detail == "The assignment list is missing.");
    s.dashboard.issues = {"requirements.md: Empty requirements table."};
    coffee.hasLedger = true;
    c = cards();
    for (int i : {0, 1, 2}) CHECK(c[i].value == "—" && c[i].detail == "The requirements list is empty.");
    CHECK(c[3].value == "—" && c[3].detail == "No assignments are listed yet.");
    s.dashboard.issues = {"requirements.md: Malformed row at line 4."};
    coffee.hasLedger = false;
    coffee.unreadable = {"dashboard/tasks.json (locked)", "project/log.md (locked)"};
    for (auto& card : cards()) CHECK(card.value == "—" && card.detail.find("could not be read") != std::string::npos);

    s.dashboard.issues.clear();
    coffee.unreadable.clear();
    coffee.hasLedger = true;
    s.requirements = {{"R1", "", true, "Accepted", "none", 0}, {"R2", "", true, "Must (proposed)", "none", 0}};
    c = cards();
    for (int i : {0, 1, 2}) CHECK(c[i].value == "—" && c[i].detail == "No requirement is marked Must.");
    for (int i = 3; i <= 7; ++i) s.requirements.push_back({"R" + std::to_string(i), "", i == 4, "must", i == 3 ? "none" : "-", 55});
    s.confidence = 55;
    c = cards();
    CHECK(c[0].value == "55 / 100" && c[0].part == .55f && c[0].detail.find("R3, R4, R5 and 2 more") != std::string::npos);
    CHECK(c[1].value == "—" && c[1].detail.find("points needed") != std::string::npos);
    CHECK(c[2].value == "20%" && c[2].detail == "1 of 5 recorded as passed. Your acceptance is separate.");
    s.dashboard.gate = 50;
    s.deliveries = {{"", "Menu", "Accepted"}};
    c = cards();
    CHECK(c[1].value == "20%" && c[1].detail.starts_with("1 of 5 has 50 points or more and no blocker."));
    CHECK(c[4].value == "0" && c[4].detail.starts_with("0 of 1 delivery awaiting your review."));
    s.deliveries.push_back({"", "Cups", "Awaiting customer acceptance"});
    s.deliveries.push_back({"", "Tea", "Accepted"});
    CHECK(cards()[4].detail.starts_with("1 of 3 deliveries awaiting your review."));
    s.deliveries[0].status = "Awaiting customer review";
    CHECK(cards()[4].detail.starts_with("2 of 3 deliveries awaiting your review."));

    // Give the primary-app cards and the all-app Assignments heading the same totals.
    s.projects[1].tasks.clear();
    auto checkRatio = [&](int done, int total, const std::string& expected) {
        s.requirements.clear();
        coffee.tasks.clear();
        for (int i = 0; i < total; ++i) {
            s.requirements.push_back({"R" + std::to_string(i), "", i < done, "Must", "none", i < done ? 100 : 0});
            coffee.tasks.push_back({"", "", "Order", i < done ? "complete" : "Complete"});
        }
        s.confidence = done == total ? 100 : 0;
        const auto pages = buildManagement(s, 0, [](int64_t) { return std::string(); });
        CHECK(pages.completion == expected + " of assignments complete · " + std::to_string(done) + " complete, " + std::to_string(total - done) + " open");
        CHECK(pages.completed == float(done) / total);
        CHECK(pages.metrics[0].value == (done == total ? "100 / 100" : "0 / 100"));
        for (int i : {1, 2, 3}) {
            CHECK(pages.metrics[i].value == expected && pages.metrics[i].part == float(done) / total);
            CHECK(pages.metrics[i].detail.starts_with(std::to_string(done) + " of " + std::to_string(total) + " "));
        }
    };
    checkRatio(0, 2, "0%");
    checkRatio(1, 1001, "<0.1%");
    checkRatio(1, 1000, "0.1%");
    checkRatio(1, 300, "0.3%");
    checkRatio(5, 8, "63%");
    checkRatio(199, 200, "99.5%");
    checkRatio(999, 1000, "99.9%");
    checkRatio(1000, 1001, ">99.9%");
    checkRatio(2, 2, "100%");
}

static void testCurrentReply() {
    const auto sample = readSnapshot(R"({"updated":"2026-01-05T12:13:00Z","primaryWorkspace":"Bakery","agents":[
      {"id":"quiet","role":"tester","parent":"boss","provider":"codex","active":true,"state":"working","time":"2026-01-05T12:08:00Z","task":"Mid-reply message","replyTiming":"recorded","replyStart":"2026-01-05T12:01:00.0000000Z","replyWaited":false},
      {"id":"resumed","role":"tester","parentSession":"boss","provider":"claude","active":true,"state":"working","time":"2026-01-05T11:58:00Z","replyTiming":"unavailable"},
      {"id":"boss","parent":"other","provider":"codex","active":true,"state":"working","time":"2026-01-05T12:13:00Z","replyTiming":"recorded","replyStart":"2026-01-05T12:01:00Z","replyWaited":false},
      {"id":"top","provider":"codex","active":true,"state":"working","time":"2026-01-05T12:13:00Z"},
      {"id":"old","parent":"boss","provider":"codex","active":true,"state":"working","time":"2026-01-05T12:13:00Z"},
      {"id":"unknown","parent":"boss","provider":"codex","active":true,"state":"working","time":"2026-01-05T12:13:00Z","replyTiming":"recorded","replyStart":"2026-01-05T12:01:00Z"},
      {"id":"guess","parent":"boss","provider":"codex","active":true,"state":"working","time":"2026-01-05T12:13:00Z","replyTiming":"unavailable","replyStart":"2026-01-05T12:01:00Z","replyWaited":false},
      {"id":"waited","parent":"boss","provider":"codex","active":true,"state":"working","time":"2026-01-05T12:13:00Z","replyTiming":"recorded","replyStart":"2026-01-05T11:43:00Z","replyWaited":true}
    ]})");
    const auto now = sample.updated;
    const std::string unknown = "Start of this reply not recorded.";
    const auto view = buildView(sample, "Bakery", now);
    const auto quiet = std::find_if(view.agents.begin(), view.agents.end(), [](const Agent& a) { return a.id == "tester"; });
    CHECK(quiet != view.agents.end() && quiet->working.empty() && quiet->members.size() == 2 && quiet->status == "No recent activity");
    CHECK(sample.sessions.at(0).replyText(now) == "On this reply for 12 min.");
    CHECK(sample.sessions.at(1).replyText(now) == unknown);
    for (int n : {2,3}) CHECK(sample.sessions.at(n).replyText(now) == "No time shown for leads because it would include waiting for helpers.");
    for (int n : {4,5,6}) CHECK(sample.sessions.at(n).replyText(now) == unknown);
    CHECK(sample.sessions.at(7).replyText(now) == "On this reply for 30 min, including waiting for your answer.");

    auto x = sample.sessions.at(0);
    x.time = now;
    for (int minutes : {8, 12, 20, 50}) {
        x.replyStart = now - minutes * 60000 - 59999;
        CHECK(x.replyText(now) == "On this reply for " + std::to_string(minutes) + " min.");
    }
    x.replyStart = now - 72 * 60000;
    CHECK(x.replyText(now) == "On this reply for 1 h 12 min.");
    CHECK(x.replyText(0).empty());
    x.time = now - 15 * 60000;
    CHECK(x.replyText(now) == unknown);
    x.time = now;
    x.replyStart = now - 59999;
    CHECK(x.replyText(now) == "On this reply for less than 1 min.");
    x.replyStart = now + 1;
    CHECK(x.replyText(now) == unknown);
    x.replyStart = now;
    x.provider = "claude";
    CHECK(x.replyText(now) == unknown);
    x.provider = "codex";
    for (auto kind : {"approval", "question"}) {
        x.request = {kind, "Fictional request", now};
        CHECK(x.replyText(now).empty());
    }
    x.request = {};
    for (auto state : {"finished","stopped"}) { x.state = state; CHECK(x.replyText(now).empty()); }
    x.state = "working"; x.active = false;
    CHECK(x.replyText(now).empty());
    for (auto bad : {"2026-02-30T12:01:00Z", "2026-01-05T25:00:00Z", "2026-01-05T12:00:00", "2026-01-05T12:00:00Zbad"})
        CHECK(parseTime(bad, true) == 0);
    std::cout << "R28 checked 12 min after 5 quiet, Claude resume at 13 after 5, 50/8, 20 min, waits and exclusions\n";
}

// R29, the floor half: who has a computer, the GitHub status badge, Room options beside the computers, name tags off them, and the Demo label's field.
#include "desk_targets.hpp"
static void testComputers() {
    using office::Seat;
    auto ownerAt = [](const std::vector<office::DeskTarget>& desks, int room, int index) {
        for (const auto& d : desks) if (d.seat.room == room && d.seat.index == index) return d.owner;
        return std::string("no such desk");
    };

    // GitHub status stands in Operations, connected or not, even from a seat kept from before. A worker called github still takes the desk.
    {
        Snapshot s;
        s.updated = parseTime("2026-01-06T12:00:00Z");
        s.primary = "F:\\Plant";
        s.projects.push_back({});
        s.projects[0].path = s.primary;
        s.projects[0].git.known = true;
        office::Layout l;
        auto people = [&] { return office::residents(s, buildView(s, s.primary, s.updated), l, {}, s.updated); };
        std::map<std::string, Seat> at;
        office::seatAgents(at, people(), l, true);
        CHECK(at.at("github-status").room == 5 && at.at("github-status").index > 0);
        Session worker;
        worker.id = "w"; worker.role = "github"; worker.workspace = s.primary; worker.active = true; worker.time = s.updated;
        s.sessions.push_back(worker);
        for (const bool fresh : {true, false}) {
            at = {{"github-status", {5, 0}}};
            office::seatAgents(at, people(), l, fresh);
            CHECK(at.at("github-status").room == 5 && at.at("github-status").index > 0 && at.at("github").room == 5 && at.at("github").index == 0);
            const auto before = at;
            office::seatAgents(at, people(), l, fresh);
            CHECK(at == before);
            const View v = buildView(s, s.primary, s.updated);
            const auto desk = office::seatPoint(l, 5, 0), standing = office::seatPoint(l, 5, at.at("github-status").index);
            const auto desks = office::deskTargets(l, v.agents, at, {{"github", {desk, desk}}, {"github-status", {standing, standing}}});
            CHECK(ownerAt(desks, 5, 0) == "github");
            CHECK(std::none_of(desks.begin(), desks.end(), [](auto& d) { return d.owner == "github-status"; }));
        }
    }

    // A screen lights only for an agent with a session that has arrived at its own chair. Walking, leaving or with a stale seat it stays dark.
    {
        office::Layout l(4, 7);
        CHECK(l.setRoomType(6, office::RoomType::Office));
        Session session;
        Git git;
        Agent a;
        a.id = "one"; a.name = "One"; a.members = {&session};
        const auto all = office::deskTargets(l, {}, {}, {});
        CHECK(all.size() == 11 && std::all_of(all.begin(), all.end(), [](auto& d) { return d.owner.empty(); }));
        for (const auto& d : all) {
            const int slot = l.slotFor(d.seat.room);
            const auto chair = office::seatPoint(l, d.seat.room, d.seat.index);
            CHECK(chair.x == d.chair.x && chair.y == d.chair.y);
            office::Walker w{office::seatPoint(l, 4, 0), {-1, -1}};
            auto mine = [&] { return ownerAt(office::deskTargets(l, {a}, {{a.id, d.seat}}, {{a.id, w}}), d.seat.room, d.seat.index); };
            CHECK(office::advanceWalker(w, l, slot, chair, 1) && mine().empty());
            CHECK(!office::advanceWalker(w, l, slot, chair, 10000) && mine() == "one");
            a.members.clear();
            CHECK(mine().empty());
            a.members = {&session};
            a.git = &git;
            CHECK(mine().empty());
            a.git = nullptr;
            CHECK(ownerAt(office::deskTargets(l, {a}, {{a.id, {d.seat.room, d.seat.index + 1}}}, {{a.id, w}}), d.seat.room, d.seat.index).empty());
            CHECK(office::advanceWalker(w, l, l.slotFor(4), office::seatPoint(l, 4, 0), 0) && mine().empty());
        }
        CHECK(office::deskClick({0, 0, 34 * .65f, 17 * .65f}, .213f).w >= 22 && office::deskClick({0, 0, 34 * .65f, 17 * .65f}, .213f).h >= 22);
    }

    // Room options never covers a computer: in the top right office of 8 x 4 and 6 x 4 floors at 860 and 1240 wide it moves left along the sign.
    {
        for (const auto [cols, rows] : {std::pair{8, 4}, {6, 4}, {4, 3}}) {
            office::Layout l(4, 7);
            CHECK(l.setRoomType(6, office::RoomType::Office) && l.setGrid(cols, rows) && l.moveRoom(l.slotFor(6), cols - 1));
            const int slot = cols - 1;
            CHECK(l.roomAt(slot) == 6 && l.opensDown(slot));
            const auto desks = office::deskTargets(l, {}, {}, {});
            const auto room = l.room(slot);
            int moved = 0;
            for (const float k : {.213f, .285f, .347f, .431f, .464f, .625f}) {
                const float size = std::clamp(28 * k, 15.f, 24.f) / k, usual = room.w - 14 - size, top = room.y + 26 - size / 2;
                auto covers = [&](float left) {
                    return std::any_of(desks.begin(), desks.end(), [&](auto& d) {
                        return room.x + left < d.frame.x + d.frame.w && d.frame.x < room.x + left + size && top < d.frame.y + d.frame.h && d.frame.y < top + size;
                    });
                };
                const float left = office::menuLeft(desks, l, slot, size);
                CHECK(!covers(left) && left >= 22 && left <= usual);
                if (!covers(usual)) CHECK(left == usual);
                moved += left != usual;
            }
            CHECK(moved == 3);  // At .213, .285 and .347 the usual place covered the top right computer.
        }
        // No free place: it stays where it always was.
        office::Layout l(4, 7);
        const auto room = l.room(0);
        const std::vector<office::DeskTarget> wall{{{0, 0}, {}, {room.x, room.y, room.w, 80}, "one", "One"}};
        CHECK(office::menuLeft(wall, l, 0, 30) == room.w - 14 - 30);
    }

    // A name tag takes a free place off the computers, and lies over one only when there is no other place.
    {
        office::Layout l(4, 7);
        CHECK(l.setRoomType(6, office::RoomType::Office));
        const int slot = l.slotFor(6);
        const std::vector<office::Sitter> one{{office::seats(l, slot)[0], "Erlang"}};
        const auto usual = office::placeTags(l, slot, one, .625f, tagWidth)[0];
        CHECK(!usual.text.empty());
        const auto moved = office::placeTags(l, slot, one, .625f, tagWidth, {usual.box})[0];
        CHECK(moved.text == usual.text && !office::overlap(moved.box, usual.box));
        CHECK(office::placeTags(l, slot, one, .625f, tagWidth, {{-1e4f, -1e4f, 1e4f, 1e4f}})[0] == usual);
        // A full office keeps every tag at both sizes, and the computers keep theirs clear where they can.
        const std::vector<std::string> names{"Erlang", "Peirce", "Student", "Programmer"};
        for (const float k : {.625f, 500 / 1160.f}) {
            std::vector<office::Sitter> four;
            std::vector<office::Box> computers;
            for (const auto& d : office::deskTargets(l, {}, {}, {})) if (d.seat.room == 6) {
                four.push_back({d.chair, names[four.size()]});
                computers.push_back({d.frame.x * k, d.frame.y * k, (d.frame.x + d.frame.w) * k, (d.frame.y + d.frame.h) * k});
            }
            auto over = [&](const std::vector<office::Tag>& tags, size_t& shown) {
                size_t n = 0;
                shown = 0;
                for (const auto& t : tags) if (!t.text.empty()) {
                    ++shown;
                    n += std::any_of(computers.begin(), computers.end(), [&](auto& c) { return office::overlap(t.box, c); });
                }
                return n;
            };
            size_t before = 0, after = 0;
            const size_t overBefore = over(office::placeTags(l, slot, four, k, tagWidth), before);
            CHECK(over(office::placeTags(l, slot, four, k, tagWidth, computers), after) <= overBefore && after == before && after == 4);
        }
    }

    // The task's evidence reaches the viewer, where the Demo label is read.
    const auto withDemo = readSnapshot(R"json({"primaryWorkspace":"F:\\Plant","portfolio":[{"path":"F:\\Plant","tasks":[
      {"id":"shift","owner":"Rowan","title":"Shift preview","status":"in progress","evidence":"Demo: design/shift/index.html"},{"id":"none","owner":"Jules","title":"Other","status":"complete"}]}]})json");
    CHECK(withDemo.projects.size() == 1 && withDemo.projects[0].tasks.size() == 2);
    if (withDemo.projects.size() == 1 && withDemo.projects[0].tasks.size() == 2) {
        CHECK(withDemo.projects[0].tasks[0].evidence == "Demo: design/shift/index.html" && withDemo.projects[0].tasks[1].evidence.empty());
        const auto tasks = buildView(withDemo, "F:\\Plant", 0).tasks;
        CHECK(tasks.size() == 2 && tasks[0].evidence == "Demo: design/shift/index.html");
    }
}

// R29, the monitor half: which demo, what the monitor says about it, the page at the click and its picture.
// Made-up records and files in a new folder under %TEMP%. Wording: design/click-a-computer/notes.md, States.
#include "demo_monitor.hpp"
#include "demo_test_files.hpp"
static void testDemos() {
    namespace fs = std::filesystem;
    using namespace demo;
    namespace made = demo::testing;
    using std::string;
    // The label reader, as in the mockup and Peirce's cases.
    CHECK(recordedDemo("Demo: design/a/mockup.html. No product code.") == "design/a/mockup.html");
    CHECK(recordedDemo("Demo: prototypes/b/check.ps1; 4 passed") == "prototypes/b/check.ps1");
    CHECK(recordedDemo("MyDemo: a.html, Demo: b.html") == "b.html");
    CHECK(recordedDemo("Demo: first.html... Demo: second.html") == "first.html");
    CHECK(!recordedDemo("demo: a.html").data() && !recordedDemo("Demo:a.html").data() && !recordedDemo("no label").data());

    const fs::path home = fs::temp_directory_path() / ("agenthub-monitor-test-" + std::to_string(GetCurrentProcessId())), app = home / "App", outside = home / "outside";
    fs::remove_all(home);
    made::put(app / "design/shift/index.html", "<title>Blue shift</title>", 10);
    made::put(app / "design/shift/index.png", made::png(4, 2, 10, 20, 30), 20);
    made::put(app / "design/old/index.html", "<title>Old</title>", 5);
    made::put(app / "design/newest/index.html", "<title>Newest</title>", 30);
    made::put(app / "prototypes/pump/check.ps1", "# never run", 15);
    made::put(app / "notes.txt", "not a demo", 15);
    fs::create_directories(outside);
    made::put(outside / "away.html", "elsewhere", 40);

    const int64_t at = parseTime("2026-12-14T14:32:00Z");
    Session maker;
    maker.id = "s1"; maker.role = "designer"; maker.workspace = app.string(); maker.provider = "claude"; maker.active = true; maker.time = at - 60000;
    maker.task = "Check pump order"; maker.action = "Reading the schedule";
    Agent a;
    a.id = "designer"; a.name = "Designer"; a.members = {&maker}; a.working = {&maker};
    View v;
    v.workspace = app.string(); v.fresh = true; v.agents = {a};
    auto task = [](string id, string owner, string status, string evidence) { Task t; t.id = id; t.owner = owner; t.title = "Task " + id; t.status = status; t.evidence = evidence; return t; };
    auto pick = [&](bool paused = false, bool problem = false) { return selectDemo(v, "designer", at, paused, problem); };
    const string asOf = "Dec 14, 9:32 AM";

    // Current: an in-progress task, and an agent working. Green only while live.
    v.tasks = {task("shift", "Designer", "in progress", "Demo: design/shift/index.html")};
    auto s = pick();
    CHECK(s.kind == Kind::Page && s.timing == Timing::Current && s.busy && s.taskId == "shift" && s.title == "Task shift");
    CHECK(frameLabel(s, Feed::Live, asOf) == "Current demo" && labelLive(s, Feed::Live) && frameReason(s) == "Its task is in progress.");
    CHECK(stepsName(s, Feed::Live) == "live steps" && feedBand(Feed::Live, asOf).empty() && kindName(s.kind) == "Web page");
    CHECK(unixMs(s.changed) > 0 && screenHeading(s, Feed::Live, PictureView::Shown).empty());
    v.tasks[0].status = "active";  // The primary dashboard's word for it.
    CHECK(pick().timing == Timing::Current);
    // Paused or disconnected: the label keeps "Current", with the time, and is not green.
    CHECK(feedNow(true, true, false, at) == Feed::Paused && feedNow(false, false, false, at) == Feed::Disconnected &&
          feedNow(false, true, true, at) == Feed::Disconnected && feedNow(false, true, false, at) == Feed::Live);
    CHECK(frameLabel(s, Feed::Paused, asOf) == "Current demo as of " + asOf && !labelLive(s, Feed::Paused) && stepsName(s, Feed::Paused) == "last recorded steps");
    CHECK(feedBand(Feed::Paused, asOf) == "Updates paused. This is from " + asOf + " and may have changed.");
    CHECK(feedBand(Feed::Disconnected, asOf) == "Disconnected. This is from " + asOf + " and may have changed.");
    CHECK(pick(true).timing == Timing::CurrentAsOf && pick(false, true).timing == Timing::CurrentAsOf);

    // Waiting for the customer counts as busy. Not working: Latest, and why.
    v.agents[0].working.clear();
    v.agents[0].requests = {&maker};
    CHECK(pick().timing == Timing::Current);
    v.agents[0].requests.clear();
    s = pick();
    CHECK(s.timing == Timing::LatestAgentIdle && !s.busy && frameLabel(s, Feed::Live, asOf) == "Latest demo" && !labelLive(s, Feed::Live));
    CHECK(frameReason(s) == "Its task is still open, but the agent is not working." && stepsName(s, Feed::Live) == "last recorded steps");
    v.agents[0].working = {&maker};
    v.tasks[0].status = "complete";
    s = pick();
    CHECK(s.timing == Timing::LatestTaskNotInProgress && frameReason(s) == "Its task is not in progress." && frameLabel(s, Feed::Live, asOf) == "Latest demo");
    v.tasks[0].status = "assigned";
    CHECK(pick().timing == Timing::LatestTaskNotInProgress);

    // Disconnected: working is cleared, so the last snapshot decides. A quiet Claude turn counts for 15 minutes, Codex for two.
    v.fresh = false;
    v.agents[0].working.clear();
    v.tasks[0].status = "in progress";
    maker.time = at - 10 * 60000;
    CHECK(pick().timing == Timing::CurrentAsOf && pick().busy);
    maker.provider = "codex";
    CHECK(pick().timing == Timing::LatestAgentIdle);
    maker.provider = "claude"; maker.time = at - 16 * 60000;
    CHECK(pick().timing == Timing::LatestAgentIdle);
    maker.time = at - 60000;
    v.fresh = true;
    v.agents[0].working = {&maker};

    // Several labels: a current one first, then the file that changed last, skipping files that are not there.
    v.tasks = {task("old", "designer", "complete", "Demo: design/old/index.html"), task("newest", "Designer", "complete", "Demo: design/newest/index.html"),
               task("shift", "Designer", "in progress", "Demo: design/shift/index.html"), task("gone", "Designer", "in progress", "Demo: design/gone/index.html")};
    CHECK(pick().taskId == "shift");
    v.tasks[2].status = "complete";
    CHECK(pick().taskId == "newest");
    v.tasks[1].owner = "Programmer";  // Another agent's task.
    CHECK(pick().taskId == "shift");

    // No label, a label that leads nowhere, and labels that point outside the app or at other kinds of file.
    v.tasks = {task("none", "Designer", "in progress", "Mockup reviewed.")};
    s = pick();
    CHECK(s.kind == Kind::NoRecord && s.timing == Timing::None && screenHeading(s, Feed::Live, PictureView::Waiting) == "No demo recorded. These are its live steps.");
    CHECK(screenHeading(s, Feed::Paused, PictureView::Waiting) == "No demo recorded. These are its last recorded steps.");
    for (const char* bad : {"Demo: design/gone/index.html", "Demo: ../outside/away.html", "Demo: design/../../outside/away.html", "Demo: notes.txt",
                            "Demo: C:/Windows/win.ini", "Demo: design/shift/ (index.html)", "Demo: https://example.com/a.html"}) {
        v.tasks = {task("bad", "Designer", "in progress", bad)};
        s = pick();
        CHECK(s.kind == Kind::NotFound && s.pageRecord.empty() && !pageAtUse(v, s));
        CHECK(screenHeading(s, Feed::Live, PictureView::Waiting) == "Demo not found. These are its live steps.");
    }

    // A test program: never opened or run. Question and result, without the record labels.
    v.tasks = {task("pump", "Designer", "complete", "Demo: prototypes/pump/check.ps1. Question: Does blue run first? Brief: briefs/R29.md. Yes, 6 checks passed.")};
    s = pick();
    CHECK(s.kind == Kind::TestProgram && s.pageRecord.empty() && !pageAtUse(v, s) && kindName(s.kind) == "Test program");
    CHECK(s.question == "Does blue run first?" && s.result == "Yes, 6 checks passed.");
    CHECK(screenHeading(s, Feed::Live, PictureView::Waiting) == "This demo is a test program. It has no picture and nothing to open.");
    v.tasks[0].evidence = "Demo: prototypes/pump/check.ps1. Brief: briefs/R29.md.";
    s = pick();
    CHECK(s.question.empty() && s.result.empty() && s.title == "Task pump");  // "What it is for" and the title; "No result recorded yet."

    // GitHub status and an agent without a session have no computer, and nothing is chosen for them.
    Git repo;
    Agent status;
    status.id = "github-status"; status.git = &repo;
    CHECK(!hasComputer(status) && hasComputer(v.agents[0]));
    Agent empty;
    empty.id = "student";
    CHECK(!hasComputer(empty));
    v.agents.push_back(status);
    CHECK(selectDemo(v, "github-status", at, false).kind == Kind::NoRecord);
    v.agents.pop_back();

    // The page at the click: rechecked every time, only this app's web page, only while the label still says so.
    v.tasks = {task("shift", "Designer", "in progress", "Demo: design/shift/index.html")};
    s = pick();
    {
        const auto page = pageAtUse(v, s);
        CHECK(page && page.path.ends_with(L"design\\shift\\index.html") && fs::equivalent(page.path, app / "design/shift/index.html"));
    }
    v.tasks[0].evidence = "Demo: design/newest/index.html";
    CHECK(!pageAtUse(v, s));  // The label changed after the monitor opened.
    v.tasks[0].evidence = "Demo: design/shift/index.html";
    v.tasks[0].owner = "Programmer";
    CHECK(!pageAtUse(v, s));
    v.tasks[0].owner = "Designer";
    View elsewhere = v;
    elsewhere.workspace = (outside).string();
    CHECK(!pageAtUse(elsewhere, s) && pageAtUse(v, s));
    CHECK(CreateHardLinkW((outside / "linked.html").c_str(), (app / "design/shift/index.html").c_str(), nullptr));
    CHECK(!pageAtUse(v, s));  // A second name outside the app.
    fs::remove(outside / "linked.html");
    CHECK(pageAtUse(v, s));

    // A junction to a folder outside the app, from the start and put in place after the page was shown.
    auto junction = [](const fs::path& link, const fs::path& to) { return std::system(("mklink /J \"" + link.string() + "\" \"" + to.string() + "\" >nul").c_str()) == 0; };
    made::put(outside / "index.html", "elsewhere", 40);
    CHECK(junction(app / "jump", outside) && fs::exists(app / "jump/away.html"));
    v.tasks[0].evidence = "Demo: jump/away.html";
    CHECK(pick().kind == Kind::NotFound);
    v.tasks[0].evidence = "Demo: design/shift/index.html";
    fs::rename(app / "design/shift", app / "design/kept");
    CHECK(junction(app / "design/shift", outside) && fs::exists(app / "design/shift/index.html") && !pageAtUse(v, s));
    CHECK(RemoveDirectoryW((app / "jump").c_str()) && RemoveDirectoryW((app / "design/shift").c_str()));  // The links only.
    fs::rename(app / "design/kept", app / "design/shift");
    CHECK(pageAtUse(v, s));

    // Its picture: same name beside the page. Older, missing and unreadable each say so, and the page still opens.
    CHECK(pictureAtUse(v, s).state == PictureState::Ready);
    PictureReader reader;
    auto decode = [&](UINT w, UINT h) {
        auto checked = pictureAtUse(v, s);
        std::optional<DecodedPicture> got;
        if (!reader.start(checked.source.get(), checked.pageChanged, w, h)) return got;
        for (int i = 0; i < 300 && !got; ++i) if (!(got = reader.poll())) Sleep(10);
        return got;
    };
    auto pic = decode(100, 100);
    CHECK(pic && pic->state == PictureStatus::Ready && pic->width == 4 && pic->height == 2 && pic->pixels.size() == 32);
    if (pic && pic->pixels.size() == 32) CHECK(pic->pixels[0] == 30 && pic->pixels[1] == 20 && pic->pixels[2] == 10 && pic->pixels[3] == 255);  // BGRA
    pic = decode(2, 2);  // Fitted into the box, never enlarged.
    CHECK(pic && pic->width == 2 && pic->height == 1);
    made::put(app / "design/shift/index.png", made::png(4, 2, 10, 20, 30), 1);
    CHECK(pictureAtUse(v, s).state == PictureState::Older);
    pic = decode(100, 100);
    CHECK(pic && pic->state == PictureStatus::Older && unixMs(pic->written) < unixMs(s.changed));
    CHECK(olderNote("Dec 12, 4:10 PM") == "The demo changed after this picture was taken on Dec 12, 4:10 PM. Open demo shows the newest.");
    auto broken = made::png(4, 2, 10, 20, 30);
    broken[broken.size() - 20] ^= 1;  // In the compressed data, so its CRC no longer matches.
    made::put(app / "design/shift/index.png", broken, 20);
    pic = decode(100, 100);
    CHECK(pic && pic->state == PictureStatus::Unreadable && pic->pixels.empty() && pageAtUse(v, s));
    CHECK(screenHeading(s, Feed::Live, PictureView::Unreadable) == "The picture of this demo can\xE2\x80\x99t be read. Open demo still works.");
    fs::remove(app / "design/shift/index.png");
    CHECK(pictureAtUse(v, s).state == PictureState::Missing && pageAtUse(v, s));
    CHECK(screenHeading(s, Feed::Live, PictureView::Missing) == "There is no picture of this demo. Open demo still works.");
    fs::remove(app / "design/shift/index.html");
    CHECK(!pageAtUse(v, s) && pictureAtUse(v, s).state == PictureState::PageUnavailable && pick().kind == Kind::NotFound);
    CHECK(string(notOpened) == "Not opened. The file is missing, or it is not a web page in this app\xE2\x80\x99s folder.");
    reader.clear();
    while (reader.pending()) { reader.poll(); Sleep(5); }
    fs::remove_all(home);
}

int main(int argc, char** argv) {
    testCurrentReply();
    const auto taskLabels = readSnapshot(R"json({"agents":[
      {"id":"activity","task":"Unknown","active":true,"progress":"Checking that office assignments survive a restart. Then I will test sharing.","action":"Running a command"},
      {"id":"missing","active":true,"action":"Unknown"},
      {"id":"waiting","active":true,"request":{"text":"Which room?"}},
      {"id":"named","task":"Check hallway routes","active":true,"action":"Inspecting files"}
    ]})json");
    CHECK(taskLabels.sessions.size() == 4);
    if (taskLabels.sessions.size() == 4) {
        CHECK(taskLabels.sessions[0].task == "Checking that office assignments survive a restart.");
        CHECK(taskLabels.sessions[1].task == "Working, task title not recorded");
        CHECK(taskLabels.sessions[2].task == "Waiting for your response");
        CHECK(taskLabels.sessions[3].task == "Check hallway routes");
    }
    testAway();
    {
        auto rows = buildWaitList(readSnapshot(R"json({"waitingVersion":1,"updated":"2026-12-12T17:00:00Z","portfolio":[
          {"path":"F:\\Alpha","deliveries":[{"date":"2026-12-11","title":"Report","status":"Awaiting customer review","line":9,
            "parts":[{"kind":"test","id":"R1","text":"**Exact test**","file":"project/requirements.md","line":22,"state":"copied"},
                     {"kind":"unchecked","file":"project/log.md","state":"not recorded","note":"Missing"}]}]},
          {"path":"F:\\Beta","deliveries":[{"date":"2026-12-10","title":"Report","status":"Awaiting customer review"},
            {"date":"2026-12-09","title":"Another report","status":"Awaiting customer review","parts":{"kind":"proof","state":"could not read","file":"project/requirements.md"}}]}]})json")).rows;
        CHECK(rows.size()==3);
        if (rows.size()==3) {
            CHECK(rows[0].delivery.parts.size()==1 && rows[0].delivery.parts[0].state=="could not read");
            CHECK(rows[1].workspace=="F:\\Beta" && rows[1].delivery.parts.empty());
            const auto& d=rows[2].delivery;
            CHECK(rows[2].app=="Alpha" && d.line==9 && d.parts.size()==2);
            if (d.parts.size()==2) {
                CHECK(d.parts[0].id=="R1" && d.parts[0].line==22 && d.parts[0].text=="**Exact test**");
                CHECK(d.parts[1].state=="not recorded" && d.parts[1].note=="Missing");
            }
        }
    }
    office::Layout layout;
    CHECK(layout.valid() && layout.width() == 862 && layout.height() == 706);
    CHECK(layout.room(4).x == 310 && layout.room(4).y == 258);
    CHECK(layout.slotCount() == 9 && layout.roomAt(6) == -1);
    CHECK(layout.moveRoom(0, 4) && layout.roomAt(0) == 4 && layout.slotFor(0) == 4);
    CHECK(layout.moveRoom(4, 8) && layout.roomAt(4) == -1 && layout.slotFor(0) == 8);
    CHECK(!layout.moveRoom(4, 7) && !layout.moveRoom(8, 8) && !layout.moveRoom(8, 9));
    CHECK(layout.addRoom(7) && layout.count == 7 && layout.roomAt(7) == 6);
    CHECK(!layout.addRoom(8) && !layout.addRoom(9));
    CHECK(layout.addRoom() && layout.slotFor(7) == 4);
    layout.columns = 4;
    CHECK(layout.slotCount() == 12 && layout.slotFor(0) == 8 && layout.slotFor(7) == 4);

    std::stringstream savedLayout;
    savedLayout << layout;
    office::Layout reopened;
    CHECK(bool(savedLayout >> reopened) && reopened.valid() && reopened.columns == 4 && reopened.count == 8);
    for (int i = 0; i < layout.count; ++i) CHECK(layout.slotFor(i) == reopened.slotFor(i));
    std::istringstream oldLayout("2 7\n");
    CHECK(bool(oldLayout >> reopened) && reopened.columns == 2 && reopened.count == 7 && reopened.slotFor(6) == 6);
    std::istringstream oldSlotLayout("4 8\n8 1 2 3 0 5 7 4\n");
    CHECK(bool(oldSlotLayout >> reopened) && reopened.columns == 4 && reopened.count == 8);
    CHECK(reopened.slotFor(0) == 8 && reopened.slotFor(7) == 4);
    CHECK(reopened.roomType(7) == office::RoomType::Unassigned);
    std::istringstream duplicateRoomSlot("3 6\n0 1 2 3 4 4\n");
    CHECK(!(duplicateRoomSlot >> reopened) && reopened.columns == 4 && reopened.count == 8);
    std::istringstream partialRoomSlots("3 6\n0 1");
    CHECK(!(partialRoomSlots >> reopened) && reopened.columns == 4 && reopened.count == 8);

    office::Layout editable;
    int addedId = -1;
    CHECK(!editable.canDeleteRoom(0) && !editable.deleteRoom(0) && !editable.deleteRoom(6));
    CHECK(!editable.setRoomType(0, office::RoomType::Office));
    CHECK(!editable.setRoomType(6, office::RoomType::Office));
    CHECK(editable.addRoom() && editable.addRoom() && editable.addRoom());
    CHECK(editable.addRoom(11, &addedId) && addedId == 9 && editable.count == 10);
    CHECK(editable.setRoomType(7, office::RoomType::Workshop));
    CHECK(!editable.setRoomType(7, static_cast<office::RoomType>(99)));
    CHECK(editable.moveRoom(7, 8) && editable.roomAt(8) == 7);
    CHECK(editable.roomType(editable.roomAt(8)) == office::RoomType::Workshop);
    CHECK(editable.canDeleteRoom(6) && editable.deleteRoom(6) && editable.slotFor(6) == -1);
    CHECK(editable.deleteRoom(11) && editable.count == 8 && editable.roomAt(11) == -1);
    CHECK(editable.slotCount() == 12 && editable.roomAt(8) == 7 && editable.roomAt(7) == 8);
    std::stringstream deletedLayout;
    deletedLayout << editable;
    CHECK(bool(deletedLayout >> reopened) && reopened.valid() && reopened.count == 8);
    CHECK(reopened.slotCount() == 12 && reopened.roomAt(11) == -1 && reopened.roomAt(8) == 7);
    CHECK(reopened.roomType(7) == office::RoomType::Workshop);
    CHECK(reopened.deleteRoom(8) && reopened.roomType(7) == office::RoomType::Unassigned);
    CHECK(reopened.addRoom(11, &addedId) && addedId == 6);
    CHECK(reopened.addRoom(8, &addedId) && addedId == 7 && reopened.roomType(7) == office::RoomType::Unassigned);

    std::ostringstream untypedSlots;
    untypedSlots << "3 6\nv2 12\n0 1 2 3 4 5";
    for (int id = office::roleRooms; id < office::maxRooms; ++id) untypedSlots << " -1";
    std::istringstream oldDeletedSlots(untypedSlots.str());
    CHECK(bool(oldDeletedSlots >> reopened) && reopened.slotCount() == 12 && reopened.count == 6);
    CHECK(reopened.roomType(0) == office::RoomType::Unassigned);

    office::Layout selectedGrid;
    CHECK(selectedGrid.setGrid(4, 4) && selectedGrid.slotCount() == 16);
    CHECK(selectedGrid.addOffices(15, 5) == 8 && selectedGrid.count == 14);
    CHECK(selectedGrid.roomAt(5) == 5 && selectedGrid.roomAt(8) == -1);
    const int cornerOffice = selectedGrid.roomAt(15);
    CHECK(cornerOffice >= office::roleRooms && selectedGrid.roomType(cornerOffice) == office::RoomType::Office);
    CHECK(!selectedGrid.setGrid(3, 4) && selectedGrid.slotFor(cornerOffice) == 15);
    CHECK(selectedGrid.setGrid(3, 5) && selectedGrid.slotFor(cornerOffice) == 8);
    CHECK(selectedGrid.deleteRoom(8) && selectedGrid.slotCount() == 15);
    selectedGrid.palette = 2;
    std::stringstream gridSettings;
    gridSettings << selectedGrid;
    CHECK(bool(gridSettings >> reopened) && reopened.columns == 3 && reopened.rows == 5 && reopened.palette == 2);
    CHECK(reopened.slotCount() == 15 && reopened.roomAt(8) == -1);
    CHECK(reopened.roomType(reopened.roomAt(6)) == office::RoomType::Office);
    CHECK(!reopened.addRoom(15) && reopened.addOffices(-1, 0) == 0);
    office::Layout largeGrid;
    CHECK(largeGrid.setGrid(4, 8) && largeGrid.addOffices(0, 31) == -1);
    CHECK(largeGrid.count == office::roleRooms && largeGrid.roomAt(31) == -1);

    office::Layout assignedOffices;
    const std::string floorA = R"(F:\Project One)";
    const std::string floorB = R"(F:\Project Two)";
    CHECK(assignedOffices.addRoom(6));
    CHECK(assignedOffices.assignOffice(floorA, "programmer", 6));
    CHECK(assignedOffices.assignOffice(floorA, "designer", 6));
    CHECK(assignedOffices.assignOffice(floorB, "programmer", 3));
    CHECK(!assignedOffices.assignOffice(floorA, "programmer", 7));
    CHECK(assignedOffices.moveRoom(6, 8) && assignedOffices.roomAt(8) == 6);
    std::stringstream savedOffices;
    savedOffices << assignedOffices;
    CHECK(bool(savedOffices >> reopened) && reopened.slotFor(6) == 8);
    CHECK(reopened.officeFor(floorA, "programmer") == 6);
    CHECK(reopened.officeFor(floorA, "designer") == 6);
    CHECK(reopened.officeFor(floorB, "programmer") == 3);
    CHECK(reopened.assignOffice(floorA, "designer", -1));
    CHECK(reopened.officeFor(floorA, "designer") == -1);
    CHECK(reopened.deleteRoom(8) && reopened.addRoom(8));
    CHECK(reopened.officeFor(floorA, "programmer") == -1);
    CHECK(reopened.officeFor(floorB, "programmer") == 3);

    for (int columns = 1; columns <= office::maxColumns; ++columns) {
        office::Layout arranged{columns, office::maxRooms};
        CHECK(arranged.valid() && !arranged.addRoom());
        CHECK(arranged.slotCount() % columns == 0);
        for (int i = 0; i < arranged.slotCount(); ++i) {
            auto room = arranged.room(i);
            CHECK(room.x >= 0 && room.y >= 0);
            CHECK(room.x + room.w < arranged.width() && room.y + room.h < arranged.height());
            if (i >= columns) {
                auto above = arranged.room(i - columns);
                CHECK(above.y + above.h < room.y);
            }
            if (i % columns) {
                auto left = arranged.room(i - 1);
                CHECK(left.x + left.w < room.x);
            }
        }
    }
    CHECK(!(office::Layout{0, 6}).valid());
    CHECK(!(office::Layout{3, 5}).valid());

    office::Layout hallGrid;
    CHECK(hallGrid.setGrid(8, 4));
    CHECK(hallGrid.hallY(0) == hallGrid.hallY(8) && hallGrid.hallY(16) > hallGrid.hallY(8));

    CHECK(parseTime("1970-01-01T00:00:01.5Z") == 1500);
    CHECK(parseTime("2026-12-07T02:59:55.0397923Z") == 1796612395039LL);
    CHECK(parseTime("2026-12-07T02:59:55-05:00") - parseTime("2026-12-07T02:59:55Z") == 5 * 3600000);
    CHECK(parseTime("") == 0);

    CHECK(plainText("please  fix\nthe **map**") == "Fix the map");
    CHECK(plainText("See [Viewer](https://x.test/a) now") == "See Viewer now");
    CHECK(plainText("See [Viewer](https://x.te") == "See Viewer");
    CHECK(plainText("Gauss gAAAAAbc_-= done") == "Gauss done");
    CHECK(plainText("gAAAAAbc").empty());
    CHECK(plainText("<system>hi").empty());
    CHECK(plainText("Awaiting a recorded assignment").empty());

    CHECK(Json::parse(R"({"a":"\u00b7\ud83d\ude00"})")["a"].str() == "·😀");
    CHECK(Json::parse(R"(["\ud83d..."])").array[0].str() == "\xEF\xBF\xBD...");
    bool threw = false;
    try { Json::parse("{\"a\":"); } catch (const std::exception&) { threw = true; }
    CHECK(threw);

    const std::string file = R"json(window.officeSnapshot = {"updated":"2026-12-07T03:00:00Z","primaryWorkspace":"F:\\Main",
      "requirements":[{"id":"R1","title":"One","proven":true,"priority":"Must","blocker":"none","score":90,"remaining":[]},{"id":"R2","title":"Two","proven":false,"priority":"Must","blocker":"none","score":"45","remaining":["Verify acceptance test"]}],
      "confidence":45,"deliveries":[{"date":"2026-12-06","title":"Fits","status":"Awaiting customer review"}],
      "dashboard":{"scope":"S","coverage":"C","gate":70,"issues":[],"tokens":[{"owner":"Gauss","total":1234567},{"owner":"PM","total":null},{"owner":null,"total":1000}]},
      "portfolio":[{"path":"F:\\Main","hasLedger":true,"requirements":[{"id":"R1","title":"One","proven":true,"priority":"Must","remaining":[]},{"id":"R2","title":"Two","proven":false,"priority":"Must","remaining":["Verify acceptance test"]},{"id":"R3","title":"Three","priority":"Must (proposed)"}],"git":{"branch":"main","status":"ok","changes":3,"checked":"2026-12-07T03:00:00Z"},
        "tasks":[{"id":"done-1","owner":"Gauss","title":"Done","status":"complete"},{"id":"map-1","owner":"Gauss","title":"Draw the map","status":"active"}]}],
      "events":[{"time":"2026-12-07T02:59:50Z","actor":"c1","peer":"/root","sharedTask":"gAAAAAxyz","delegation":false}],
      "agents":[
        {"id":"root","name":"Project lead","role":"Project lead","workspace":"F:\\Main","active":false,"time":"2026-12-07T02:00:00Z","task":"Plan"},
        {"id":"c1","name":"Gauss","role":"programmer","parent":"root","workspace":"F:\\Main","active":true,"time":"2026-12-07T02:59:50Z","task":"Do map-1 now",
          "history":{"task":"x","summary":"ok","time":"2026-12-07T01:00:00Z","requirements":"R1 R12"}},
        {"id":"c2","name":"Old","role":"student","workspace":"F:\\Main","active":true,"time":"2026-12-07T01:00:00Z","task":""},
        {"id":"agent-9","name":"Ada","role":"designer","workspace":"F:\\Other","active":true,"time":"2026-12-07T02:59:50Z","task":"Ask","request":{"kind":"question","text":"Which color?"}}
      ]};)json";
    const Snapshot s = readSnapshot(file);
    const int64_t now = parseTime("2026-12-07T03:00:05Z");
    auto agent = [](const View& v, const char* id) { for (auto& a : v.agents) if (a.id == id) return a; return Agent{}; };

    View v = buildView(s, "", now);
    CHECK(v.fresh && v.workspace == "F:\\Main" && v.floors.size() == 2 && v.floors[0].name == "Main");
    CHECK(v.agents[0].id == "programmer" && v.agents[0].working.size() == 1);
    CHECK(v.agents[0].working[0]->task == "Draw the map");
    CHECK(v.agents[0].working[0]->statusText(true, true) == "Working on this assignment");
    const auto providers = readSnapshot(R"json({"agents":[
      {"id":"12345678-1234-1234-1234-123456789abc","provider":"claude","state":"finished","action":"Checked the model"},
      {"id":"87654321-1234-1234-1234-123456789abc","provider":"codex","state":"stopped","skills":["arena","pm"]},
      {"id":"agent-1","provider":"claude","active":true,"request":{"kind":"question","text":"Which color?"}}
    ]})json");
    CHECK(providers.sessions.size() == 3);
    CHECK(!providers.sessions[0].codex() && providers.sessions[0].label().find("Claude Code") != std::string::npos);
    CHECK(providers.sessions[0].statusText(true, false) == "Finished the last turn");
    CHECK(providers.sessions[1].codex() && providers.sessions[1].statusText(true, false) == "The last turn was stopped");
    CHECK(providers.sessions[1].skills == (std::vector<std::string>{"arena", "pm"}));
    CHECK(providers.sessions[2].statusText(true, true) == "Waiting for your answer");
    CHECK(providers.sessions[2].statusText(false, false) == "Activity feed disconnected");
    CHECK(v.agents[0].history[0]->requirements.size() == 2);
    // A message in the last 30 seconds puts both sides in the meeting room.
    CHECK(agent(v, "programmer").status == "Collaborating" && agent(v, "programmer").room == 4);
    CHECK(agent(v, "project lead").status == "Collaborating" && agent(v, "project lead").partner == "Programmer Gauss");
    const auto lead = agent(v, "project lead"), programmer = agent(v, "programmer");
    CHECK(lead.supervisors.empty() && lead.reports.size() == 1 && lead.reports[0]->id == "c1");
    CHECK(programmer.reports.empty() && programmer.supervisors.size() == 1 && programmer.supervisors[0]->id == "root");
    CHECK(agent(v, "student").supervisors.empty());
    CHECK(agent(v, "student").status == "No recent activity" && agent(v, "student").room == 3);
    CHECK(agent(v, "github-status").git->changes == 3);
    CHECK(v.records[0].note == "Gauss sent an update to Project lead");
    CHECK(v.tasks[0].id == "map-1");
    CHECK(v.waiting.size() == 1 && v.waiting[0].workspace == "F:\\Other");
    CHECK(agent(buildView(s, "F:\\Other", now), "designer").status == "Awaiting response");
    Snapshot idlePrimary = s;
    for (auto& session : idlePrimary.sessions) if (session.workspace == idlePrimary.primary) session.active = false;
    const View activeFloor = buildView(idlePrimary, "", now);
    CHECK(activeFloor.workspace == "F:\\Other" && agent(activeFloor, "designer").status == "Awaiting response");
    CHECK(buildView(idlePrimary, idlePrimary.primary, now).workspace == idlePrimary.primary);
    CHECK(buildView(idlePrimary, "", now + 10000).workspace == idlePrimary.primary);
    // Ten seconds on, the snapshot is stale and nobody may look busy.
    View stale = buildView(s, "", now + 10000);
    CHECK(!stale.fresh && agent(stale, "programmer").status == "Disconnected" && agent(stale, "programmer").working.empty());
    CHECK(agent(stale, "programmer").supervisors.empty() && agent(stale, "project lead").reports.empty());

    Snapshot nested = s;
    nested.sessions[2].parent = "root"; // Too old to be visible as a live report.
    nested.sessions[3].parent = "c1";   // The next delegate opened a different workspace.
    auto main = buildView(nested, "F:\\Main", now);
    auto other = buildView(nested, "F:\\Other", now);
    CHECK(agent(main, "project lead").reports.size() == 1);
    const auto reports = agent(main, "programmer").reports;
    const auto supervisors = agent(other, "designer").supervisors;
    CHECK(reports.size() == 1 && reports[0]->id == "agent-9");
    CHECK(supervisors.size() == 1 && supervisors[0]->id == "c1");
    nested.sessions[3].parent = "missing";
    CHECK(agent(buildView(nested, "F:\\Other", now), "designer").supervisors.empty());

    using studio::typeFor;
    const int programmerType = typeFor("Video  Programmer"), designerType = typeFor("designer");
    CHECK(programmerType == typeFor("assistant_programmer") && programmerType == typeFor("Programmer"));
    CHECK(typeFor("Github_STATUS") == -1 && typeFor("visual_designer") == typeFor("Visual Designer"));
    namespace fs = std::filesystem;
    auto directory = fs::temp_directory_path() / ("agenthub-studio-test-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(GetTickCount64()));
    CHECK(fs::create_directory(directory));
    auto settingsFile = directory / "badge-settings.json";
    studio::Settings looks;
    looks.load(settingsFile);
    looks.select(programmerType);
    const int original = looks.draft.color;
    looks.draft = {8, 1, 1};
    CHECK(looks.dirty() && looks.save());
    looks.select(designerType);
    looks.draft.color = original;
    CHECK(looks.save());
    looks.select(programmerType);
    looks.reset();
    const studio::BadgeLook partial{8, 0, 0};
    CHECK(looks.draft == partial && looks.notice.find("Designer") != std::string::npos && looks.save());
    studio::Settings disk;
    disk.load(settingsFile);
    CHECK(disk.saved(programmerType) == partial && disk.saved(designerType).color == original);
    looks.draft.color = 9;
    disk.select(designerType);
    disk.draft.color = 9;
    CHECK(disk.save());
    CHECK(!looks.save() && looks.draft.color == 9 && looks.saved(programmerType) == partial);
    looks.cancel();
    CHECK(!looks.dirty());
    looks.reset();
    CHECK(looks.save()); // Still using the current in-memory color selection.
    looks.reset();       // Now sees the designer's updated saved color.
    CHECK(looks.draft.color == original && looks.save());
    disk.load(settingsFile);
    CHECK(disk.saved(programmerType).color == original);
    HANDLE lock = CreateFileW(settingsFile.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(lock != INVALID_HANDLE_VALUE);
    looks.draft.color = 10;
    CHECK(!looks.save() && looks.draft.color == 10 && looks.saved(programmerType).color == original);
    if (lock != INVALID_HANDLE_VALUE) CloseHandle(lock);
    std::ofstream(settingsFile, std::ios::binary | std::ios::trunc) << "damaged";
    looks.load(settingsFile);
    CHECK(looks.saved(designerType).color == 9 && looks.notice.find("last good") != std::string::npos);
    looks.select(programmerType);
    CHECK(looks.readWarning().find("last good") != std::string::npos);
    looks.draft.color = 10;
    CHECK(looks.save());
    CHECK(looks.readWarning().empty());
    size_t backups = 0;
    for (const auto& entry : fs::directory_iterator(directory)) {
        if (entry.path() == settingsFile) continue;
        std::ifstream input(entry.path(), std::ios::binary);
        std::string bytes;
        input >> bytes;
        input.close();
        CHECK(bytes == "damaged");
        ++backups;
        fs::remove(entry.path());
    }
    CHECK(backups == 1);
    fs::remove(settingsFile);
    fs::remove(directory);

    studio::SkillCatalog catalog;
    catalog.load(fs::exists("studio-skills.json") ? fs::path(".") : fs::path(".."));
    size_t skillStatements = 0;
    for (const std::string_view role : {"project-manager", "programmer", "designer", "visual-designer", "student", "github"}) {
        const auto* card = catalog.find(role);
        CHECK(card != nullptr);
        if (card) skillStatements += card->statements.size();
    }
    CHECK(skillStatements == 52 && catalog.find("fallback") == nullptr);
    fs::create_directories(directory / "workspace" / "arena");
    fs::create_directories(directory / "personal" / "arena");
    std::ofstream(directory / "workspace" / "arena" / "SKILL.md", std::ios::binary)
        << "\xef\xbb\xbf---\r\nname: 'arena'\r\ndescription: >-\r\n  Inspect Arena models\r\n  and compare expressions.\r\n---\r\n";
    std::ofstream(directory / "personal" / "arena" / "SKILL.md")
        << "---\nname: arena\ndescription: Personal duplicate\n---\n";
    std::ofstream(directory / "programmer.toml")
        << "name = \"programmer\"\ndescription = \"Build a discrete event model.\"\n";
    auto codexSkills = studio::loadCodexSkills({directory / "missing", directory / "workspace", directory / "personal"});
    CHECK(codexSkills.size() == 1);
    if (!codexSkills.empty()) {
        CHECK(codexSkills.front().name == "arena");
        CHECK(codexSkills.front().description == "Inspect Arena models and compare expressions.");
    }
    CHECK(studio::codexRoleDescription(directory / "programmer.toml") == "Build a discrete event model.");
    std::ofstream(directory / "secret.toml") << "description = \"Use sk-ant-usr01-MADEUP here\"\n";
    std::ofstream(directory / "secret.md") << "---\nname: secret\ndescription: Log in with password=madeup\n---\n";
    CHECK(studio::codexRoleDescription(directory / "secret.toml") == "Use [hidden key] here");
    CHECK(studio::readCodexSkill(directory / "secret.md").description == "Log in with password=[hidden password]");
    fs::remove(directory / "secret.toml");
    fs::remove(directory / "secret.md");
    CHECK(studio::skillValue(" 'the format''s skill' ") == "the format's skill");
    auto flow = studio::preloadSkill("---\r\nname: programmer\r\nskills: [existing]\r\n---\r\nBody\r\n", "agenthub-arena");
    CHECK(flow && *flow == "---\r\nname: programmer\r\nskills: [existing, agenthub-arena]\r\n---\r\nBody\r\n");
    CHECK(!studio::preloadSkill("---\nname: a\nskills: *unsupported\n---\n", "agenthub-arena"));
    const auto claudeAgent = directory / ".claude" / "agents" / "programmer.md";
    fs::create_directories(claudeAgent.parent_path());
    std::ofstream(claudeAgent, std::ios::binary) << "---\nname: programmer\nskills:\n  - existing\n---\nRole body\n";
    if (!codexSkills.empty()) {
        CHECK(studio::enableClaudeSkill(directory, "programmer", codexSkills.front()).starts_with("Enabled "));
        CHECK(studio::enableClaudeSkill(directory, "programmer", codexSkills.front()).starts_with("Enabled "));
    }
    CHECK(studio::readSkillFile(claudeAgent) == "---\nname: programmer\nskills:\n  - existing\n  - agenthub-arena\n---\nRole body\n");
    const auto bridge = directory / ".claude" / "skills" / "agenthub-arena" / "SKILL.md";
    CHECK(studio::readSkillFile(bridge).find("workspace/arena/SKILL.md") != std::string::npos);
    if (!codexSkills.empty()) {
        auto skill = codexSkills.front();
        skill.description = "Say \"go\": C:\\models";
        auto old = studio::readSkillFile(bridge);
        const auto line = old.find("description:");
        old.replace(line, old.find('\n', line) - line, "description: Load the arena skill from its original local source.");
        std::ofstream(bridge, std::ios::binary) << old;
        CHECK(studio::enableClaudeSkill(directory, "programmer", skill).starts_with("Enabled "));
        CHECK(studio::readCodexSkill(bridge).description == skill.description);
        const auto roles = studio::loadClaudeRoles(directory / ".claude" / "agents", studio::loadCodexSkills({directory / ".claude" / "skills"}));
        CHECK(roles.empty());
        std::ofstream(claudeAgent, std::ios::binary) << "---\nname: programmer\ndescription: Builds it.\nskills:\n  - agenthub-arena\n---\nBody\n";
        const auto loaded = studio::loadClaudeRoles(directory / ".claude" / "agents", studio::loadCodexSkills({directory / ".claude" / "skills"}));
        CHECK(loaded.size() == 1 && loaded[0].description == "Builds it." && loaded[0].preloaded == std::vector<std::string>{"agenthub-arena"});
        CHECK(studio::loadClaudeRoles(directory / "missing", {}).empty());
        skill.description = "One\n---\nTwo";
        CHECK(studio::enableClaudeSkill(directory, "programmer", skill).starts_with("Enabled "));
        CHECK(studio::readCodexSkill(bridge).description == "One --- Two");
        auto extra = studio::readSkillFile(bridge);
        extra.insert(extra.find("\n---\n\nRead"), "\nallowed-tools: Read");
        std::ofstream(bridge, std::ios::binary) << extra;
        skill.description = "Changed";
        CHECK(!studio::enableClaudeSkill(directory, "programmer", skill).starts_with("Enabled "));
        CHECK(studio::readSkillFile(bridge) == extra);
        std::ofstream(bridge, std::ios::binary) << "---\nname: agenthub-arena\ndescription: Hand written.\n---\nMine\n";
        CHECK(!studio::enableClaudeSkill(directory, "programmer", skill).starts_with("Enabled "));
        CHECK(studio::readSkillFile(bridge).ends_with("Mine\n"));
    }
    fs::remove(bridge);
    fs::remove(bridge.parent_path());
    fs::remove(bridge.parent_path().parent_path());
    fs::remove(claudeAgent);
    fs::remove(claudeAgent.parent_path());
    fs::remove(claudeAgent.parent_path().parent_path());
    fs::remove(directory / "programmer.toml");
    for (auto scope : {"workspace", "personal"}) {
        fs::remove(directory / scope / "arena" / "SKILL.md");
        fs::remove(directory / scope / "arena");
        fs::remove(directory / scope);
    }
    {
        // AgentHub's own pointer skills are followed to the real skill, and never pointed to again.
        const auto own = directory / "own", more = directory / "more", home = directory / "home", project = directory / "project";
        auto file = [](const fs::path& folder, const std::string& name) { return folder / name / "SKILL.md"; };
        auto put = [](const fs::path& path, const std::string& text) {
            fs::create_directories(path.parent_path());
            std::ofstream(path, std::ios::binary) << text;
        };
        auto real = [&](const fs::path& folder, const std::string& name, const std::string& text) {
            put(file(folder, name), "---\nname: " + name + "\ndescription: " + text + "\n---\nBody\n");
        };
        auto pointerText = [](const std::string& name, const std::string& target) {
            return "---\nname: " + name + "\ndescription: \"Pointer\"\n---\n\nRead this skill file and follow its instructions for the current task:\n\n`" +
                target + "`\n\nResolve any relative references from the original skill's directory.\n";
        };
        auto pointer = [&](const std::string& name, const fs::path& target) { put(file(own, name), pointerText(name, target.generic_string())); };
        auto names = [](const std::vector<studio::CodexSkill>& skills) {
            std::string list;
            for (const auto& skill : skills) list += skill.name + "=" + skill.description + ";";
            return list;
        };

        real(home, "arena", "Home arena");
        real(home, "both", "Home both");
        real(more, "both", "Workspace both");
        real(home, "agenthub-session-summarizer", "Real summarizer");
        real(own, "agenthub-idea-board", "Real ideas");
        real(own, "agenthub-activity-board", "Real activity");
        pointer("agenthub-arena", file(home, "arena"));
        pointer("agenthub-agenthub-arena", file(own, "agenthub-arena"));
        pointer("agenthub-both", file(home, "both"));
        pointer("agenthub-agenthub-session-summarizer", file(home, "agenthub-session-summarizer"));
        pointer("agenthub-gone", file(home, "gone"));
        pointer("agenthub-loop-a", file(own, "agenthub-loop-b"));
        pointer("agenthub-loop-b", file(own, "agenthub-loop-a"));
        put(file(own, "agenthub-unreadable"), pointerText("agenthub-unreadable", "C:/\xff/SKILL.md"));
        // Not followed: a network path, a path from the current folder, and a file that is no skill.
        real(directory, "role", "Not a skill file");
        fs::copy_file(file(directory, "role"), directory / "role.md");
        const auto shared = "//localhost/" + std::string(1, directory.string()[0]) + "$" + file(home, "arena").generic_string().substr(2);
        put(file(own, "agenthub-network"), pointerText("agenthub-network", shared));
        put(file(own, "agenthub-relative"), pointerText("agenthub-relative", fs::relative(file(directory, "role")).generic_string()));
        pointer("agenthub-role", directory / "role.md");
        put(file(own, "agenthub-cut"), "---\nname: agenthub-cut\ndescription: Not AgentHub's text\n---\n\nRead this skill file and follow its instructions for the current task:\n\n`\n");
        std::string windowsLines = pointerText("agenthub-crlf", file(home, "arena").generic_string());
        for (size_t at = 0; (at = windowsLines.find('\n', at)) != std::string::npos; at += 2) windowsLines.insert(at, "\r");
        put(file(own, "agenthub-crlf"), windowsLines);
        put(file(own, "named-by-hand"), pointerText("named-by-hand", file(home, "arena").generic_string()));

        const auto listed = studio::loadCodexSkills({own, more, home}, true);
        CHECK(names(listed) == "agenthub-activity-board=Real activity;agenthub-cut=Not AgentHub's text;agenthub-idea-board=Real ideas;"
            "agenthub-session-summarizer=Real summarizer;arena=Home arena;both=Workspace both;named-by-hand=Pointer;");
        // With only the pointers to find, the real skills are still listed, once.
        CHECK(names(studio::loadCodexSkills({own}, true)) == "agenthub-activity-board=Real activity;agenthub-cut=Not AgentHub's text;agenthub-idea-board=Real ideas;"
            "agenthub-session-summarizer=Real summarizer;arena=Home arena;both=Home both;named-by-hand=Pointer;");

        const auto role = project / ".claude" / "agents" / "programmer.md";
        const auto claude = project / ".claude" / "skills";
        const std::string roleText = "---\nname: programmer\ndescription: Builds it.\n---\nBody\n";
        auto enable = [&](const fs::path& source) { return studio::enableClaudeSkill(project, "programmer", studio::readCodexSkill(source)); };
        put(role, roleText);
        for (const std::string name : {"agenthub-gone", "agenthub-loop-a", "agenthub-unreadable", "agenthub-network", "agenthub-relative", "agenthub-role"})
            CHECK(enable(file(own, name)) == "The source skill or Claude Code role is unavailable.");
        CHECK(studio::readSkillFile(role) == roleText && !fs::exists(claude));
        for (const std::string name : {"agenthub-arena", "agenthub-agenthub-arena", "agenthub-crlf"}) {
            CHECK(enable(file(own, name)) == "Enabled arena for new Claude Code programmer subagents.");
            CHECK(studio::readSkillFile(file(claude, "agenthub-arena")).find("`" + file(home, "arena").generic_string() + "`") != std::string::npos);
        }
        CHECK(enable(file(own, "agenthub-agenthub-session-summarizer")) == "Enabled agenthub-session-summarizer for new Claude Code programmer subagents.");
        CHECK(enable(file(own, "agenthub-idea-board")) == "Enabled agenthub-idea-board for new Claude Code programmer subagents.");
        // The Claude list keeps the pointers, under the names the role preloads.
        const auto claudeList = studio::loadCodexSkills({claude});
        CHECK(names(claudeList) == "agenthub-agenthub-idea-board=Real ideas;agenthub-agenthub-session-summarizer=Real summarizer;agenthub-arena=Home arena;");
        const auto loaded = studio::loadClaudeRoles(role.parent_path(), claudeList);
        CHECK(loaded.size() == 1 && loaded[0].preloaded.size() == 3);
        fs::remove_all(directory);
    }
    CHECK(buildView(Snapshot{}, "", now).agents.empty());

    auto steps = readSteps(R"({"type":"assistant","timestamp":"2026-12-07T03:00:00Z","message":{"content":[{"type":"thinking","thinking":""},{"type":"text","text":"Hi"},{"type":"tool_use","name":"Bash","input":{"command":"ls","description":"List"}}]}})");
    CHECK(steps.size() == 2 && steps[0].kind == Step::Say && steps[0].detail == "Hi" && steps[1].title == "Bash" && steps[1].detail == "ls");
    steps = readSteps(R"({"type":"user","message":{"content":[{"type":"tool_result","is_error":true,"content":[{"type":"text","text":"\u001b[31mNo\u001b[0m file"}]}]}})");
    CHECK(steps.size() == 1 && steps[0].kind == Step::Error && steps[0].detail == "No file");
    steps = readSteps(R"({"type":"response_item","payload":{"type":"function_call","name":"send_message","arguments":"{\"message\":\"gAAAAabc\"}"}})");
    CHECK(steps.size() == 1 && steps[0].kind == Step::Tool && steps[0].detail == "(encrypted)");
    steps = readSteps(R"({"type":"response_item","payload":{"type":"message","role":"assistant","content":[{"type":"output_text","text":"Done"}]}})");
    CHECK(steps.size() == 1 && steps[0].detail == "Done");
    CHECK(readSteps(R"({"type":"response_item","payload":{"type":"reasoning"}})").empty());
    CHECK(readSteps("{broken").empty());

    // R20: the same cases as the watcher's test.
    {
        std::ifstream file("../tests/secret-cases.json", std::ios::binary);
        const Json cases = Json::parse(std::string(std::istreambuf_iterator<char>(file), {}));
        CHECK(cases.array.size() > 60);
        for (auto& c : cases.array) {
            const std::string want = (c["want"].type == Json::Null ? c["text"] : c["want"]).str(), shown = hideSecrets(c["text"].str());
            if (shown != want || hideSecrets(shown) != want) { ++failures; std::cout << "FAIL hiding " << c["name"].str() << ": " << shown << "\n"; }
        }
        std::string slow;  // Takes the rules too long, so it isn't shown.
        while (slow.size() < 1000000) slow += "sk-a-";
        CHECK(hideSecrets(slow + " password: madeup") == "[hidden: AgentHub could not check this text for keys]");

        // Live work hides in every kind of step, before the text is cut.
        const std::string key = "sk-ant-usr01-MADEUPmadeupMADEUPmadeup", cut(590, 'x');
        for (const std::string line : {
            R"({"type":"assistant","message":{"content":[{"type":"text","text":"Use KEY now"}]}})", R"({"type":"user","message":{"content":"Use KEY now"}})",
            R"({"type":"assistant","message":{"content":[{"type":"tool_use","name":"Bash","input":{"command":"Use KEY now"}}]}})",
            R"({"type":"user","message":{"content":[{"type":"tool_result","content":"Use \u001b[31mKEY\u001b[0m now"}]}})",
            R"({"type":"user","message":{"content":[{"type":"tool_result","is_error":true,"content":[{"type":"text","text":"Use KEY now"}]}]}})",
            R"({"type":"response_item","payload":{"type":"message","role":"assistant","content":[{"text":"Use KEY now"}]}})",
            R"({"type":"response_item","payload":{"type":"message","role":"user","content":[{"text":"Use KEY now"}]}})",
            R"({"type":"response_item","payload":{"type":"custom_tool_call","name":"exec","input":"Use KEY now"}})",
            R"({"type":"response_item","payload":{"type":"function_call","name":"exec","arguments":"{\"cmd\":\"Use KEY now\"}"}})",
            R"({"type":"response_item","payload":{"type":"function_call_output","output":"Use KEY now"}})"}) {
            std::string one = line;
            const auto found = readSteps(one.replace(one.find("KEY"), 3, key));
            CHECK(found.size() == 1 && found[0].detail == "Use [hidden key] now");
        }
        const auto long1 = readSteps(R"({"type":"assistant","message":{"content":[{"type":"tool_use","name":"Bash","input":{"command":")" + cut + " " + key + R"("}}]}})");
        CHECK(long1.size() == 1 && long1[0].detail == cut + " [hidden k…");
        const auto other = readSteps(R"({"type":"response_item","payload":{"type":"function_call","name":"login","arguments":"{\"user\":\"a\",\"password\":\"made up\"}"}})");
        CHECK(other.size() == 1 && other[0].detail == R"({"user":"a","password":"[hidden password]"})");
    }

    const Management g = buildManagement(s, now, [](int64_t) { return std::string("T"); });
    testOverview();
    CHECK(g.primary == "Main" && g.metrics[0].value == "45 / 100" && g.metrics[1].value == "50%" && g.metrics[2].value == "50%" && g.metrics[3].value == "50%" && g.metrics[4].value == "1");
    CHECK(g.metrics[0].detail == "Points for the lowest-scoring must-have, R2. This score does not predict success.");
    CHECK(g.tokenTotal == "1,235,567");
    CHECK(g.usage.rows.size() == 3 && g.usage.rows[0].cells[3] == "1,234,567" && g.usage.rows[1].cells[3] == "Unknown" && g.usage.rows[2].cells[0] == "Unattributed");
    CHECK(g.unmet.rows.size() == 1 && g.unmet.rows[0].cells[0] == "R2" && g.requirements.rows.size() == 3);
    CHECK(g.requirements.rows[0].extra.find("Gauss") != std::string::npos);
    CHECK(g.agents.rows.size() == 1 && g.agents.rows[0].cells[2] == "1 / 2" && g.completed == .5f);
    CHECK(g.groups.rows.size() == 2 && g.groups.rows[0].cells[0] == "Draw the map");
    CHECK(grouped(0) == "0" && grouped(999) == "999" && grouped(1000) == "1,000");

    if (argc > 1) {
        std::ifstream in(argv[1], std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        const Snapshot real = readSnapshot(text.str());
        for (auto& f : buildView(real, "", real.updated + 1000).floors) {
            View r = buildView(real, f.path, real.updated + 1000);
            std::cout << f.name << ": " << r.records.size() << " activities, " << r.tasks.size() << " tasks\n";
            for (auto& a : r.agents) std::cout << "  " << a.name << " | " << a.status << " | sessions " << a.members.size() << " | turns " << a.history.size() << "\n";
        }
        // The newest session of each role, as Live work would open it.
        for (auto& f : buildView(real, "", real.updated).floors)
            for (auto& a : buildView(real, f.path, real.updated).agents) {
                if (a.members.empty()) continue;
                LiveLog log;
                log.follow(*a.members[0]);
                std::cout << f.name << " / " << a.members[0]->label() << ": " << log.steps.size() << " steps " << log.problem << "\n";
                for (size_t i = log.steps.size() > 2 ? log.steps.size() - 2 : 0; i < log.steps.size(); ++i)
                    std::cout << "    " << log.steps[i].title << " | " << log.steps[i].detail.substr(0, 90) << "\n";
            }
    }
    // R11 board
    {
        auto idea = [](const std::string& id, const std::string& status) {
            return BoardFile{id + ".json", "{\"schema\":1,\"id\":\"" + id + "\",\"title\":\"T " + id + "\",\"status\":\"" + status +
                "\",\"poster\":{\"persona\":\"\",\"role\":\"programmer\",\"tool\":\"claude\",\"workspace\":\"F:\\\\A\"},"
                "\"posted\":\"2026-12-09T16:10:00Z\",\"notes\":{\"time\":\"2026-12-09T16:10:00Z\",\"status\":\"posted\",\"text\":\"First post.\"}}", false};
        };
        auto pm = [](const std::string& decisions) { return BoardFile{"pm-record.json", "{\"schema\":1,\"decisions\":[" + decisions + "]}", true}; };
        // posterCannotSelect
        Board b = readBoard({idea("a", "selected")}, {}, true);
        CHECK(b.ideas.size() == 1 && b.ideas[0].status == "posted" && b.ideas[0].posterStatus == "posted");
        CHECK(b.ideas[0].notes.size() == 1 && b.ideas[0].poster.tool == "claude" && b.ideas[0].posted > 0);
        CHECK(posterStatus("parked") == "parked" && posterStatus("withdrawn") == "withdrawn" && posterStatus("under review") == "posted");
        // decisionWins
        b = readBoard({idea("a", "parked"), pm("{\"idea\":\"a\",\"status\":\"under review\",\"date\":\"2026-12-09\"}")}, {}, true);
        CHECK(b.ideas[0].status == "under review" && b.ideas[0].posterStatus == "parked" && b.problems.empty());
        b = readBoard({idea("a", "posted"), pm("{\"idea\":\"a\",\"status\":\"selected\",\"requirement\":\"R12\",\"date\":\"2026-12-09\"}")}, {}, true);
        CHECK(b.ideas[0].status == "selected" && b.ideas[0].requirement == "R12" && b.decisions.size() == 1 && b.decisions[0].date > 0);
        // cutFileIsOneProblem
        b = readBoard({idea("good", "posted"), BoardFile{"cut.json", "{\"schema\":1,\"id\":\"cut\",\"title\":\"Half", false}}, {}, true);
        CHECK(b.ideas.size() == 1 && b.problems.size() == 1 && b.problems[0].find("cut.json") != std::string::npos);
        // unknownDecisionReported
        b = readBoard({idea("a", "posted"), pm("{\"idea\":\"nope\",\"status\":\"selected\"}")}, {}, true);
        CHECK(b.problems.size() == 1 && b.problems[0] == "decision for unknown idea nope" && b.ideas[0].status == "posted");
        // The id defaults to the file name.
        b = readBoard({BoardFile{"20261209-x.json", "{\"schema\":1,\"title\":\"X\"}", false}}, {}, true);
        CHECK(b.ideas.size() == 1 && b.ideas[0].id == "20261209-x");
        // toolLabels and watcher problems
        CHECK(toolLabel("claude") == "Claude Code" && toolLabel("codex") == "Codex");
        b = readBoard({}, {"big.json is larger than 16 KB"}, true);
        CHECK(b.present && b.problems.size() == 1 && b.problems[0] == "big.json is larger than 16 KB");
        // pm-record lists
        b = readBoard({BoardFile{"pm-record.json",
            "{\"promotions\":{\"persona\":\"Meitner\",\"role\":\"student\",\"tools\":[\"claude\",\"codex\"],\"from\":\"Student\",\"to\":\"Specialist\",\"existingLead\":false,\"date\":\"2026-12-09\"},"
            "\"leadAppointments\":[{\"initiative\":\"v5\",\"lead\":\"programmer\",\"tools\":[\"claude\"],\"start\":\"2026-12-09\",\"end\":null}]}", true}}, {}, true);
        CHECK(b.promotions.size() == 1 && b.promotions[0].tools.size() == 2 && b.promotions[0].to == "Specialist" && b.promotions[0].date > 0);
        CHECK(b.leads.size() == 1 && b.leads[0].initiative == "v5" && b.leads[0].start > 0 && b.leads[0].end == 0);
    }
    // R11 board in the snapshot
    {
        const std::string snap = R"({"updated":"2026-12-09T20:00:00Z","primaryWorkspace":"F:/A","agents":[],"portfolio":[
            {"path":"F:/A","board":{"present":true,"files":[{"name":"x.json","pm":false,"text":"{\"id\":\"x\",\"title\":\"X\",\"notes\":[{\"text\":\"one\"},{\"text\":\"two\"}]}"}],"problems":[]},
             "roster":[{"tool":"claude","role":"programmer","file":".claude/agents/programmer.md"},{"tool":"codex","role":"programmer-two","file":".codex/agents/programmer-two.toml"}]},
            {"path":"F:/D","board":{"present":false,"files":[],"problems":[]},"roster":[]}]})";
        const Snapshot s = readSnapshot(snap);
        // snapshotCarriesBoard
        CHECK(s.projects.size() == 2 && s.projects[0].board.present && s.projects[0].board.ideas.size() == 1);
        CHECK(!s.projects[0].board.ideas.empty() && s.projects[0].board.ideas[0].notes.size() == 2);
        // missingBoardIsNotAnError
        CHECK(s.projects.size() == 2 && !s.projects[1].board.present && s.projects[1].board.problems.empty());
        // rosterRead
        CHECK(s.projects[0].roster.size() == 2 && s.projects[0].roster[0].tool == "claude" && s.projects[0].roster[1].role == "programmer-two");
        CHECK(s.projects[0].roster[0].workspace == "F:/A" && s.projects[0].roster[0].file == ".claude/agents/programmer.md");
    }
    // R11 teams, ranks, counts and org chart
    {
        const std::vector<RosterEntry> roster{{"F:/A", "claude", "github", ".claude/agents/github.md"}};
        // teamRule
        CHECK(teamFor("Project lead", roster) == Team::MainSessions);
        CHECK(teamFor("project-manager", roster) == Team::ProjectManagement);
        CHECK(teamFor("visual-designer", roster) == Team::DesignStudio);
        CHECK(teamFor("programmer-two", roster) == Team::Engineering);
        CHECK(teamFor("github", roster) == Team::Operations);
        CHECK(teamFor("document-keeper", roster) == Team::Operations);
        CHECK(teamFor("general-purpose", roster) == Team::UnassignedHelpers);
        CHECK(teamFor("mockup", roster) == Team::UnassignedHelpers);
        CHECK(std::string(teamName(Team::MainSessions)) == "Project Management \xC2\xB7 main sessions" && std::string(rankName(Rank::LeadEligible)) == "Lead-eligible");
        // highestRankWins
        std::vector<Promotion> promos(3);
        promos[0].persona = "Meitner"; promos[0].from = "Student"; promos[0].to = "Specialist";
        promos[1].persona = "Meitner"; promos[1].from = "Specialist"; promos[1].to = "Lead-eligible";
        promos[2].role = "designer"; promos[2].existingLead = true;
        CHECK(rankOf("Meitner", promos) == Rank::LeadEligible && rankOf("designer", promos) == Rank::LeadEligible);
        CHECK(rankOf("student", promos) == Rank::Student && rankOf("programmer", promos) == Rank::Specialist);
        // tvCountsMatchSessions, orgChartLeads and helpersAggregated
        Snapshot s;
        s.projects.resize(1);
        s.projects[0].path = "F:/A";
        s.projects[0].board.present = true;
        s.projects[0].roster = roster;
        s.projects[0].board.leads.resize(2);
        s.projects[0].board.leads[0].initiative = "v5"; s.projects[0].board.leads[1].initiative = "R9"; s.projects[0].board.leads[1].end = 5;
        s.projects[0].board.ideas.resize(2);
        s.projects[0].board.ideas[0].status = "posted"; s.projects[0].board.ideas[1].status = "under review";
        const int64_t now = 1000000;
        auto session = [&](const char* role, const char* provider, int64_t age) {
            Session x; x.workspace = "F:/A"; x.role = role; x.name = role; x.provider = provider; x.active = true; x.time = now - age; return x;
        };
        s.sessions = {session("programmer", "claude", 1000), session("programmer", "codex", 1000), session("designer", "codex", 130000),
                      session("general-purpose", "claude", 1000), session("general-purpose", "claude", 2000)};
        // A thinking Claude agent logs nothing for minutes and still counts. Codex keeps two minutes, and a finished agent never counts.
        auto quiet = [&](const char* provider, int64_t age) { return workingNow(session("x", provider, age), now); };
        CHECK(quiet("claude", 15 * 60000 - 1) && !quiet("claude", 15 * 60000) && quiet("codex", 119999) && !quiet("codex", 120000));
        Session done = session("x", "claude", 0); done.active = false;
        CHECK(!workingNow(done, now));
        Snapshot thinking; thinking.updated = now; thinking.sessions = {session("Project lead", "claude", 10 * 60000)};
        const View busy = buildView(thinking, "F:/A", now);
        CHECK(busy.agents.at(0).status == "Working" && busy.floors.at(0).active.size() == 1);
        CHECK(buildView(thinking, "F:/A", now + 5 * 60000).agents.at(0).working.empty());
        auto counts = tvCounts(s, now);
        CHECK(counts.size() == 1 && counts[0].claude == 3 && counts[0].codex == 1 && counts[0].fresh == 1 && counts[0].review == 1 && counts[0].board);
        const OrgChart chart = buildOrgChart(s, now);
        CHECK(chart.leads.size() == 1 && chart.leads[0]->initiative == "v5");
        int helpers = 0, helperWorking = 0, github = 0;
        for (auto& p : chart.people) {
            if (p.team == Team::UnassignedHelpers && p.role == "general-purpose") { ++helpers; helperWorking = p.working; CHECK(p.file.empty()); }
            if (p.role == "github") { ++github; CHECK(p.team == Team::Operations && p.name == "Github" && p.tool == "claude"); }
        }
        CHECK(helpers == 1 && helperWorking == 2 && github == 1);
    }
    // R11 hover tips
    {
        Snapshot s;
        s.projects.resize(2);
        s.projects[0].path = "F:/Sample_Lab"; s.projects[0].board.present = true;
        s.projects[1].path = "F:/Garden_Desk";
        s.projects[0].board.ideas.resize(1);
        s.projects[0].board.ideas[0].status = "posted";
        const int64_t now = 1000000;
        Session a; a.workspace = s.projects[0].path; a.provider = "claude"; a.active = true; a.time = now; a.role = "programmer";
        Session b = a; b.provider = "codex";
        s.sessions = {a, b};
        std::string tip = tvTipText(tvCounts(s, now), s);
        // tvTipPlural, tvTipNoBoard and tvTipToolSplit
        CHECK(tip.rfind("Task board \xC2\xB7 click for the full board\n", 0) == 0);
        CHECK(tip.find("1 new idea \xC2\xB7") != std::string::npos);
        CHECK(tip.find("(1 Claude Code \xC2\xB7 1 Codex)") != std::string::npos);
        CHECK(tip.find("Garden_Desk: 0 working now (0 Claude Code \xC2\xB7 0 Codex) \xC2\xB7 no board yet") != std::string::npos);
        CHECK(tip.find("Garden_Desk") < tip.find("Sample_Lab"));
        s.projects[0].board.ideas.resize(2);
        s.projects[0].board.ideas[1].id = "pick"; s.projects[0].board.ideas[1].title = "Replay"; s.projects[0].board.ideas[1].status = "selected";
        s.projects[0].board.ideas[1].requirement = "R12";
        s.projects[0].board.ideas.push_back(s.projects[0].board.ideas[0]);
        s.projects[0].board.decisions.push_back({"pick", "selected", "R12", "", parseTime("2026-12-09T00:00:00Z")});
        s.projects[0].board.problems.push_back("cut.json is not valid JSON (it may be mid-save)");
        tip = tvTipText(tvCounts(s, now), s);
        CHECK(tip.find("2 new ideas") != std::string::npos);
        CHECK(tip.find("Latest selection: Replay (R12, 2026-12-09)") != std::string::npos);
        CHECK(tip.find("Could not show Sample_Lab: cut.json is not valid JSON") != std::string::npos);
        // orgTip
        OrgChart chart;
        LeadAppointment v5; v5.initiative = "v5"; v5.lead = "programmer";
        chart.leads.push_back(&v5);
        chart.people.push_back({"Programmer", "programmer", "claude", "F:/A", "x", Team::Engineering, Rank::LeadEligible, 2});
        chart.people.push_back({"Programmer", "programmer", "codex", "F:/A", "y", Team::Engineering, Rank::Specialist, 0});
        const std::string org = orgTipText(chart);
        CHECK(org.rfind("Org chart \xC2\xB7 click for the full chart\n", 0) == 0);
        CHECK(org.find("Engineering: 2 (2 working)") != std::string::npos && org.find("Design Studio") == std::string::npos);
        CHECK(org.find("Project Leads: Programmer (v5)") != std::string::npos);
    }
    // R11 full board builders
    {
        Snapshot s;
        s.projects.resize(2);
        s.projects[0].path = "F:/B"; s.projects[1].path = "F:/A";
        const int64_t now = 1000000;
        auto session = [&](const char* ws, const char* role) { Session x; x.workspace = ws; x.role = role; x.provider = "codex"; x.active = true; x.time = now; return x; };
        s.sessions = {session("F:/B", "designer"), session("F:/A", "programmer"), session("F:/B", "programmer"), session("F:/A", "designer"), session("F:/A", "designer")};
        s.sessions.push_back(session("F:/A", "student")); s.sessions.back().active = false;   // not working: no group
        s.projects[1].tasks.push_back({"t1", "Designer", "Draw", "complete", "designer", ""});
        s.projects[1].tasks.push_back({"t2", "Designer", "Draw more", "assigned", "designer", ""});
        // projectBoardGroups
        auto groups = projectBoard(s, now);
        CHECK(groups.size() == 4);
        if (groups.size() == 4) {
            CHECK(groups[0].app == "F:/A" && groups[0].team == Team::DesignStudio && groups[0].people.size() == 2 && groups[0].openTasks.size() == 1);
            CHECK(groups[1].app == "F:/A" && groups[1].team == Team::Engineering);
            CHECK(groups[2].app == "F:/B" && groups[2].team == Team::DesignStudio && groups[3].team == Team::Engineering);
        }
        Idea proposal{.id="preview", .status="selected", .requirement="R11"};
        Project project;
        project.tasks = {
            {.title="R11 legacy task", .status="complete"},
            {.title="R110 unrelated task", .status="complete"},
            {.status="in progress", .idea="preview"},
            {.title="R11 same requirement, different idea", .status="complete", .idea="other"}
        };
        CHECK(ideaProgress(proposal, project).starts_with("Work in progress") &&
              ideaProgress(proposal, project).find("1/2") != std::string::npos);
        project.tasks[2].status = "complete";
        project.deliveries.push_back({.status="Ready for customer review",
                                     .parts={{.kind="requirement", .id="R11"}}});
        CHECK(ideaProgress(proposal, project).starts_with("Delivery awaiting your review"));
        proposal.status = "completed";
        CHECK(ideaProgress(proposal, project).empty());
        // ideaBoardOrder
        s.projects[0].board.ideas.resize(4);
        s.projects[0].board.ideas[0].title = "posted new"; s.projects[0].board.ideas[0].status = "posted"; s.projects[0].board.ideas[0].updated = 9;
        s.projects[0].board.ideas[1].title = "picked"; s.projects[0].board.ideas[1].status = "selected"; s.projects[0].board.ideas[1].updated = 1;
        s.projects[0].board.ideas[2].title = "parked"; s.projects[0].board.ideas[2].status = "parked"; s.projects[0].board.ideas[2].updated = 20;
        s.projects[0].board.ideas[3].title = "posted old"; s.projects[0].board.ideas[3].status = "posted"; s.projects[0].board.ideas[3].updated = 2;
        auto ideas = ideaBoard(s);
        CHECK(ideas.size() == 4 && ideas[0]->title == "picked" && ideas[1]->title == "posted new" && ideas[2]->title == "posted old" && ideas[3]->title == "parked");
        // ideaByline: app, role and persona, tool, status, requirement and the day it was posted
        Idea idea;
        idea.app = "F:/Sample_Lab"; idea.status = "selected"; idea.requirement = "R12"; idea.posted = 1796800000000;   // 2026-12-09 07:06 UTC
        idea.poster = {"Meitner", "student", "codex", "F:/Sample_Lab"};
        CHECK(ideaByline(idea) == "Sample_Lab \xC2\xB7 student (Meitner) \xC2\xB7 Codex \xC2\xB7 selected \xC2\xB7 R12 \xC2\xB7 posted 2026-12-09");
        idea.poster.persona.clear(); idea.requirement.clear(); idea.posted = 0; idea.app.clear();
        CHECK(ideaByline(idea) == "Sample_Lab \xC2\xB7 student \xC2\xB7 Codex \xC2\xB7 selected");
    }
    // R13 idea board: sections, completed ideas and promotion notes
    {
        auto idea = [](const std::string& id, const std::string& status, const std::string& updated = "2026-12-01", const std::string& more = "") {
            return BoardFile{id + ".json", "{\"id\":\"" + id + "\",\"title\":\"" + id + "\",\"status\":\"" + status + "\",\"updated\":\"" + updated + "\"" + more + "}"};
        };
        auto pm = [](const std::string& json) { return BoardFile{"pm-record.json", json, true}; };
        // Only the Project Manager completes an idea. The newest decision wins; on one day, the later entry. Neither is lost.
        Board b = readBoard({idea("a", "completed"), idea("b", "posted"), idea("c", "posted"), idea("d", "posted"), pm(R"({"decisions":[
            {"idea":"b","status":"completed","date":"2026-12-20"},{"idea":"b","status":"selected","requirement":"R12","date":"2026-12-10"},
            {"idea":"c","status":"selected","date":"2026-12-10T22:00:00Z"},{"idea":"c","status":"completed","date":"2026-12-10"},
            {"idea":"d","status":"completed","date":"2026-12-10"},{"idea":"d","status":"selected","date":"2026-12-11"}]})")}, {}, true);
        CHECK(b.ideas[0].status == "posted" && b.ideas[1].status == "completed" && b.ideas[1].requirement == "R12" && b.ideas[2].status == "completed" && b.ideas[3].status == "selected");
        CHECK(b.decisions.size() == 6 && b.problems.empty() && boardDay(b.ideas[1].decided) == "2026-12-20");

        Snapshot s;
        s.projects.resize(2);
        s.projects[0].path = "F:/A"; s.projects[1].path = "F:/B";
        s.projects[0].board = readBoard({idea("posted", "posted"), idea("withdrawn", "withdrawn", "2026-12-09"), idea("parked", "parked", "2026-12-08"), idea("old", "posted", "2026-12-07"),
            idea("new", "posted"), idea("no", "posted"), idea("picked", "posted"), idea("review", "posted"), pm(R"({"decisions":[
            {"idea":"old","status":"completed","date":"2026-12-02"},{"idea":"new","status":"selected","requirement":"R9","date":"2026-12-01"},{"idea":"new","status":"completed","date":"2026-12-05"},
            {"idea":"no","status":"not selected","date":"2026-12-05"},{"idea":"picked","status":"selected","date":"2026-11-05"},{"idea":"review","status":"under review","date":"2026-12-05"}],
            "promotions":[{"persona":"Ada","role":"student","from":"Student","to":"Specialist","idea":"new","date":"2026-12-01"},{"persona":"","role":"visual-designer","from":"Specialist","to":"Lead-eligible","idea":"elsewhere","date":"2025-02-28"},
                          {"persona":"Cy","from":"Student","to":"Specialist","idea":null}]})")}, {}, true);
        s.projects[1].board = readBoard({idea("elsewhere", "posted", "2026-01-01"), idea("new", "posted", "2026-01-01")}, {}, true);
        auto ids = [&] { std::string out; for (auto* i : ideaBoard(s)) out += i->id + std::to_string(int(ideaSection(*i))) + " "; return out; };
        CHECK(ids() == "picked0 review0 posted0 elsewhere0 new0 parked0 new1 old1 withdrawn2 no2 ");
        const auto counts = tvCounts(s, 0);
        CHECK(counts[0].fresh == 1 && counts[0].review == 1 && counts[1].fresh == 2);
        CHECK(tvTipText(counts, s).find("Latest selection: new (R9, 2026-12-01)") != std::string::npos);   // Finished since, but still the last one selected.

        // Promotions, by idea id. An id used in two apps means the one in the promotion's own app.
        const int64_t now = parseTime("2026-12-11T00:00:00Z");
        auto& ours = s.projects[0].board;
        const auto mine = ideaPromotions(s, ours.ideas[4]), other = ideaPromotions(s, s.projects[1].board.ideas[0]);
        CHECK(mine.size() == 1 && promotionText(*mine[0], now) == "Promotion: Ada: Student to Specialist, Dec 1" && promotedRank(*mine[0]) == Rank::Specialist);
        CHECK(other.size() == 1 && promotionText(*other[0], now) == "Promotion: Visual Designer: Specialist to Lead-eligible, Feb 28, 2025" && promotedRank(*other[0]) == Rank::LeadEligible);
        CHECK(ideaPromotions(s, ours.ideas[0]).empty() && ideaPromotions(s, s.projects[1].board.ideas[1]).empty());
        CHECK(promotionText(ours.promotions[2], now) == "Promotion: Cy: Student to Specialist");
        Promotion odd;   // An impossible date must not crash the board.
        odd.persona = "Di"; odd.to = "Specialist"; odd.date = parseTime("9999-99-99T00:00:00Z");
        CHECK(promotionText(odd, now).starts_with("Promotion: Di: Specialist, "));
    }
    // R14 team ideas
    {
        Snapshot s;
        s.projects.resize(1);
        auto team = [](const std::string& id, const std::string& contributors) {
            return BoardFile{id + ".json", "{\"id\":\"" + id + "\",\"app\":\"F:/Sample_App\",\"status\":\"posted\",\"posted\":\"2026-12-10\",\"poster\":{\"persona\":\"Ada\",\"role\":\"programmer\",\"tool\":\"claude\"},\"contributors\":" + contributors + "}"};
        };
        s.projects[0].board = readBoard({team("pair", R"([{"persona":"Ada","role":"programmer","tool":"claude"},{"persona":"Ben","role":"designer","tool":"codex"},"junk",{"persona":""}])"),
            team("one", R"({"role":"student","tool":"codex"})"), team("solo", "[]"), team("done", R"([{"persona":"Ada"}])"), BoardFile{"pm-record.json", R"({"decisions":[{"idea":"done","status":"completed"}]})", true}}, {}, true);
        auto& ideas = s.projects[0].board.ideas;
        CHECK(ideas[0].contributors.size() == 2 && ideas[1].contributors.size() == 1 && ideas[2].contributors.empty());
        CHECK(ideaByline(ideas[0]) == "Sample_App \xC2\xB7 team idea \xC2\xB7 posted \xC2\xB7 posted 2026-12-10");
        CHECK(contributorsText(ideas[0]) == "Contributors: Ada (programmer, Claude Code), Ben (designer, Codex)");
        CHECK(contributorsText(ideas[1]) == "Contributors: Student (Codex)" && contributorsText(ideas[3]) == "Contributors: Ada");
        CHECK(ideaByline(ideas[2]) == "Sample_App \xC2\xB7 programmer (Ada) \xC2\xB7 Claude Code \xC2\xB7 posted \xC2\xB7 posted 2026-12-10");
        const auto open = openTeamIdeas(s);
        CHECK(open.size() == 2 && open[0]->id == "pair" && open[1]->id == "one");
    }
    // R13 offices for promoted agents
    {
        Board b = readBoard({BoardFile{"pm-record.json", R"({"promotions":[{"persona":"Erlang","role":"student","workspace":"F:/A"},{"persona":"","role":"designer","workspace":"F:/A","title":"Lead Designer"},{"persona":"Head Keeper","role":"keeper","workspace":"F:/A"}],
            "employees":[{"number":9,"roles":["head-keeper","keeper"]}],
            "offices":[{"agent":"ERLANG","workspace":"F:/A","beside":"Engineering","date":"2026-12-12"},{"agent":"erlang","workspace":"F:/A","beside":"Operations","date":"2026-12-11"},{"agent":"erlang","workspace":"F:/B","beside":"Operations","date":"2026-12-11"},
                       {"agent":"designer","workspace":"F:/A","beside":"Engineering","date":"2026-12-11"},{"agent":"designer","workspace":"F:/B","beside":"Engineering","date":"2026-12-11"},
                       {"agent":"keeper","workspace":"F:/A","beside":"Engineering","date":"2026-12-11"},{"agent":"student","workspace":"F:/A","beside":"Engineering","date":"2026-12-11"},{"agent":"ada","workspace":"F:/A","beside":"Engineering","date":"2026-12-11"}]})", true}}, {}, true);
        CHECK(b.offices.size() == 8 && b.problems.empty());
        Snapshot apps;
        for (auto app : {"F:/A", "F:/B"}) {
            Project p;
            p.path = app;
            for (auto file : {"Erlang", "designer", "keeper", "ben"}) p.roster.push_back({app, "claude", file, ""});
            apps.projects.push_back(p);
        }
        std::vector<std::string> problems;
        std::string found;
        for (auto& o : promotedOffices(apps, b, "F:/A", problems)) found += o.agent + "," + o.name + "," + o.workspace + "," + o.beside + "," + boardDay(o.date) + "\n";
        CHECK(found == "erlang,Erlang,F:/A,Engineering,2026-12-12\ndesigner,Lead Designer,F:/A,Engineering,2026-12-11\nkeeper,Head Keeper,F:/A,Engineering,2026-12-11\n");
        // Only the board's own app (F:/A) gets offices. Erlang's promotion from student does not promote the student role.
        CHECK((problems == std::vector<std::string>{"office for Erlang, because it is for F:/B, another app", "office for Designer, because it is for F:/B, another app",
                                                    "office for Student, who has no promotion in this app's board", "office for Ada, who has no promotion in this app's board"}));
        // A malformed record is a problem to see, and the rest of the file still counts.
        b = readBoard({BoardFile{"pm-record.json", R"({"offices":["x",{"agent":"ada","workspace":"F:/A","beside":"Engineering","date":"soon"},{"agent":7},{"agent":"ben","workspace":"F:/A","beside":"Engineering","date":"2026-12-11"}],"promotions":[{"persona":"Ben","workspace":"F:/A"}]})", true}}, {}, true);
        CHECK(b.offices.size() == 1 && b.problems.size() == 3 && b.problems[1] == "office record 2, which needs an agent, a workspace, a room to go beside and a date");
        CHECK(promotedOffices(apps, b, "F:/A", problems).size() == 1);
        // Another spelling of this app's folder is this app. An agent written differently from its file would be given an empty office.
        b = readBoard({BoardFile{"pm-record.json", R"({"promotions":[{"persona":"Erlang","workspace":"F:/A"},{"persona":"Head Keeper","workspace":"f:/a/"}],"employees":[{"number":9,"roles":["head-keeper","keeper"]}],
            "offices":[{"agent":"erlang","workspace":"f:\\a\\","beside":"Engineering","date":"2026-12-11"},{"agent":"head-keeper","workspace":"F:/A","beside":"Engineering","date":"2026-12-11"}]})", true}}, {}, true);
        problems.clear();
        const auto respelled = promotedOffices(apps, b, "F:/A", problems);
        CHECK(respelled.size() == 1 && respelled[0].agent == "erlang" && respelled[0].workspace == "F:/A");
        CHECK((problems == std::vector<std::string>{"office for Head Keeper, because F:/A has no agent file called head-keeper"}));
        b = readBoard({BoardFile{"pm-record.json", R"({"offices":"none"})", true}}, {}, true);
        CHECK(b.problems.size() == 1 && b.offices.empty());
        b = readBoard({BoardFile{"pm-record.json", R"({"offices":null})", true}}, {}, true);
        CHECK(b.problems.empty());
    }
    // One app is one folder, however it is spelled.
    {
        CHECK(appKey("F:\\My_App") == appKey("f:/my_app/") && appKey("F:\\My_App\\\\") == appKey("F:\\My_App") && appKey("F:\\My-App") != appKey("F:\\My_App") && appKey("").empty());
        CHECK(appKey("C:\\\xC3\x89t\xC3\xA9") == appKey("c:/\xC3\xA9T\xC3\x89") && appKey("C:\\\xC3\x89t\xC3\xA9") != appKey("C:\\Ete"));
        const std::string pm = R"({\"promotions\":[{\"persona\":\"Ada\",\"role\":\"student\",\"workspace\":\"f:/one/\",\"to\":\"Specialist\"}],\"offices\":[{\"agent\":\"ada\",\"workspace\":\"F:\\\\ONE\",\"beside\":\"Engineering\",\"date\":\"2026-12-11\"}]})";
        const std::string files = R"("tasks":[{"id":"t1","owner":"Ada","title":"Fit","status":"awaiting customer"}],"openQuestions":["R1?"],"hasLedger":true,"roster":[{"tool":"claude","role":"ada","file":"a"}],"board":{"present":true,"files":[{"name":"pm-record.json","pm":true,"text":")" + pm + R"("},{"name":"i.json","text":"{\"id\":\"i\",\"app\":\"f:/one\",\"status\":\"posted\"}"}]})";
        auto session = [](const std::string& id, const std::string& role, const std::string& path, const std::string& more = "") {
            return R"({"id":")" + id + R"(","role":")" + role + R"(","name":")" + role + R"(","provider":"claude","active":true,"state":"working","time":"2026-12-11T19:30:00Z","workspace":")" + path + "\"" + more + "}";
        };
        // As an older watcher writes it: the folder twice, and one Claude session read once for each.
        const Snapshot s = readSnapshot(R"({"waitingVersion":1,"updated":"2026-12-11T19:30:00Z","primaryWorkspace":"F:\\One","portfolio":[{"path":"F:\\One",)" + files + R"(},{"path":"f:/one",)" + files + R"(},{"path":"F:\\Two"}],"agents":[)" +
            session("a", "ada", R"(F:\\One)", R"(,"request":{"kind":"question","text":"Red?"})") + "," + session("a", "ada", "f:/one", R"(,"request":{"kind":"question","text":"Red?"})") + "," + session("b", "designer", R"(f:\\one\\)") + "," + session("c", "ada", "F:/Two") + "]}");
        const int64_t now = s.updated;
        CHECK(s.projects.size() == 2 && s.sessions.size() == 3 && s.sessions[1].workspace == "F:\\One" && s.sessions[2].workspace == "F:\\Two");
        const View v = buildView(s, "f:/ONE/", now);
        CHECK(v.workspace == "F:\\One" && v.floors.size() == 2 && v.floors[0].path == "F:\\One" && v.floors[0].name == "One" && v.floors[0].active.size() == 2 && v.agents.size() == 2);
        std::vector<std::string> problems;
        const auto offices = promotedOffices(s, s.projects[0].board, s.projects[0].path, problems);
        CHECK(offices.size() == 1 && offices[0].workspace == "F:\\One" && problems.empty());
        // The banner, boards, org chart and statistics count the app and its sessions once.
        CHECK(waitBanner(buildWaitList(s), "", now) == "4 recorded items need your answer: 2 questions, 1 assignment, 1 idea");
        const auto tv = tvCounts(s, now);
        CHECK(tv.size() == 2 && tv[0].claude == 2 && tv[0].fresh == 1 && tv[1].claude == 1 && ideaBoard(s).size() == 1 && ideaByline(*ideaBoard(s)[0]).starts_with("One "));
        int adas = 0;
        for (auto& p : buildOrgChart(s, now).people) if (p.name == "Ada") { ++adas; CHECK(p.workspace == "F:\\One" && p.working == 1 && p.history.size() == 1); }
        CHECK(adas == 1);
        // The activity log keeps old lines as they were written: two spellings of one agent are one row with both stretches of work.
        const auto log = readLog(R"({"time":"2026-12-11T15:00:00Z","agent":"","session":"","state":"on"}
{"time":"2026-12-11T15:00:00Z","agent":"f:\\one|designer","session":"b","state":"busy"}
{"time":"2026-12-11T15:30:00Z","agent":"f:\\one|designer","session":"b","state":"idle"}
{"time":"2026-12-11T16:00:00Z","agent":"F:\\One|designer","session":"b","state":"busy"}
{"time":"2026-12-11T16:30:00Z","agent":"F:\\One|designer","session":"b","state":"idle"})");
        auto same = log;
        for (auto& line : same) if (!line.agent.empty()) line.agent = "F:\\One|designer";
        const auto mixed = statsPage(s, log, StatsWindow::Today, now, false), plain = statsPage(s, same, StatsWindow::Today, now, false);
        CHECK(mixed.rows.size() == 3 && mixed.rows.size() == plain.rows.size());
        for (size_t i = 0; i < mixed.rows.size(); ++i) for (size_t c = 0; c < std::size(mixed.rows[i].cells); ++c) CHECK(mixed.rows[i].cells[c].share == plain.rows[i].cells[c].share);
    }
    // R13 revision 4 acceptance step: an office and its promotion belong to the app whose board records them.
    {
        Snapshot s;
        s.projects.resize(2);
        auto& hub = s.projects[0]; auto& sim = s.projects[1];
        hub.path = "F:\\Maple_Office"; sim.path = "F:\\Sample_Lab";
        for (auto file : {"ada", "hopper", "turing"}) hub.roster.push_back({hub.path, "claude", file, ""});
        for (auto file : {"hopper", "turing"}) sim.roster.push_back({sim.path, "claude", file, ""});
        sim.board = readBoard({BoardFile{"pm-record.json", R"({"promotions":[{"persona":"Hopper","role":"student","workspace":"F:\\Sample_Lab","from":"Student","to":"Specialist","date":"2026-12-11"}]})", true}}, {}, true);
        hub.board = readBoard({BoardFile{"pm-record.json", R"({"promotions":[
              {"persona":"Ada","role":"student","workspace":"F:\\Maple_Office","from":"Student","to":"Specialist","date":"2026-12-01"},
              {"persona":"Turing","role":"student","workspace":"F:\\Sample_Lab","from":"Student","to":"Specialist","date":"2026-12-11"}],
            "offices":[{"agent":"ada","workspace":"F:\\Maple_Office","beside":"Engineering","date":"2026-12-11"},
                       {"agent":"turing","workspace":"F:\\Sample_Lab","beside":"Engineering","date":"2026-12-11"},
                       {"agent":"hopper","workspace":"F:\\Maple_Office","beside":"Engineering","date":"2026-12-11"},
                       {"agent":"turing","workspace":"F:\\Maple_Office","beside":"Engineering","date":"2026-12-11"}]})", true}}, {}, true);
        CHECK(hub.board.problems.empty());
        const auto offices = promotedOffices(s, hub.board, hub.path, hub.board.problems);
        // Ada's AgentHub office is still drawn; nothing else is.
        CHECK(offices.size() == 1 && offices[0].agent == "ada" && offices[0].name == "Ada" && offices[0].workspace == hub.path);
        // The office for a SimulationDev agent, the one for Hopper (promoted only in SimulationDev's board),
        // and one whose promotion in this board names SimulationDev are all listed as board problems.
        CHECK((hub.board.problems == std::vector<std::string>{"office for Turing, because it is for F:\\Sample_Lab, another app",
                                                              "office for Hopper, who has no promotion in this app's board",
                                                              "office for Turing, whose promotion is not for this app"}));
        CHECK(tvTipText(tvCounts(s, 0), s).find("Could not show Maple_Office: office for Hopper, who has no promotion in this app's board") != std::string::npos);
    }
    // A promoted role's title: shown as its name, while its team, badge and other roles stay as they were
    {
        Snapshot s;
        s.projects.resize(2);
        s.projects[0].path = "F:/A"; s.projects[1].path = "F:/B";
        s.projects[0].roster = {{"F:/A", "claude", "visual-designer", "a1"}, {"F:/A", "claude", "designer", "a2"}};
        s.projects[1].roster = {{"F:/B", "codex", "visual-designer", "b1"}};
        s.projects[0].board = readBoard({{"pm-record.json", R"({"promotions":[{"persona":"","role":"visual-designer","workspace":"","from":"Specialist","to":"Lead-eligible","date":"2026-12-11","title":"Lead Visual Designer"}]})", true}}, {}, true);
        auto titled = [&] { int n = 0; for (auto& p : buildOrgChart(s, 0).people) if (p.name == "Lead Visual Designer") { ++n; CHECK(p.team == Team::DesignStudio && p.rank == Rank::LeadEligible && p.history.size() == 1); } return n; };
        CHECK(titled() == 2);
        for (auto& p : buildOrgChart(s, 0).people) if (p.role == "designer") CHECK(p.name == "Designer" && p.rank == Rank::Specialist);
        Session x; x.workspace = "F:/B"; x.role = "visual-designer";
        s.sessions = {x};
        const auto floor = groupAgents(s, "F:/B", false, 0);
        CHECK(floor.size() == 1 && floor[0].name == "Lead Visual Designer" && floor[0].room == 1 && studio::typeFor(floor[0].id) == studio::typeFor("visual-designer"));
        s.projects[0].board.promotions[0].workspace = "F:/A";   // only in the app it names
        CHECK(titled() == 1 && groupAgents(s, "F:/B", false, 0)[0].name == "Visual-designer");
    }
    // Nicknames are not people: only an agent's own role makes it the promoted agent. Titles come before names.
    {
        const Snapshot s = readSnapshot(R"json({"portfolio":[{"path":"F:/A","tasks":[{"id":"t","owner":"Meitner","title":"A task","status":"active"}],"board":{"present":true,"files":[{"name":"pm-record.json","pm":true,
          "text":"{\"promotions\":[{\"persona\":\"Meitner\",\"role\":\"student\",\"specialization\":\"programmer\",\"to\":\"Specialist\"},{\"persona\":\"Head Keeper\",\"specialization\":\"head-keeper\"}],\"employees\":[{\"number\":5,\"roles\":[\"student\"]},{\"number\":12,\"roles\":[\"meitner\",\"old-meitner\"]}]}"}]}}],
          "agents":[{"id":"1","name":"Meitner","role":"student","workspace":"F:/A"},{"id":"2","name":"Euler","role":"meitner","workspace":"F:/A"},
                    {"id":"3","name":"Hilbert","role":"programmer-two","workspace":"F:/A"},{"id":"4","name":"Head-Keeper","role":"head-keeper","workspace":"F:/A"}]})json");
        CHECK(s.sessions[0].name == "student" && s.sessions[0].task == "Assignment details unavailable" && s.sessions[2].name == "Hilbert");
        CHECK(titleAndName(s, s.sessions[0]) == "Student" && titleAndName(s, s.sessions[1]) == "Programmer Meitner");
        CHECK(titleAndName(s, s.sessions[2]) == "Programmer two Hilbert" && titleAndName(s, s.sessions[3]) == "Head Keeper");
        for (auto& a : groupAgents(s, "F:/A", false, 0)) {
            if (a.id == "student") CHECK(a.name == "Student" && a.person.empty() && a.number == 5 && a.badge == "student");
            if (a.id == "meitner") CHECK(a.name == "Programmer Meitner" && a.title == "Programmer" && a.person == "Meitner" && a.number == 12 && a.badge == "programmer" && a.room == 2);
            if (a.id == "programmer-two") CHECK(a.name == "Programmer-two" && a.person == "Hilbert" && a.number == 0);
            if (a.id == "head-keeper") CHECK(a.name == "Head Keeper" && a.person.empty());
        }
        CHECK(employeeNumber(s, "Old meitner") == 12);
    }
    // R11 org chart filters and promoted personas
    {
        Snapshot s;
        s.projects.resize(2);
        s.projects[0].path = "F:/A"; s.projects[1].path = "F:/B";
        s.projects[0].roster = {{"F:/A", "claude", "programmer", "a1"}, {"F:/A", "codex", "programmer", "a2"}, {"F:/A", "codex", "designer", "a3"}};
        s.projects[1].roster = {{"F:/B", "codex", "programmer", "b1"}, {"F:/B", "claude", "designer", "b2"}};
        Promotion p;
        p.persona = "Meitner"; p.role = "student"; p.workspace = "F:/A"; p.from = "Student"; p.to = "Specialist"; p.specialization = "designer"; p.tools = {"codex"};
        s.projects[0].board.promotions.push_back(p);
        const OrgChart chart = buildOrgChart(s, 1000000);
        // orgFilter
        auto picked = filterOrg(chart, "F:/A", "codex");
        CHECK(picked.size() == 3);
        for (auto* o : picked) CHECK(o->workspace == "F:/A" && o->tool == "codex");
        CHECK(filterOrg(chart, "", "").size() == chart.people.size() && filterOrg(chart, "F:/B", "").size() == 2);
        // orgPromotedPersonPlaced
        const OrgPerson* meitner = nullptr;
        for (auto& o : chart.people) if (o.name == "Meitner") meitner = &o;
        CHECK(meitner && meitner->team == Team::DesignStudio && meitner->rank == Rank::Specialist && meitner->history.size() == 1);
        // orgPersonaFileMerged: the persona's own agent file is the same person, not a second Operations entry
        s.projects[0].roster.push_back({"F:/A", "codex", "meitner", ".codex/agents/meitner.toml"});
        Session x; x.workspace = "F:/A"; x.role = "meitner"; x.name = "Euler"; x.provider = "codex"; x.active = true; x.time = 1000000;
        s.sessions.push_back(x);
        const OrgChart merged = buildOrgChart(s, 1000000);
        int count = 0;
        const OrgPerson* m = nullptr;
        for (auto& o : merged.people) if (o.name == "Meitner" || o.role == "meitner") { ++count; m = &o; }
        CHECK(count == 1);
        CHECK(m && m->name == "Meitner" && m->team == Team::DesignStudio && m->rank == Rank::Specialist && m->working == 1 &&
              m->history.size() == 1 && m->file == ".codex/agents/meitner.toml");
        // orgPersonaInOtherApp: the persona's file in an app other than the promotion's is still that persona
        s.projects[1].roster.push_back({"F:/B", "codex", "meitner", ".codex/agents/meitner.toml"});
        const OrgChart both = buildOrgChart(s, 1000000);
        count = 0;
        for (auto& o : both.people)
            if (o.name == "Meitner" || o.role == "meitner") {
                ++count;
                CHECK(o.file == ".codex/agents/meitner.toml" && o.team == Team::DesignStudio && o.rank == Rank::Specialist && o.history.size() == 1);
            }
        CHECK(count == 2);
        s.projects[0].roster.pop_back();   // now only F:/B has the persona file
        const OrgChart onlyB = buildOrgChart(s, 1000000);
        count = 0; m = nullptr;
        for (auto& o : onlyB.people) if (o.name == "Meitner" || o.role == "meitner") { ++count; m = &o; }
        CHECK(count == 1);
        CHECK(m && m->workspace == "F:/B" && m->team == Team::DesignStudio && m->history.size() == 1);
    }
    // R12 agent stats. Every expected value is worked by hand.
    {
        TIME_ZONE_INFORMATION montreal{};
        montreal.Bias = 300;
        montreal.StandardDate = {0, 11, 0, 1, 2, 0, 0, 0};   // First Sunday of November.
        montreal.DaylightDate = {0, 3, 0, 2, 2, 0, 0, 0};    // Second Sunday of March.
        montreal.DaylightBias = -60;
        // Formats: each share on its own, halves up; times to the minute, or to the second under 10 minutes.
        CHECK(shareText(0, 80) == "0%" && shareText(80, 80) == "100%" && shareText(1, 0) == "—");
        CHECK(shareText(5, 80) == "6.3%" && shareText(25, 80) == "31.3%" && shareText(50, 80) == "62.5%" && shareText(10, 600) == "1.7%");
        CHECK(shareText(1, 100000) == "0.0%" && shareText(99999, 100000) == "100.0%");
        CHECK(lengthText(0) == "0 min" && lengthText(40000) == "40 s" && lengthText(90000) == "1 min 30 s" && lengthText(599000) == "9 min 59 s");
        CHECK(lengthText(629000) == "10 min" && lengthText(630000) == "11 min" && lengthText(3599700) == "1 h" && lengthText(52200000) == "14 h 30 min");
        // A half-written or unreadable line is skipped.
        CHECK(readLog("{\"time\":\"2026-12-09T05:00:00Z\",\"agent\":\"\",\"session\":\"\",\"state\":\"on\"}\r\nnot json\n\n{\"time\":\"\",\"state\":\"on\"}\n{\"time\":\"2026-12-09T05").size() == 1);

        using Log = std::vector<LogLine>;
        const int64_t day = parseTime("2026-12-09T05:00:00Z");   // Midnight in Montreal.
        auto m = [&](int minutes) { return day + minutes * 60000LL; };
        const std::string P = "F:/A|programmer", D = "F:/A|designer";
        Snapshot s;
        s.updated = m(100);
        auto agent = [&](const char* app, const char* role, const char* name = "", const char* tool = "claude") {
            Session x;
            x.workspace = app; x.role = role; x.name = *name ? name : role; x.provider = tool;
            s.sessions.push_back(x);
        };
        agent("F:/A", "programmer");
        auto page = [&](const Log& log, StatsWindow w = StatsWindow::Today) { return statsPage(s, log, w, s.updated, false, &montreal); };
        auto find = [](const StatsPage& p, const std::string& name, const std::string& app = "A") {
            for (auto& r : p.rows) if (r.agent == name && r.app == app) return r;
            return StatsRow{};
        };
        auto spent = [](const StatsRow& r, int busy, int waiting, int blocked, int unknown) {
            return r.spent == std::array<int64_t, 4>{busy * 60000LL, waiting * 60000LL, blocked * 60000LL, unknown * 60000LL} && r.to - r.from == (busy + waiting + blocked + unknown) * 60000LL;
        };
        const Log listed{{m(-60), "", "", "on", {}}, {m(-60), P, "", "tasks", {}}}, unlisted{{m(-60), "", "", "on", {}}, {m(-60), P, "", "noledger", {}}};
        auto with = [](Log log, const Log& more) { log.insert(log.end(), more.begin(), more.end()); return log; };

        // statsStates: overlapping sessions count once, a session from yesterday is cut at midnight, a question or an open
        // task is blocked, and nothing after the snapshot's time counts.
        StatsPage p = page(with(listed, {{m(-10), P, "x1", "busy", {}}, {m(20), P, "x2", "busy", {}}, {m(30), P, "x1", "done", {}}, {m(40), P, "x2", "done", {}},
            {m(50), P, "", "tasks", {"t"}}, {m(60), P, "x2", "blocked", {}}, {m(70), P, "x2", "idle", {}}, {m(80), P, "", "closed", {"t"}}, {m(80), P, "", "tasks", {}},
            {m(90), P, "x1", "busy", {}}, {m(150), P, "", "closed", {"u"}}, {m(200), P, "x1", "done", {}}}));
        StatsRow r = find(p, "Programmer");
        CHECK(spent(r, 50, 20, 30, 0) && r.handled == "1 task" && p.notices.empty() && p.footnote.empty());
        CHECK(r.cells[0].share == "50.0%" && r.cells[0].time == "50 min" && r.cells[3].share == "0%" && r.cells[3].time == "0 min" && r.when.empty());

        // statsBeforeLog: time before the log is unknown even if a session's line is older, and nothing is counted.
        p = page({{m(-10), P, "x1", "busy", {}}, {m(10), "", "", "on", {}}, {m(10), P, "", "tasks", {}}, {m(40), P, "x1", "turn", {}}, {m(40), P, "x1", "done", {}}});
        r = find(p, "Programmer");
        CHECK(spent(r, 30, 60, 0, 10) && r.handled == "Not counted" && p.footnote.empty());
        CHECK(p.notices == std::vector<std::string>{"Recording started Dec 9, 12:10 AM. Time before that is unknown."});
        p = page({});
        r = find(p, "Programmer");
        CHECK(spent(r, 0, 0, 0, 100) && r.cells[0].share == "—" && r.cells[1].share == "—" && r.cells[2].share == "—" && r.cells[3].share == "100%" && r.handled == "Not counted");
        CHECK(p.notices == std::vector<std::string>{"Recording has not started yet, so all time is unknown."});
        CHECK(page({{m(101), "", "", "on", {}}}).notices == p.notices);   // The log is ahead of the snapshot.

        // statsOff: time with the watcher off is unknown, even in a session that was busy before and after.
        r = find(page(with(listed, {{m(0), P, "x1", "busy", {}}, {m(30), "", "", "off", {}}, {m(50), "", "", "on", {}}})), "Programmer");
        CHECK(spent(r, 80, 0, 0, 20));

        // statsTaskList: tasks only if the app had a list when the window began, whatever it has now.
        p = page(with(unlisted, {{m(40), P, "", "tasks", {}}, {m(50), P, "", "closed", {"t"}}, {m(60), P, "x1", "turn", {}}}));
        r = find(p, "Programmer");
        CHECK(spent(r, 0, 60, 0, 40) && r.handled == "1 turn" && p.notices.empty());
        CHECK(p.footnote == "A turn is one finished agent reply, not a task. Unassigned helpers always count turns, because they own no tasks.");
        p = page(with(listed, {{m(40), P, "", "noledger", {}}, {m(20), P, "", "closed", {"t", "u"}}, {m(60), P, "x1", "turn", {}}}));
        CHECK(find(p, "Programmer").handled == "2 tasks" && p.notices.empty());
        // The list is the app's: another agent's line is enough.
        CHECK(find(page({{m(-60), "", "", "on", {}}, {m(-60), D, "", "tasks", {}}, {m(10), P, "", "tasks", {}}}), "Programmer").handled == "0 tasks");

        // statsNoTaskList: waiting is unknown, not zero, but a recorded question still counts as blocked.
        p = page(with(unlisted, {{m(10), P, "x1", "blocked", {}}, {m(30), P, "x1", "idle", {}}}));
        r = find(p, "Programmer");
        CHECK(spent(r, 0, 0, 20, 80) && r.cells[0].share == "0%" && r.cells[1].share == "—" && r.cells[2].share == "20.0%");
        CHECK(p.notices == std::vector<std::string>{"No task list for A, so its waiting and blocked time is unknown and it counts turns."});
        CHECK(find(page(unlisted), "Programmer").cells[2].share == "—");

        // statsTurns: only "turn" lines count. A lead's own turn ends while its helper keeps it busy.
        r = find(page(with(unlisted, {{m(10), P, "x1", "busy", {}}, {m(20), P, "x1", "turn", {}}, {m(30), P, "x1", "done", {}}, {m(40), P, "x1", "busy", {}}, {m(50), P, "x1", "done", {}}})), "Programmer");
        CHECK(spent(r, 30, 0, 0, 70) && r.handled == "1 turn");
        // Never 0 when it can't be known: work ended and no turn was recorded, or nothing was recorded at all.
        CHECK(find(page(with(unlisted, {{m(10), P, "x1", "busy", {}}, {m(30), P, "x1", "done", {}}})), "Programmer").handled == "Not counted");
        CHECK(find(page(with(unlisted, {{m(-10), "", "", "off", {}}})), "Programmer").handled == "Not counted");
        CHECK(find(page(with(unlisted, {{m(10), P, "x1", "busy", {}}})), "Programmer").handled == "0 turns");
        CHECK(find(page(with(unlisted, {{m(30), "", "", "off", {}}, {m(50), "", "", "on", {}}})), "Programmer").handled == "Not counted");

        // statsPrevious: a task closed after the session counts until the agent's next session starts, and no later.
        const Log two = with({{m(-600), "", "", "on", {}}, {m(-600), P, "", "tasks", {}}}, {{m(-500), P, "x1", "busy", {}}, {m(-450), P, "", "closed", {"t"}}, {m(-400), P, "x1", "done", {}},
            {m(-300), P, "", "closed", {"u", "v"}}, {m(-200), P, "", "closed", {"w"}}, {m(-200), P, "x2", "busy", {}}});
        r = find(page(two, StatsWindow::Previous), "Programmer");
        CHECK(r.from == m(-500) && r.to == m(-400) && spent(r, 100, 0, 0, 0) && r.handled == "3 tasks" && r.when == "Dec 8, 3:40 PM – 5:20 PM · 1 h 40 min");
        // The next session starts the moment the first ends.
        CHECK(find(page({two[0], two[1], two[2], two[3], two[4], two[5], {m(-400), P, "x4", "busy", {}}}, StatsWindow::Previous), "Programmer").handled == "1 task");
        // With no activity today it is the last finished session.
        const Log finished = with(two, {{m(-100), P, "x2", "done", {}}});
        r = find(page(finished, StatsWindow::Previous), "Programmer");
        CHECK(r.from == m(-200) && r.to == m(-100) && r.handled == "1 task");
        // A third session today, and the second is still open: the second did not end before the third began.
        r = find(page(with(two, {{m(10), P, "x3", "busy", {}}, {m(20), P, "x2", "done", {}}}), StatsWindow::Previous), "Programmer");
        CHECK(r.from == m(-500));
        // An old session is resumed today: it is the current one, and nothing ended before it began.
        r = find(page(with(finished, {{m(10), P, "x1", "busy", {}}}), StatsWindow::Previous), "Programmer");
        CHECK(r.to == 0 && r.when == "No previous session recorded" && r.cells[3].share == "—" && r.handled == "—");
        // A session of one moment, and one that began before the log.
        r = find(page(with(listed, {{m(-30), P, "x1", "turn", {}}, {m(10), P, "x2", "busy", {}}}), StatsWindow::Previous), "Programmer");
        CHECK(r.when == "Session too short to measure" && r.from == r.to && r.cells[0].share == "—" && r.handled == "—");
        p = page(with(listed, {{m(-70), P, "x1", "busy", {}}, {m(-50), P, "x1", "done", {}}}), StatsWindow::Previous);
        CHECK(spent(find(p, "Programmer"), 10, 0, 0, 10) && find(p, "Programmer").handled == "Not counted");
        CHECK(p.notices == std::vector<std::string>{"Recording started Dec 8, 11:00 PM. Time before that is unknown."});
        CHECK(p.caption == "Each agent's last session that ended before its current one");

        // statsUpdates: what each window says when updates stop.
        CHECK(page(listed).caption == "Midnight to 1:40 AM, Montreal time (1 h 40 min)");
        CHECK(statsPage(s, listed, StatsWindow::Today, s.updated + 14999, false, &montreal).notices.empty());
        CHECK(statsPage(s, listed, StatsWindow::Today, s.updated + 15000, false, &montreal).notices == std::vector<std::string>{"Disconnected. These figures stop at Dec 9, 1:40 AM."});
        CHECK(statsPage(s, listed, StatsWindow::Today, s.updated + 15000, false, &montreal, true).notices.empty());   // Updates are starting.
        CHECK(statsPage(s, listed, StatsWindow::Previous, s.updated, true, &montreal).notices == std::vector<std::string>{"Updates paused. These figures stop at Dec 9, 1:40 AM."});
        p = statsPage(s, finished, StatsWindow::Today, m(1500), false, &montreal);
        CHECK(p.rows.empty() && p.caption.empty() && p.empty == "No figures for today yet.");
        CHECK(p.notices == std::vector<std::string>{"Disconnected. The last update was Dec 9, 1:40 AM, so there are no figures for today yet."});
        CHECK(statsPage(s, finished, StatsWindow::Today, m(1500), true, &montreal).notices[0] == "Updates paused. The last update was Dec 9, 1:40 AM, so there are no figures for today yet.");
        r = find(statsPage(s, two, StatsWindow::Previous, m(1500), false, &montreal), "Programmer");
        CHECK(r.from == m(-500));   // The second session was still open at the last update, so it has not finished.
        CHECK(statsPage({}, {}, StatsWindow::Today, m(0), false, &montreal).empty == "Waiting for the first agent snapshot");

        // statsDaylightSaving: 2:30 PM is 13.5 hours after midnight in spring and 15.5 in fall.
        s.updated = parseTime("2026-03-08T18:30:00Z");
        CHECK(page({}).caption == "Midnight to 2:30 PM, Montreal time (13 h 30 min)" && localMidnight(s.updated, &montreal) == parseTime("2026-03-08T05:00:00Z"));
        s.updated = parseTime("2026-11-01T19:30:00Z");
        CHECK(page({}).caption == "Midnight to 2:30 PM, Montreal time (15 h 30 min)" && localMidnight(s.updated, &montreal) == parseTime("2026-11-01T04:00:00Z"));
        s.updated = parseTime("2026-12-11T04:30:45Z");   // Already tomorrow in UTC.
        CHECK(page({}).caption == "Midnight to 11:30 PM, Montreal time (23 h 30 min)" && page({}).rows[0].cells[3].time == "23 h 30 min");

        // statsRows: every agent on the floor, by app and then name, personas apart, helpers together and last.
        s = {};
        s.updated = m(100);
        CHECK(page({}).rows.empty() && page({}).notices.empty() && page({}).empty == "No agent activity recorded yet.");
        s.projects.resize(2);
        s.projects[0].path = "F:/A"; s.projects[1].path = "F:/B";
        s.projects[0].git.known = true;
        s.projects[0].roster = {{"F:/A", "claude", "github", "g"}};
        Promotion meitner;
        meitner.persona = "Meitner"; meitner.role = "student"; meitner.specialization = "designer";
        s.projects[0].board.promotions.push_back(meitner);
        agent("F:/B", "designer", "", "codex");
        agent("F:/A", "web-fetch");
        agent("F:/A", "general-purpose");
        agent("F:/A", "student", "Meitner", "codex");
        agent("F:/A", "student", "Curie", "codex");
        agent("F:/A", "Project lead", "", "codex");
        agent("F:/A", "Project lead");
        agent("F:/A", "programmer-two");
        agent("F:/A", "github");
        p = page({{m(-60), "", "", "on", {}}, {m(-60), "F:/A|web fetch", "", "tasks", {"t"}}, {m(-60), "F:/A|general purpose", "", "tasks", {}}, {m(-60), "F:/A|programmer two", "", "tasks", {}},
            {m(-60), "F:/B|designer", "", "noledger", {}}, {m(0), "F:/A|meitner", "e", "busy", {}}, {m(10), "F:/A|student", "c", "busy", {}}, {m(0), "F:/A|general purpose", "g", "busy", {}},
            {m(5), "F:/A|web fetch", "f", "busy", {}}, {m(20), "F:/A|web fetch", "f", "turn", {}}, {m(20), "F:/A|web fetch", "f", "done", {}}, {m(30), "F:/A|general purpose", "g", "turn", {}},
            {m(30), "F:/A|general purpose", "g", "done", {}}, {m(0), "F:/A|nobody", "n", "busy", {}}});
        std::string names;
        for (auto& x : p.rows) names += x.app + "/" + x.agent + "/" + x.tool + "\n";
        CHECK(names == "A/Github/Claude Code\nA/Meitner/Codex\nA/Programmer-two/Claude Code\nA/Project lead/Claude Code and Codex\nA/Student/Codex\nA/Unassigned helpers/Claude Code\nB/Designer/Codex\n");
        CHECK(spent(find(p, "Meitner"), 100, 0, 0, 0) && spent(find(p, "Student"), 90, 0, 0, 10) && spent(find(p, "Programmer-two"), 0, 100, 0, 0));
        // Two helpers overlap, one of them holds an open task, and the row counts turns though the app has a task list.
        CHECK(spent(find(p, "Unassigned helpers"), 30, 0, 70, 0) && find(p, "Unassigned helpers").handled == "2 turns" && find(p, "Meitner").handled == "0 tasks");
        CHECK(p.notices == std::vector<std::string>{"No task list for B, so its waiting and blocked time is unknown and it counts turns."});

        // statsAcceptance: the hand-worked example, with the arithmetic in its README.md.
        auto file = [](const char* name) {
            std::ifstream in(std::string("../tests/stats/") + name, std::ios::binary);
            CHECK(in.good());
            return std::string{std::istreambuf_iterator<char>(in), {}};
        };
        s = readSnapshot(file("example-state.js"));
        const Log example = readLog(file("example-events.jsonl"));
        auto shows = [&](const StatsPage& q, const char* name, const std::string& expected) {
            const StatsRow x = find(q, name, "Coffee_Shop");
            std::string got = x.handled;
            for (auto& c : x.cells) got += " | " + c.share + " " + c.time;
            if (got != expected) std::cout << name << " shows " << got << "\n";
            return got == expected;
        };
        p = page(example);
        CHECK(p.rows.size() == 2 && p.notices.empty() && p.caption == "Midnight to 10:00 AM, Montreal time (10 h)");
        CHECK(spent(find(p, "Programmer", "Coffee_Shop"), 105, 405, 45, 45) && spent(find(p, "Designer", "Coffee_Shop"), 95, 10, 450, 45));
        CHECK(shows(p, "Programmer", "2 tasks | 17.5% 1 h 45 min | 67.5% 6 h 45 min | 7.5% 45 min | 7.5% 45 min"));
        CHECK(shows(p, "Designer", "2 tasks | 15.8% 1 h 35 min | 1.7% 10 min | 75.0% 7 h 30 min | 7.5% 45 min"));
        p = page(example, StatsWindow::Previous);
        CHECK(p.rows.size() == 2 && spent(find(p, "Programmer", "Coffee_Shop"), 105, 0, 15, 0) && spent(find(p, "Designer", "Coffee_Shop"), 50, 0, 25, 5));
        CHECK(shows(p, "Programmer", "2 tasks | 87.5% 1 h 45 min | 0% 0 min | 12.5% 15 min | 0% 0 min"));
        CHECK(shows(p, "Designer", "1 task | 62.5% 50 min | 0% 0 min | 31.3% 25 min | 6.3% 5 min"));
        CHECK(find(p, "Programmer", "Coffee_Shop").when == "Dec 8, 9:00 AM – 11:00 AM · 2 h" && find(p, "Designer", "Coffee_Shop").when == "Dec 8, 1:00 PM – 2:20 PM · 1 h 20 min");
    }
    // R15 Waiting on you. Every expected value is worked by hand; the snapshot time is 2:30 PM in Montreal (UTC-5 in December).
    {
        CHECK(montrealClock(parseTime("2026-12-11T19:30:00Z")) == "2:30 PM" && montrealClock(parseTime("2026-07-01T16:00:00Z")) == "12:00 PM");
        CHECK(montrealClock(parseTime("2026-03-08T06:59:00Z")) == "1:59 AM" && montrealClock(parseTime("2026-03-08T07:00:00Z")) == "3:00 AM");   // Daylight time starts.
        CHECK(montrealClock(parseTime("2026-11-01T05:59:00Z")) == "1:59 AM" && montrealClock(parseTime("2026-11-01T06:00:00Z")) == "1:00 AM");   // And ends.
        CHECK(montrealClock(parseTime("2026-12-12T04:59:00Z")) == "11:59 PM" && montrealClock(parseTime("2026-12-12T05:00:00Z")) == "12:00 AM");

        // Statuses: only a record that names the customer as the one awaited counts.
        CHECK(awaitsCustomer("Awaiting customer review") && awaitsCustomer("Tested, awaiting customer acceptance") && awaitsCustomer("awaiting customer review"));
        CHECK(awaitsCustomer("Ready for customer review") && awaitsCustomer("READY FOR CUSTOMER REVIEW"));
        CHECK(!awaitsCustomer("Not ready for customer review") && !awaitsCustomer("No longer ready for customer review"));
        CHECK(!awaitsCustomer("Ready for customer review; accepted") && !awaitsCustomer("Ready for internal review"));
        CHECK(awaitsCustomer("Waiting on the customer") && awaitsCustomer("Built; awaiting the customer's decision"));
        CHECK(!awaitsCustomer("No longer awaiting customer review") && !awaitsCustomer("no longer awaiting the customer") && !awaitsCustomer("Not awaiting customer review"));
        CHECK(!awaitsCustomer("Yes, accepted 2026-12-11 (customer: \"Accept all 22\")") && !awaitsCustomer("Accepted 2026-12-11 (customer, in the AgentHub Viewer session)"));
        // The customer's broader rule (2026-12-11): waits on, awaits or is pending the customer; "accepted" stops it only when not negated.
        CHECK(awaitsCustomer("awaits customer review") && awaitsCustomer("Pending customer acceptance") && awaitsCustomer("pending the customer") && awaitsCustomer("Waits on the customer"));
        CHECK(awaitsCustomer("Not yet accepted; awaiting customer review") && awaitsCustomer("not accepted, waiting for customer") && !awaitsCustomer("accepted; awaiting customer review"));
        CHECK(!awaitsCustomer("No longer pending customer acceptance") && !awaitsCustomer("pending") && !awaitsCustomer("pending review"));
        CHECK(!awaitsCustomer("review") && !awaitsCustomer("Customer") && !awaitsCustomer("complete") && !awaitsCustomer("awaiting programmer") && !awaitsCustomer(""));

        auto snap = [](const std::string& gammaUnreadable, const std::string& gammaBoard, bool cleared) {
            const std::string alphaDeliveries = cleared ? R"j([{"date":"2026-12-03","title":"Widget report","status":"Yes, accepted 2026-12-10"}])j"
                : R"j([{"date":"2026-12-03","title":"Widget report","status":"Awaiting customer review"},
                     {"date":"2026-11-20","title":"Old report","status":"No longer awaiting customer review"},
                     {"date":"2026-11-21","title":"Plan","status":"Yes, accepted 2026-12-11 (customer: \"Accept all 22\")"}])j";
            return R"j({"waitingVersion":1,"updated":"2026-12-11T19:30:00Z","primaryWorkspace":"F:\\Alpha","agents":[)j" + std::string(cleared ? "" : R"j(
                {"id":"11111111-1111-1111-1111-111111111111","provider":"codex","name":"Ada","role":"designer","workspace":"F:\\Alpha","time":"2026-12-11T19:00:00Z",
                 "request":{"kind":"question","text":"Which colour?","since":"2026-12-11T18:58:00Z"}},
                {"id":"agent-b","provider":"claude","name":"Bob","role":"programmer","workspace":"F:\\Beta","parentSession":"s-1","time":"2026-12-11T19:00:00Z",
                 "request":{"kind":"question","text":"Ship it?","since":"2026-11-30T13:15:00Z"}},
                {"id":"33333333-3333-3333-3333-333333333333","provider":"codex","name":"Eve","role":"tester","workspace":"F:\\Beta","time":"2026-12-11T19:00:00Z",
                 "request":{"kind":"approval","text":"Run the build","since":"2026-11-29T12:00:00Z"}},)j") + R"j(
                {"id":"agent-c","provider":"claude","name":"Cy","role":"student","workspace":"F:\\Alpha","time":"2026-12-11T19:00:00Z"}],
              "portfolio":[
                {"path":"F:\\Alpha","deliveries":)j" + alphaDeliveries + R"j(,"openQuestions":[],"unreadable":[],
                 "tasks":[)j" + (cleared ? "" : R"j({"id":"t1","owner":"Cy","title":"Check fits","status":"awaiting customer review"},)j") + R"j(
                          {"id":"t2","owner":"Cy","title":"Done work","status":"complete"},{"id":"t3","owner":"Di","title":"Peer check","status":"review"}]},
                {"path":"F:\\Beta","deliveries":[)j" + (cleared ? "" : R"j({"date":"2026-12-02","title":"Layout study","status":"Ready for customer review"})j") + R"j(],
                 "board":{"present":true,"files":[)j" + (cleared ? "" : R"j(
                   {"name":"20261204-new-chart.json","text":"{\"id\":\"20261204-new-chart\",\"title\":\"New chart\",\"status\":\"posted\",\"posted\":\"2026-12-04T14:00:00Z\",\"poster\":{\"persona\":\"Ann\",\"role\":\"designer\",\"tool\":\"codex\"}}"},)j") + R"j(
                   {"name":"20261203-picked.json","text":"{\"id\":\"20261203-picked\",\"title\":\"Picked idea\",\"status\":\"posted\",\"posted\":\"2026-12-03T14:00:00Z\"}"},
                   {"name":"20261202-parked.json","text":"{\"id\":\"20261202-parked\",\"title\":\"Parked idea\",\"status\":\"parked\",\"posted\":\"2026-12-02T14:00:00Z\"}"},
                   {"name":"pm-record.json","pm":true,"text":"{\"decisions\":[{\"idea\":\"20261203-picked\",\"status\":\"selected\",\"date\":\"2026-12-05\"}]}"}]}},
                {"path":"F:\\Gamma","unreadable":)j" + gammaUnreadable + R"j(,"board":{"present":true,"files":)j" + gammaBoard + R"j(}}]})j";
        };
        auto shown = [](const WaitList& l) {
            std::string out;
            int n = 0;
            for (auto& r : l.rows) out += std::to_string(++n) + ". " + r.kind + " | " + r.app + " | " + r.what + " | " + r.detail + " | " + r.since + " | " + r.age + " | " + r.where + "\n";
            for (auto& u : l.unreadable) out += u + "\n";
            return out;
        };
        const auto check = [&](const WaitList& l, const std::string& expected) {
            const std::string got = shown(l);
            if (got != expected) std::cout << "--- expected\n" << expected << "--- got\n" << got;
            return got == expected;
        };

        // Acceptance case: two questions, two deliveries, one assignment, one idea, one with no start time, one app unreadable.
        const Snapshot accept = readSnapshot(snap(R"j(["dashboard/tasks.json (Invalid JSON primitive: x.)"])j", R"j([{"name":"broken.json","text":"{not json"}])j", false));
        const WaitList l = buildWaitList(accept);
        const int64_t at = accept.updated;
        CHECK(l.rows.size() == 6 && l.count[0] == 2 && l.count[1] == 2 && l.count[2] == 1 && l.count[3] == 1);
        CHECK(waitBanner(l, "", at) == "6 recorded items need your answer: 2 questions, 2 deliveries, 1 assignment, 1 idea · Could not read Gamma");
        CHECK(waitBanner(l, "Disconnected", at) == "Disconnected. As of 2:30 PM, 6 recorded items need your answer: 2 questions, 2 deliveries, 1 assignment, 1 idea · Could not read Gamma");
        CHECK(check(l,
            "1. Question | Beta | Bob asks: Ship it? | Input requested · Claude Code | Nov 30, 8:15 AM | 11 days | In the Claude session s-1\n"
            "2. Question | Alpha | Ada asks: Which colour? | Input requested · Codex | Today, 1:58 PM | 32 min | Respond in Codex\n"
            "3. Delivery | Beta | Layout study | Delivery record: Ready for customer review | Dec 2 | 9 days | Tell the Beta Project Manager: accepted, or what to change\n"
            "4. Delivery | Alpha | Widget report | Delivery record: Awaiting customer review | Dec 3 | 8 days | Tell the Alpha Project Manager: accepted, or what to change\n"
            "5. Assignment | Alpha | Check fits | Owner: Cy · status: awaiting customer review | Not recorded | Listed after dated items | Tell the Alpha Project Manager\n"
            "6. Idea | Beta | New chart | Posted by Ann (designer, Codex) | Dec 4, 9:00 AM | 7 days | Select it by telling the Beta Project Manager\n"
            "Could not read Gamma: dashboard/tasks.json (Invalid JSON primitive: x.); board/ideas/broken.json (not valid JSON). What these files record is not counted. Tell the Gamma Project Manager.\n"));
        CHECK(l.rows[0].session.id == "agent-b" && l.rows[0].agent == "programmer" && l.rows[1].session.codex() && l.rows[2].session.id.empty());
        CHECK(waitChecked(l).rfind("Checked 2:30 PM, Montreal time · ", 0) == 0);

        // All cleared, every app read: the banner hides while connected or paused, and the list never says nothing is waiting.
        const WaitList cleared = buildWaitList(readSnapshot(snap("[]", "[]", true)));
        CHECK(cleared.rows.empty() && cleared.unreadable.empty() && waitBanner(cleared, "", at).empty() && waitBanner(cleared, "Updates paused", at).empty());
        // Disconnected, it stays (customer, 2026-12-11), but not while the viewer is starting or before the first snapshot.
        CHECK(waitBanner(cleared, "Disconnected", at) == "Disconnected. As of 2:30 PM, no recorded requests");
        CHECK(waitBanner(cleared, "Disconnected", at, 0).empty() && waitBanner(l, "Disconnected", at, 0) == waitBanner(l, "Disconnected", at));
        CHECK(waitBanner(buildWaitList(Snapshot{}), "Disconnected", at).empty());
        // Only for the first minute after opening, even if the watcher keeps starting and failing.
        CHECK(waitBanner(cleared, "Disconnected", at, 59999).empty() && waitBanner(cleared, "Disconnected", at, 60000) == waitBanner(cleared, "Disconnected", at));
        // A snapshot that isn't from today in Montreal says its date (customer, 2026-12-11), on every disconnected banner but not a paused one.
        const int64_t lastMinute = parseTime("2026-12-12T04:59:59Z"), midnight = parseTime("2026-12-12T05:00:00Z"), newYear = parseTime("2027-01-01T05:00:00Z");
        CHECK(waitBanner(cleared, "Disconnected", lastMinute) == "Disconnected. As of 2:30 PM, no recorded requests");
        CHECK(waitBanner(cleared, "Disconnected", midnight) == "Disconnected. As of Dec 11, 2:30 PM, no recorded requests");
        CHECK(waitBanner(cleared, "Disconnected", newYear) == "Disconnected. As of Dec 11, 2026, 2:30 PM, no recorded requests");
        CHECK(waitBanner(l, "Disconnected", midnight).starts_with("Disconnected. As of Dec 11, 2:30 PM, 6 recorded items need your answer: "));
        CHECK(waitBanner(l, "Updates paused", newYear).starts_with("Updates paused. As of 2:30 PM, 6 recorded items"));
        WaitList late = cleared;   // Already the next day in UTC, still the same evening in Montreal.
        late.checked = parseTime("2026-12-12T01:05:00Z");
        CHECK(waitAsOf(late, lastMinute) == "8:05 PM" && waitAsOf(late, midnight) == "Dec 11, 8:05 PM");
        CHECK(waitEmpty(cleared) == "No recorded requests, checked 2:30 PM, Montreal time");
        // All cleared, one app unreadable: the banner stays and names it.
        const WaitList oneBad = buildWaitList(readSnapshot(snap(R"j(["project/log.md (Access denied.)"])j", "[]", true)));
        CHECK(oneBad.rows.empty() && waitBanner(oneBad, "", at) == "No recorded requests · Could not read Gamma");
        CHECK(waitBanner(oneBad, "Updates paused", at) == "Updates paused. As of 2:30 PM, no recorded requests · Could not read Gamma");
        CHECK(check(oneBad, "Could not read Gamma: project/log.md (Access denied.). What this file records is not counted. Tell the Gamma Project Manager.\n"));
        // No snapshot yet: nothing to show.
        CHECK(waitBanner(buildWaitList(Snapshot{}), "", at).empty());

        // Ordering: a question with no start time goes after timed ones, log questions count as questions, an approval does not count
        // (customer, 2026-12-11), deliveries on one day go by app, an idea posted on a plain day keeps that day,
        // and the apps' own order in the snapshot does not matter.
        const WaitList order = buildWaitList(readSnapshot(R"j({"waitingVersion":1,"updated":"2026-12-11T19:30:00Z","agents":[
            {"id":"agent-x","provider":"claude","name":"Ann","role":"designer","workspace":"F:\\Alpha","parentSession":"s-2","request":{"kind":"question","text":"Red or blue?"}},
            {"id":"22222222-2222-2222-2222-222222222222","provider":"codex","name":"Ben","role":"programmer","workspace":"F:\\Alpha","request":{"kind":"question","text":"Which file?","since":"2026-12-10T17:00:00Z"}},
            {"id":"44444444-4444-4444-4444-444444444444","provider":"codex","name":"Eve","role":"tester","workspace":"F:\\Alpha","request":{"kind":"approval","text":"Run the build","since":"2026-12-09T17:00:00Z"}}],
          "portfolio":[
            {"path":"F:\\Beta","deliveries":[{"date":"2026-12-06","title":"Also same day","status":"Awaiting customer review"}],"openQuestions":["R1: should the video show distances?"],
             "board":{"present":true,"files":[{"name":"20261209-day.json","text":"{\"id\":\"20261209-day\",\"title\":\"Day idea\",\"posted\":\"2026-12-09\",\"poster\":{\"role\":\"student\"}}"}]}},
            {"path":"F:\\Alpha","deliveries":[{"date":"2026-12-06","title":"Zeta delivery","status":"Awaiting customer review"}],"openQuestions":"R2: one or two windows?"}]})j"));
        CHECK(check(order,
            "1. Question | Alpha | Ben asks: Which file? | Input requested · Codex | Dec 10, 12:00 PM | 1 day | Respond in Codex\n"
            "2. Question | Alpha | Ann asks: Red or blue? | Input requested · Claude Code | Not recorded | Listed after dated items | In the Claude session s-2\n"
            "3. Question | Alpha | R2: one or two windows? | Open question in the project log | Not recorded | Listed after dated items | Tell the Alpha Project Manager\n"
            "4. Question | Beta | R1: should the video show distances? | Open question in the project log | Not recorded | Listed after dated items | Tell the Beta Project Manager\n"
            "5. Delivery | Alpha | Zeta delivery | Delivery record: Awaiting customer review | Dec 6 | 5 days | Tell the Alpha Project Manager: accepted, or what to change\n"
            "6. Delivery | Beta | Also same day | Delivery record: Awaiting customer review | Dec 6 | 5 days | Tell the Beta Project Manager: accepted, or what to change\n"
            "7. Idea | Beta | Day idea | Posted by student | Dec 9 | 2 days | Select it by telling the Beta Project Manager\n"));
        CHECK(waitBanner(order, "", at) == "7 recorded items need your answer: 4 questions, 2 deliveries, 1 idea");

        // A snapshot from a watcher older than R15 has no marker: the list may be incomplete, so the banner never hides
        // and the list never says there are no recorded requests.
        const WaitList old = buildWaitList(readSnapshot(R"j({"updated":"2026-12-11T19:30:00Z","portfolio":[{"path":"F:\\Alpha"}]})j"));
        CHECK(old.incomplete && old.rows.empty() && waitBanner(old, "", at) == "Requests could not all be checked · List may be incomplete: older watcher");
        CHECK(waitBanner(old, "Disconnected", at) == "Disconnected. As of 2:30 PM, requests could not all be checked · List may be incomplete: older watcher");
        CHECK(waitEmpty(old) == "No requests found, checked 2:30 PM, Montreal time" && waitIncomplete(old).rfind("This list may be incomplete.", 0) == 0);
        CHECK(!cleared.incomplete && waitIncomplete(cleared).empty() && !l.incomplete);
        CHECK(waitBanner(buildWaitList(readSnapshot(R"j({"updated":"2026-12-11T19:30:00Z","agents":[{"id":"agent-x","provider":"claude","name":"Ann","role":"designer","workspace":"F:\\Alpha","request":{"kind":"question","text":"Red?"}}]})j")), "", at)
              == "1 recorded item needs your answer: 1 question · List may be incomplete: older watcher");
        // The All workspaces column lists agents' requests only, so it is not called Waiting on you.
        CHECK(buildManagement(accept, parseTime("2026-12-11T19:30:00Z"), [](int64_t) { return std::string(); }).workspaces.head[3] == "Agent questions");
        CHECK(waitHeading(WaitGroup::Question, 4) == "Questions for you · 4");
    }
    {
        Snapshot s;
        s.projects.resize(2);
        auto& p = s.projects[0];
        p.path = "Alpha";
        p.board.ideas = {{"one", "First", "", "", "posted"}, {"two", "Second", "", "", "completed"}};
        Poster ada{"Ada", "student"}, ben{"Ben", "student"};
        p.board.ideas[0].contributors = {ada, ben, ada};
        p.board.ideas[1].poster = ada;
        p.tasks = {{"1","Student","Wrong"}, {"2","Ben","Right"}};
        p.board.promotions = {{"Ada","student","Alpha","","Specialist"}, {"Ben","student","Beta","","Lead-eligible"}};
        s.projects[1].tasks = {{"3","Ben","Other app"}};
        auto list = promotionReviews(s);
        CHECK(list.size() == 1 && list[0].team == "Ada, Ben");
        auto& people = list.at(0).members;
        CHECK(people.at(0).rank == Rank::Specialist && people[0].tasks.empty() && people[0].ideas.size() == 1);
        CHECK(people.at(1).rank == Rank::Student && people[1].tasks.size() == 1 && people[1].ideas.empty());
        p.board.ideas[0].status = "selected";
        CHECK(promotionReviews(s).empty());
    }
    testFind();
    floorTests();
    testComputers();
    testDemos();
    std::cout << (failures ? "Tests failed\n" : "All tests passed\n");
    return failures != 0;
}
