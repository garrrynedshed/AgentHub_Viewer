// R13: whole ticks of the viewer, and the customer's own changes, on made-up files. No window is opened.
// Another program holds the floor file, and lets go at the worst moment.
#include <windows.h>
#include <functional>
#include <iostream>
#include <string>
#include <utility>
static std::wstring said;                // The last message box.
static std::function<void()> onRepaint;  // Runs once. rebuild() asks for a repaint last, so this is after rereadFloors() and before addOffices().
static std::function<int()> onMenu;      // What the customer picks, and what happens while the menu is open.
static std::function<int()> onMessage;   // Runs once: the customer's answer, and what happens before it.
static int WINAPI testMessage(HWND, LPCWSTR text, LPCWSTR, UINT) { said = text; auto answer = std::exchange(onMessage, nullptr); return answer ? answer() : IDOK; }
static BOOL WINAPI testInvalidate(HWND, const RECT*, BOOL) { if (auto run = std::exchange(onRepaint, nullptr)) run(); return TRUE; }
static std::function<INT_PTR(HWND)> onFind;  // What the customer does in the Find box, which is never shown.
static INT_PTR WINAPI testDialog(HINSTANCE app, LPCWSTR id, HWND owner, DLGPROC dialog, LPARAM l) {
    const HWND dlg = CreateDialogParamW(app, id, owner, dialog, l);
    const INT_PTR result = dlg ? onFind(dlg) : -1;
    DestroyWindow(dlg);
    return result;
}
static BOOL WINAPI testMenu(HMENU, UINT, int, int, int, HWND, const RECT*) { return onMenu(); }
#define MessageBoxW testMessage
#define InvalidateRect testInvalidate
#define TrackPopupMenu testMenu
#undef DialogBoxParamW
#define DialogBoxParamW testDialog
#define wWinMain unusedMain
#undef NOMINMAX  // main.cpp defines it again.
#include "main.cpp"

static int failures = 0;
static string during;
#define CHECK(x) do { if (!(x)) { ++failures; std::cout << "FAIL line " << __LINE__ << " (" << during << "): " #x "\n"; } } while (0)

namespace fs = std::filesystem;
static const string app = "F:\\Maple_Office";
// Like the customer's floor on 2026-12-11. Erlang's office is room 9, at id 8.
static const string realFloor = "4 10\nv6 0 3 0\n4 7 6 5 10 11 9 8 2 3 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 \n"
    "0 0 0 0 0 0 3 2 1 4 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 \n5\n\"F:\\\\Maple_Office\" \"designer\" 1\n\"F:\\\\Maple_Office\" \"erlang\" 8\n"
    "\"F:\\\\Maple_Office\" \"general-purpose\" 6\n\"F:\\\\Maple_Office\" \"project lead\" 0\n\"F:\\\\Maple_Office\" \"student\" 3\n"
    "4 2 0 1 1\n\"F:\\\\Maple_Office\" \"erlang\" 1796947200000\n";
static const char* const snapshotText = R"(window.officeSnapshot = {"waitingVersion":1,"updated":"2026-12-11T20:00:00Z","primaryWorkspace":"F:\\Maple_Office","events":[],
"portfolio":[{"path":"F:\\Maple_Office","tasks":[],"roster":[{"role":"erlang","tool":"claude","file":"erlang.md"}],"board":{"present":true,"problems":[],"files":[{"name":"pm-record.json","pm":true,
"text":"{\"promotions\":[{\"persona\":\"Erlang\",\"role\":\"programmer\",\"workspace\":\"F:\\\\Maple_Office\",\"date\":\"2026-12-11\"}],\"offices\":[{\"agent\":\"erlang\",\"workspace\":\"F:\\\\Maple_Office\",\"beside\":\"Engineering\",\"date\":\"2026-12-11\"}]}"}]}}],
"agents":[{"id":"a1","role":"erlang","name":"erlang","provider":"claude","workspace":"F:\\Maple_Office","task":"Made up","active":false,"state":"finished","time":"2026-12-11T20:00:00Z"}]};)";

static fs::path folder;
static string get(const fs::path& file) { std::ostringstream text; text << std::ifstream(file).rdbuf(); return text.str(); }
static void put(const fs::path& file, const string& text) { std::ofstream(file) << text; }
static string written(const office::Layout& plan) { std::ostringstream text; text << plan; return text.str(); }
static office::Layout planIn(const string& text) { office::Layout plan; std::istringstream in(text); CHECK(bool(in >> plan)); return plan; }
static int copiesKept() { int n = 0; for (auto& e : fs::directory_iterator(folder)) n += e.path().extension().wstring().starts_with(L".bak"); return n; }

static HANDLE holder = INVALID_HANDLE_VALUE;
static void hold(const fs::path& file) { holder = CreateFileW(file.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr); CHECK(holder != INVALID_HANDLE_VALUE); }
static void letGo() { CloseHandle(std::exchange(holder, INVALID_HANDLE_VALUE)); }

// As if the viewer had just started, with only these files.
static void start() {
    floors.clear(); officeRecords.clear(); officeWaiting.clear(); markers.clear(); seats.clear(); hits.clear(); floorCells.clear();
    view = {}; snapshot = {}; lastWrite = {}; shownFloor.clear(); said.clear();
    selectedFloor = app;
    fs::remove_all(folder);
    fs::create_directories(folder);
    floorPath = (folder / "office-layout.local.txt").wstring();
    snapshotPath = (folder / "snap.js").wstring();
    put(snapshotPath, snapshotText);
}
// Drags the room in one cell to another. `midway` happens while it is held.
static void drag(int from, int to, const std::function<void()>& midway = [] {}) {
    floorCells = {{from, box(0, 0, 100, 100)}, {to, box(200, 0, 100, 100)}};
    proc(nullptr, WM_LBUTTONDOWN, 0, MAKELPARAM(50, 50));
    proc(nullptr, WM_MOUSEMOVE, 0, MAKELPARAM(250, 50));
    midway();
    floorCells = {{from, box(0, 0, 100, 100)}, {to, box(200, 0, 100, 100)}};
    proc(nullptr, WM_LBUTTONUP, 0, MAKELPARAM(250, 50));
}
// The saved floor is drawn, and the next change is made to it.
static void floorIsBack(const string& before, const fs::path& file) {
    CHECK(office::standInNotice(floorOf(app)).empty() && written(floorOf(app).plan) == before && roomName(8) == "ERLANG'S OFFICE");
    said.clear();
    auto moved = planIn(before);
    CHECK(moved.moveRoom(2, 3));
    drag(2, 3);
    CHECK(get(file) == written(moved) && said.empty() && copiesKept() == 0);
}

// R24, the agreed test: two apps with made-up records, read as the watcher writes them.
struct MadeUpApp {
    string path, record, unreadable = {};        // unreadable: a file the watcher could not read.
    std::map<string, string> ideas = {};         // By ID: the title, or "{" for a file caught half saved.
    string status = "posted";
};
static string inJson(const string& s) { string out = "\""; for (char c : s) out += c == '"' || c == '\\' ? string("\\") + c : string(1, c); return out + "\""; }
static void readApps(const vector<MadeUpApp>& apps) {
    string s = R"(window.officeSnapshot = {"waitingVersion":1,"updated":"2026-01-06T12:00:00Z","primaryWorkspace":"F:\\Bakery","events":[],"agents":[],"portfolio":[)";
    for (auto& a : apps) {
        s += string(&a == &apps[0] ? "" : ",") + "{\"path\":" + inJson(a.path) + ",\"unreadable\":[" + (a.unreadable.empty() ? "" : inJson(a.unreadable)) + "],\"board\":{\"present\":true,\"problems\":[],\"files\":[";
        for (auto& [id, title] : a.ideas) {
            const string text = title == "{" ? title : R"({"id":")" + id + R"(","title":")" + title + R"(","status":")" + a.status + R"(","updated":"2026-01-05T10:00:00Z","poster":{"persona":"Ada","role":"programmer","tool":"claude"}})";
            s += "{\"name\":" + inJson(id + ".json") + ",\"text\":" + inJson(text) + "},";
        }
        s += "{\"name\":\"pm-record.json\",\"pm\":true,\"text\":" + inJson(a.record) + "}]}}";
    }
    snapshot = readSnapshot(s + "]};");
}
static string recordOf(const string& decisions, const string& rank = "Specialist") {
    return R"({"decisions":[)" + decisions + R"(],"promotions":[{"persona":"Ann","role":"student","workspace":"F:\\Bakery","to":")" + rank + R"(","date":"2026-01-06"}]})";
}
static string decisionOn(const string& id, const string& status = "selected") { return R"({"idea":")" + id + R"(","status":")" + status + R"(","date":"2026-01-06"})"; }
static PromotionReview reviewOf(const string& id) {
    for (auto& r : allReviews()) if (r.id == id) return r;
    CHECK(!"the item is on the Promotions page");
    return {};
}
static std::set<string> idsOf(const vector<const ReviewChoice*>& list) { std::set<string> out; for (auto* c : list) out.insert(c->idea); return out; }

static void recordedApprovals() {
    during = "recorded approvals";
    using Ids = std::set<string>;
    root = folder.wstring();
    fs::remove(reviewFile());
    fs::create_directories(folder / "board");
    put(candidateFile(), R"({"workspace":"F:\\Bakery","updated":5,"candidates":[{"agent":"Ann","role":"ann","to":"Lead-eligible","reason":"Made up"}]})");
    MadeUpApp bakery{"F:\\Bakery", recordOf("")}, garden{"F:\\Garden", "{}"};
    bakery.ideas = {{"labels", "Allergen labels"}, {"recorded", "Opening hours"}};
    garden.ideas = {{"seeds", "Sort the seeds"}, {"frost", "Warn about frost"}};
    readApps({bakery, garden});
    for (auto id : {"labels", "recorded", "candidate-Ann", "frost"}) CHECK(saveChoice(reviewOf(id), ""));
    CHECK(saveChoice(reviewOf("seeds"), "Try ten seeds first"));
    bakery.record = recordOf(decisionOn("recorded"));
    garden.ideas["frost"] = "Warn about frost two days ahead";
    readApps({bakery, garden});

    // The count says 2. Only the first and third are listed, each with its app and approval time. The changed one asks again.
    auto u = unrecorded();
    CHECK(u.count() == 2 && idsOf(u.waiting) == (Ids{"labels", "candidate-Ann"}) && u.unchecked.empty());
    CHECK(awaitingDecisions() == 1 && promotionsDetail(awaitingDecisions(), u.count()) == "1 to decide · 2 approved, not recorded yet");
    for (auto* c : u.waiting) CHECK(approvedLine(*c) == "You approved this " + localTime(c->time) + ". Not in the official record yet. Tell the Bakery Project Manager.");
    const auto line = [](const string& id) { auto r = reviewOf(id); return decisionLine(latestChoice(r), r); };
    CHECK(line("labels") == "Approved, not recorded yet" && line("seeds") == "Postponed locally" && line("frost").starts_with("Changed since your decision"));

    // Damaged, or the watcher could not read it: nothing from that app is listed, though one of them was recorded.
    const auto good = bakery;
    for (bool damaged : {true, false}) {
        bakery.record = damaged ? "{" : "{}";
        bakery.unreadable = damaged ? "" : "board/pm-record.json (could not be read)";
        readApps({bakery, garden});
        u = unrecorded();
        CHECK(u.count() == 0 && u.unchecked.size() == 3 && line("labels") == "Approved locally");
        CHECK(uncheckedLines(u) == Ids{"Could not read Bakery's official record, so your approvals there could not be checked."});
        CHECK(promotionsDetail(awaitingDecisions(), u.count(), !u.unchecked.empty()) == "1 to decide · approvals not checked");  // Never looks all clear.
    }
    readApps({garden});                          // The app is missing from the snapshot.
    CHECK(unrecorded().count() == 0 && unrecorded().unchecked.size() == 3);
    bakery = good;
    readApps({bakery, garden});
    snapshot.projects[0].board = {};             // The watcher could not check its text for keys, so it wrote no board.
    CHECK(unrecorded().count() == 0 && unrecorded().unchecked.size() == 3);

    // However the app's folder is spelled.
    for (auto path : {"f:\\bakery", "F:/Bakery/"}) {
        bakery.path = path;
        readApps({bakery, garden});
        CHECK(idsOf(unrecorded().waiting) == (Ids{"labels", "candidate-Ann"}));
    }
    bakery = good;

    // Under review is not a decision yet. Not selected is one.
    bakery.record = recordOf(decisionOn("recorded") + "," + decisionOn("labels", "under review"));
    readApps({bakery, garden});
    CHECK(unrecorded().count() == 2);
    bakery.record = recordOf(decisionOn("recorded") + "," + decisionOn("labels", "not selected"));
    readApps({bakery, garden});
    CHECK(idsOf(unrecorded().waiting) == Ids{"candidate-Ann"} && unrecorded().gone.empty());

    // An approved idea leaves the board: deleted, or withdrawn by its poster.
    for (bool deleted : {true, false}) {
        bakery = good;
        if (deleted) bakery.ideas.erase("labels"); else bakery.status = "withdrawn";
        readApps({bakery, garden});
        u = unrecorded();
        CHECK(u.count() == 2 && idsOf(u.gone) == Ids{"labels"} && idsOf(u.waiting) == Ids{"candidate-Ann"});
        CHECK(u.gone.size() == 1 && goneLine(*u.gone[0]) == "You approved \"Allergen labels\" " + localTime(u.gone[0]->time) +
            ", but it is no longer open on the Bakery idea board and no decision is recorded. Tell the Bakery Project Manager.");
    }
    bakery = good;
    bakery.ideas["labels"] = "{";                // Half saved, so it has not left.
    readApps({bakery, garden});
    u = unrecorded();
    CHECK(u.gone.empty() && uncheckedLines(u) == Ids{"Could not read every idea file in Bakery, so your approval of \"Allergen labels\" could not be checked."});

    // Both recorded: the count goes away.
    bakery = good;
    bakery.record = recordOf(decisionOn("recorded") + "," + decisionOn("labels"), "Lead-eligible");
    readApps({bakery, garden});
    u = unrecorded();
    CHECK(u.count() == 0 && u.unchecked.empty() && promotionsDetail(awaitingDecisions(), u.count()) == "1 awaiting your decision");

    // A later choice replaces the approval.
    readApps({good, garden});
    CHECK(saveChoice(reviewOf("labels"), "") && unrecorded().count() == 2);
    CHECK(saveChoice(reviewOf("labels"), "Wait a week") && idsOf(unrecorded().waiting) == Ids{"candidate-Ann"});
    put(candidateFile(), "{");
    CHECK(unrecorded().count() == 0 && unrecorded().unchecked.size() == 1 && uncheckedLines(unrecorded()).empty() && !candidatesRead);

    fs::remove(candidateFile());
    fs::remove(reviewFile());
    choices.clear();
}

// R26, the agreed test: Find, with made-up records in three apps. The viewer's own pages draw each item into a picture in memory.
static const string bakery = "F:\\Bakery", garden = "F:\\Garden", library = "F:\\Library";
static string listed(const vector<string>& v) { string out; for (auto& x : v) out += (out.empty() ? "" : ",") + x; return "[" + out + "]"; }
static string object(const vector<std::pair<string, string>>& fields) { vector<string> v; for (auto& [name, text] : fields) v.push_back(inJson(name) + ":" + inJson(text)); const string s = listed(v); return "{" + s.substr(1, s.size() - 2) + "}"; }
static string findRecords(bool withTasks) {
    vector<string> agents, apps;
    auto agent = [&](const string& where, const string& role, const string& name, bool works = false) {
        agents.push_back(object({{"id", where + role}, {"role", role}, {"name", name}, {"workspace", where}, {"provider", "claude"}, {"task", "Made up"}, {"time", "2026-01-06T12:00:00Z"}}));
        if (works) agents.back().insert(1, "\"active\":true,");
    };
    agent(bakery, "designer", "designer", true); agent(bakery, "programmer", "Noor");
    agent(library, "archivist", "Élodie"); agent(library, "designer", "designer");
    for (int i = 1; i <= 14; ++i) agent(library, "reader-" + std::to_string(i), "reader-" + std::to_string(i), i % 3 == 0);
    auto task = [](const string& id, const string& title, const string& status, const string& shared = "") { return object({{"id", id}, {"owner", "Noor"}, {"title", title}, {"status", status}, {"sharedTask", shared}}); };
    auto add = [&](const string& path, const vector<string>& tasks, int requirements, const vector<std::pair<string, string>>& ideas, const string& extra = "") {
        vector<string> r, f;
        for (int i = 1; i <= requirements; ++i) {
            r.push_back(object({{"id", "R" + std::to_string(i)}, {"title", i == 7 ? "Café menu in two languages" : "Rule " + std::to_string(i)}, {"priority", i % 2 ? "Must" : "Should"}, {"remaining", "Approve design"}}));
            if (i % 5 == 0) r.back().insert(1, "\"proven\":true,");
        }
        for (auto& [id, text] : ideas) f.push_back(object({{"name", id + ".json"}, {"text", object({{"id", id}, {"title", "Idea " + id}, {"description", text}, {"status", "posted"}, {"posted", "2026-01-05"}, {"updated", "2026-01-05"}})}}));
        apps.push_back("{\"path\":" + inJson(path) + ",\"hasLedger\":true,\"tasks\":" + listed(withTasks ? tasks : vector<string>{}) + ",\"requirements\":" + listed(r) + extra + ",\"board\":{\"present\":true,\"files\":" + listed(f) + "}}");
    };
    const string wordy = ", with a title that needs a second line in a narrow window, because the tray is glazed twice and has to dry on the rack between the two coats";
    vector<string> t;
    for (int i = 1; i <= 50; ++i) t.push_back(task("b-" + std::to_string(i), "Glaze tray " + std::to_string(i) + (i % 7 ? "" : wordy), i < 46 ? "complete" : "active", "Every tray"));  // One row, with another title.
    for (auto* id : {"same-1", "same-2"}) t.push_back(task(id, "Wash the trays", "complete", "Every tray"));
    for (int i = 1; i <= 40; ++i) t.push_back(task("loaf-" + std::to_string(i), "Bake loaf " + std::to_string(i), i % 2 ? "complete" : "planned"));
    vector<std::pair<string, string>> ideas;
    for (int i = 1; i <= 9; ++i) ideas.push_back({"bun-" + std::to_string(i), string(400 * i, 'b')});
    add(bakery, t, 24, ideas);
    add(garden, {task("g-1", "Test the label printer", "complete")}, 3, {{"seeds", "Sort the seeds"}}, R"j(,"unreadable":["project/requirements.md (file unavailable)"])j");  // No agent has worked here, so it has no floor.
    t.clear();
    for (int i = 1; i <= 12; ++i) t.push_back(task("l-" + std::to_string(i), "Dust shelf " + std::to_string(i), "complete"));
    add(library, t, 8, {{"tour", "Night tour"}});
    return R"(x = {"waitingVersion":1,"updated":"2026-01-06T12:00:00Z","primaryWorkspace":"F:\\Bakery","events":[],"agents":)" + listed(agents) + ",\"portfolio\":" + listed(apps) + "};";
}
static void readFindRecords(bool withTasks = true) { view = {}; snapshot = readSnapshot(findRecords(withTasks)); rebuild(); }

static void findTests() {
    using finder::Item, finder::Kind;
    root = folder.wstring();
    floorPath = root + L"\\office-layout.local.txt";
    snapshotPath = root + L"\\snap.js";
    savesFloors = false;
    floors.clear(); markers.clear(); seats.clear();
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CHECK(SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &factory)) && SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&writer))));
    for (int f = 0; f < FontCount; ++f)
        writer->CreateTextFormat(L"Segoe UI", nullptr, f == Title ? DWRITE_FONT_WEIGHT_BOLD : f == Bold ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            f == Title ? 18.f : f == Big ? 28.f : f == Small ? 12.f : 13.f, L"", &fonts[f]);
    window = CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"", WS_OVERLAPPEDWINDOW, -4000, 0, 1240, 880, nullptr, nullptr, nullptr, nullptr);  // Never shown.
    const HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP picture = nullptr;
    auto size = [&](int w) {
        SetWindowPos(window, nullptr, 0, 0, w, 880, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        RECT r;
        GetClientRect(window, &r);
        dropTarget();
        ID2D1DCRenderTarget* t = nullptr;
        const auto kind = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96, 96);
        BITMAPINFO bits{};
        bits.bmiHeader = {sizeof(BITMAPINFOHEADER), r.right, -r.bottom, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        const HBITMAP next = CreateDIBSection(dc, &bits, DIB_RGB_COLORS, nullptr, nullptr, 0);
        SelectObject(dc, next);
        DeleteObject(std::exchange(picture, next));
        CHECK(SUCCEEDED(factory->CreateDCRenderTarget(&kind, &t)) && SUCCEEDED(t->BindDC(dc, &r)) && SUCCEEDED(t->CreateSolidColorBrush(D2D1::ColorF(0), &brush)));
        target = reinterpret_cast<ID2D1HwndRenderTarget*>(static_cast<ID2D1RenderTarget*>(t));  // paint() uses only what both kinds share.
    };
    auto paintAll = [] { for (bool again = true; again;) { again = false; onRepaint = [&] { again = true; }; paint(); onRepaint = nullptr; } };
    auto leave = [&] {
        landing = {}; showBoard = showOrg = showStudio = showManagement = showLive = allRequirements = false;
        openRows.clear(); cards::expanded.clear(); pageScroll.y = agentScroll.y = 0; selectedFloor = bakery;
        rebuild(); paintAll();
    };
    auto within = [](const D2D1_RECT_F& r, const D2D1_RECT_F& area) {  // It starts in view, and ends there unless it is longer than the page.
        return r.bottom > r.top && area.bottom > area.top && r.top >= area.top - .5f && r.top < area.bottom - 12 && (r.bottom <= area.bottom + .5f || r.bottom - r.top > area.bottom - area.top - 12);
    };
    auto arrived = [&](const Item& i) {
        if (landing.key.empty() || landing.where != finder::where()) return false;
        if (i.kind == Kind::Agent) return !showManagement && !showBoard && !showStudio && !showLive && view.workspace == i.app && selectedAgent == i.id && within(landing.spot, agentScroll.area);
        const bool there = i.kind == Kind::Idea ? showBoard && boardTab == 1 : showManagement && !showBoard && !showStudio && page == (i.kind == Kind::Task ? 1 : 2);
        return there && within(landing.spot, pageScroll.area);
    };
    readFindRecords();
    const auto items = finder::build(snapshot, view, nowMs());
    auto item = [&](const string& id, const string& where = bakery) -> const Item& {
        for (auto& i : items) if (i.id == id && i.app == where) return i;
        CHECK(!"a made-up item");
        return items[0];
    };

    // Every item opens in view, in a normal and a narrow window. Back at the top of the page most are not, so the scrolling is what does it.
    for (int w : {1240, 860}) {
        size(w);
        size_t seen = 0, top = 0;
        for (auto& i : items) {
            during = "opening " + i.app + " " + i.id + " at " + std::to_string(w);
            leave();
            CHECK(finder::go(i));
            paintAll();
            CHECK(arrived(i));
            seen += arrived(i);
            pageScroll.y = agentScroll.y = 0;
            landing.spot = {};
            paintAll();
            top += arrived(i);
        }
        std::cout << "Find at " << w << ": " << seen << " of " << items.size() << " items open in view. At the top of the page, " << top << " would be.\n";
        CHECK(seen == items.size() && top < seen / 2);
    }
    // Also straight after another page that was scrolled further down than this one can be.
    for (int w : {1240, 860}) {
        size(w); leave();
        for (auto* id : {"R16", "tour", "R22"}) {
            during = "opening " + string(id) + " after a long page at " + std::to_string(w);
            CHECK(finder::go(item("loaf-39"))); paintAll();
            pageScroll.y = pageScroll.max; paintAll();
            auto& i = *std::find_if(items.begin(), items.end(), [&](auto& x) { return x.id == id; });
            CHECK(finder::go(i)); paintAll();
            CHECK(arrived(i));
        }
    }
    during = "two tasks that read the same";
    float at[2]{};
    for (int n : {0, 1}) { leave(); finder::go(item("same-" + std::to_string(n + 1))); paintAll(); at[n] = landing.spot.top + pageScroll.y; }
    CHECK(at[1] > at[0] + 10);
    during = "the requirements list";
    leave(); finder::go(item("R7")); CHECK(!allRequirements);  // An unmet must-have is in the list already shown.
    leave(); finder::go(item("R8")); CHECK(allRequirements);

    // The mark stays while the page scrolls or new records arrive, and goes at the next click or page change.
    during = "the mark";
    auto arrive = [&](const string& id, const string& where = bakery) { leave(); finder::go(item(id, where)); paintAll(); return !landing.key.empty(); };
    auto press = [&](WPARAM key) { proc(nullptr, WM_KEYDOWN, key, 0); paintAll(); return landing.key.empty(); };
    CHECK(arrive("b-30"));
    for (WPARAM k : {VK_DOWN, VK_UP, VK_NEXT, VK_PRIOR}) CHECK(!press(k));
    proc(nullptr, WM_MOUSEWHEEL, MAKEWPARAM(0, -120), 0);
    readFindRecords(); paintAll();
    CHECK(!landing.key.empty() && landing.spot.bottom > landing.spot.top);
    proc(nullptr, WM_LBUTTONDOWN, 0, MAKELPARAM(5, 5));
    CHECK(landing.key.empty());
    CHECK(arrive("b-30") && press('3')); CHECK(arrive("b-30") && press('M')); CHECK(arrive("R3") && press(VK_ESCAPE)); CHECK(arrive("bun-2") && press(VK_ESCAPE));
    CHECK(arrive("reader-9", library) && press(VK_UP)); CHECK(arrive("reader-9", library) && press('1')); CHECK(arrive("reader-9", library) && !press(VK_NEXT));

    // The box, from its button and from the keyboard.
    during = "the Find box";
    auto type = [](HWND dlg, const wchar_t* s) { SendDlgItemMessageW(dlg, finder::Words, EM_SETSEL, 0, -1); for (; *s; ++s) SendDlgItemMessageW(dlg, finder::Words, WM_CHAR, *s, 1); };
    auto hit = [](HWND dlg, WPARAM k) { MSG m{GetDlgItem(dlg, finder::Words), WM_KEYDOWN, k, 1, 0, {}}; if (!IsDialogMessageW(dlg, &m)) DispatchMessageW(&m); };
    auto says = [](HWND dlg, int id) { wchar_t t[600]{}; GetDlgItemTextW(dlg, id, t, 600); return utf8(t); };
    auto picked = [](HWND dlg) { return SendDlgItemMessageW(dlg, finder::Results, LB_GETCURSEL, 0, 0); };
    auto chosen = [](HWND dlg) { auto* i = reinterpret_cast<finder::Box*>(GetWindowLongPtrW(dlg, DWLP_USER))->chosen; return i ? i->id : ""; };
    auto result = [&](HWND dlg) { return INT_PTR(chosen(dlg).empty() ? IDCANCEL : IDOK); };
    auto ctrlF = [&] { BYTE keys[256]{}; keys[VK_CONTROL] = 0x80; SetKeyboardState(keys); proc(nullptr, WM_KEYDOWN, 'F', 0); keys[VK_CONTROL] = 0; SetKeyboardState(keys); };
    auto here = [] { return finder::where() + std::to_string(pageScroll.y) + "|" + std::to_string(openRows.size()) + landing.key; };
    int opened = 0;
    CHECK(arrive("b-30"));
    string before = here();
    onFind = [&](HWND dlg) {
        ++opened;
        CHECK(finder::showing && says(dlg, finder::Said).starts_with("Looks at the names, titles and IDs"));
        CHECK(says(dlg, finder::Unread) == "Could not read Garden: project/requirements.md. Its requirements are not searched.");
        CHECK(says(dlg, finder::Stale) == "What you see here is from " + waitAsOf(waits, nowMs()) + " and may have changed since.");  // The made-up records are old, so this is Disconnected.
        type(dlg, L"zebra");
        CHECK(says(dlg, finder::Said) == "No name, title or ID matches “zebra”." && says(dlg, finder::Hint).starts_with("Find does not look in chats or results."));
        hit(dlg, VK_RETURN);
        CHECK(chosen(dlg).empty());
        type(dlg, L"glaze tray");
        CHECK(says(dlg, finder::Said) == "First 10 matches. There are 40 more: type more to narrow them down." && says(dlg, finder::Hint).empty() && picked(dlg) == 0);
        hit(dlg, VK_UP); CHECK(picked(dlg) == 9);
        hit(dlg, VK_DOWN); hit(dlg, VK_DOWN); CHECK(picked(dlg) == 1);
        RECT r, part;
        GetWindowRect(dlg, &r);
        for (HWND c = GetWindow(dlg, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) if (GetWindowLongW(c, GWL_STYLE) & WS_VISIBLE) {
            GetWindowRect(c, &part);
            CHECK(part.left >= r.left && part.right <= r.right && part.top >= r.top && part.bottom <= r.bottom);
        }
        GetClientRect(GetDlgItem(dlg, finder::Results), &part);
        CHECK(part.bottom == 10 * 42 && SendDlgItemMessageW(dlg, finder::Results, LB_GETTOPINDEX, 0, 0) == 0);  // All ten fit.
        hit(dlg, VK_ESCAPE);
        CHECK(chosen(dlg).empty());
        return IDCANCEL;
    };
    for (auto& h : vector<Hit>(hits)) if (h.tip == finder::tip) proc(nullptr, WM_LBUTTONDOWN, 0, MAKELPARAM(int(h.r.left) + 5, int(h.r.top) + 5));
    paintAll();
    CHECK(opened == 1 && !finder::showing && here() == before);  // Nothing moved, and the mark is still there.
    proc(nullptr, WM_KEYDOWN, 'F', 0);
    draggedSlot = 2; ctrlF(); draggedSlot = -1;
    boxStart = 2; ctrlF(); boxStart = -1;
    menuOpen = true; ctrlF(); menuOpen = false;
    CHECK(opened == 1);
    proc(nullptr, WM_KEYDOWN, VK_ESCAPE, 1LL << 30);  // Esc is still held down after the box closed.
    CHECK(showManagement);
    onFind = [&](HWND dlg) {  // It opens with the last words.
        ++opened;
        CHECK(says(dlg, finder::Words) == "glaze tray");
        hit(dlg, VK_DOWN); hit(dlg, VK_DOWN); hit(dlg, VK_RETURN);
        CHECK(chosen(dlg) == "b-3");
        return result(dlg);
    };
    ctrlF(); paintAll();
    CHECK(opened == 2 && arrived(item("b-3")));
    onFind = [&](HWND dlg) {  // The one opened last is chosen already. A click takes a match, also the one that is already chosen.
        CHECK(picked(dlg) == 2);
        const HWND list = GetDlgItem(dlg, finder::Results);
        for (int n : {0, 2}) {
            const LPARAM at = MAKELPARAM(20, 42 * n + 5);
            PostMessageW(list, WM_LBUTTONUP, 0, at);
            SendMessageW(list, WM_LBUTTONDOWN, MK_LBUTTON, at);
            for (MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&m);
            CHECK(chosen(dlg) == "b-" + std::to_string(n + 1));
            SendMessageW(list, LB_SETCURSEL, 2, 0);
        }
        return result(dlg);
    };
    leave(); ctrlF(); paintAll();
    CHECK(arrived(item("b-3")));

    during = "a double-click";
    finder::closed = DWORD(GetMessageTime()) - GetDoubleClickTime() / 2;
    before = here();
    proc(nullptr, WM_LBUTTONDOWN, 0, MAKELPARAM(300, 300)); paintAll();
    CHECK(here() == before && !landing.key.empty());
    finder::closed = DWORD(GetMessageTime()) - GetDoubleClickTime() - 1;
    proc(nullptr, WM_LBUTTONDOWN, 0, MAKELPARAM(5, 5));
    CHECK(landing.key.empty());
    finder::closed = 0;

    during = "keys that are not for Find";
    onFind = [&](HWND dlg) {
        type(dlg, L"glaze tray");
        SendDlgItemMessageW(dlg, finder::Words, WM_CHAR, 127, 1);  // Ctrl+Backspace.
        CHECK(says(dlg, finder::Words) == "glaze tray");
        BYTE keys[256]{};
        keys[VK_CONTROL] = keys[VK_MENU] = 0x80;  // AltGr+F, a bracket on some keyboards.
        SetKeyboardState(keys);
        SendDlgItemMessageW(dlg, finder::Words, WM_KEYDOWN, 'F', 1);
        keys[VK_CONTROL] = keys[VK_MENU] = 0;
        SetKeyboardState(keys);
        DWORD from = 0, to = 0;
        SendDlgItemMessageW(dlg, finder::Words, EM_GETSEL, WPARAM(&from), LPARAM(&to));
        CHECK(from == to);
        return IDCANCEL;
    };
    leave(); ctrlF();
    onFind = [&](HWND) { CHECK(!"AltGr+F opened Find"); return IDCANCEL; };
    BYTE altGr[256]{};
    altGr[VK_CONTROL] = altGr[VK_MENU] = 0x80;
    SetKeyboardState(altGr);
    proc(nullptr, WM_KEYDOWN, 'F', 0);
    altGr[VK_CONTROL] = altGr[VK_MENU] = 0;
    SetKeyboardState(altGr);

    // New records reach the open box at the next letter, and so does what it says about their age.
    during = "new records while Find is open";
    readFindRecords(false);
    onFind = [&](HWND dlg) {
        type(dlg, L"loaf-7");
        CHECK(says(dlg, finder::Said).starts_with("No name") && !says(dlg, finder::Stale).empty());
        readFindRecords();
        view.fresh = true;
        type(dlg, L"loaf-7");
        CHECK(says(dlg, finder::Said).starts_with("1 match") && says(dlg, finder::Stale).empty());
        return IDCANCEL;
    };
    leave(); ctrlF(); readFindRecords();

    // Unsaved badge changes: closing Find changes nothing, Cancel stays, and No discards them and goes.
    during = "unsaved badge changes";
    badgeSettings.load(folder / "badge-settings.json");
    auto choose = [&](const wchar_t* words) { onFind = [&, words](HWND dlg) { type(dlg, words); hit(dlg, VK_RETURN); return result(dlg); }; };
    leave(); openStudio();
    badgeSettings.draft.lanyard = (badgeSettings.draft.lanyard + 1) % 3;
    said.clear();
    onFind = [&](HWND dlg) { hit(dlg, VK_ESCAPE); return result(dlg); };
    ctrlF();
    CHECK(showStudio && badgeSettings.dirty() && said.empty());
    choose(L"bun-3");
    onMessage = [] { return IDCANCEL; };
    ctrlF(); paintAll();
    CHECK(said.starts_with(L"Save these badge changes?") && showStudio && badgeSettings.dirty() && !showBoard && landing.key.empty());
    onMessage = [] { return IDNO; };
    ctrlF(); paintAll();
    CHECK(!showStudio && !badgeSettings.dirty() && arrived(item("bun-3")));

    // The task leaves the records while Find is open: it says so, and the page stays.
    during = "an item that has gone";
    leave(); setManagement(true); page = 4; paintAll(); said.clear();
    before = here();
    onFind = [&](HWND dlg) { type(dlg, L"loaf-7"); readFindRecords(false); hit(dlg, VK_RETURN); return result(dlg); };
    ctrlF(); paintAll();
    CHECK(said == L"“Bake loaf 7” is no longer in the records, so Find can't open it." && here() == before && landing.key.empty());

    // The narrowest top bar has room for Find, whatever it says about updates.
    during = "the top bar";
    size(860); leave();
    for (const bool isPaused : {false, true}) {
        paused = isPaused; watcherStarted = nowMs(); paintAll();
        vector<D2D1_RECT_F> bar;
        for (auto& h : hits) if (h.r.top == 13) bar.push_back(h.r);
        CHECK(bar.size() == 6 && bar[5].left - 16 - measure(updateState(), Small).width - 14 > bar[2].right);  // Find is drawn last. The state and its dot are left of it.
    }
    paused = false; watcherStarted = 0; onFind = nullptr;
    // R27: render Overview offscreen with a five-way tie and the widest points value.
    readFindRecords();
    snapshot.confidence = 100;
    snapshot.dashboard.gate = 70;
    for (int i = 1; i <= 5; ++i) snapshot.requirements.push_back({"R" + std::to_string(i), "", true, "Must", "none", 100});
    snapshot.deliveries = {{"", "Bread", "Awaiting customer review"}};
    page = 0;
    setManagement(true);
    for (int w : {1240, 860}) {
        during = "Overview at " + std::to_string(w);
        size(w);
        paintAll();
        const float width = pageScroll.area.right - pageScroll.area.left - 12;
        const int columns = w == 1240 ? 5 : 3;
        const float inner = (width - 10 * (columns - 1)) / columns - 28;
        CHECK(manage.metrics.size() == 5 && manage.metrics[0].value == "100 / 100");
        for (auto& card : manage.metrics) {
            CHECK(measure(card.title, Small).width <= inner);
            CHECK(measure(card.value, Big).width <= inner);
            const auto detail = measure(card.detail, Small, inner);
            CHECK(detail.width <= inner + measure(" ", Small).width && detail.height > 0);  // The width counts the unseen space where a line wraps.
        }
        std::cout << "Overview at " << w << "x880: " << columns << " columns, " << inner << " px for card text.\n";
    }
    // R28: both quiet sessions must be drawn. Compare the rendered height with and without their lines.
    view = {}; snapshot = {}; snapshot.primary = bakery;
    Session codex, claude;
    for (auto* s : {&codex, &claude}) {
        s->workspace = bakery; s->role = "tester"; s->name = "Ada"; s->task = "Check the recipe";
        s->state = "working"; s->active = true;
    }
    codex.id = "quiet"; codex.provider = "codex"; codex.parent = "boss";
    claude.id = "resumed"; claude.provider = "claude"; claude.parentSession = "boss";
    for (int w : {860, 1240}) {
        during = "R28 Current work at " + std::to_string(w);
        size(w);
        const auto at = snapshot.updated = nowMs();
        codex.time = at - 5 * 60000; codex.replyStart = at - 12 * 60000;
        claude.time = at - 8 * 60000;
        snapshot.sessions = {codex, claude};
        problem.clear(); detailScroll.y = 0; leave();
        CHECK(currentAgent() && currentAgent()->working.size() == 1 && currentAgent()->working[0]->provider == "claude" && currentAgent()->status == "Working");  // Claude counts for 15 quiet minutes, Codex for two.
        const auto width = detailScroll.area.right - detailScroll.area.left - 28;
        auto line = [&](const string& s) { return measure(s, Small, width).height + 3; };
        const float expected = line("On this reply for 12 min.") + line("Start of this reply not recorded.");
        const float both = detailScroll.content;
        paused = true; paintAll();
        const float suppressed = detailScroll.content;
        CHECK(std::abs(both - suppressed - expected) < .5f);
        view.fresh = false; paintAll();
        CHECK(updateState() == "Paused" && std::abs(detailScroll.content - suppressed) < .5f);
        paused = false; paintAll();
        CHECK(std::abs(detailScroll.content - suppressed) < .5f);
        view.fresh = true; snapshot.sessions[0].replyWaited = true; paintAll();
        CHECK(std::abs(detailScroll.content - suppressed - line("Start of this reply not recorded.") -
            line("On this reply for 12 min, including waiting for your answer.")) < .5f);
        std::cout << "R28 at " << w << ": checked two quiet replies, wait label, pause and disconnect\n";
    }
    dropTarget();
    DeleteDC(dc); DeleteObject(picture);
    DestroyWindow(std::exchange(window, nullptr));
}

int main() {
    {
        WaitRow one, two;
        one.group = WaitGroup::Delivery;
        one.what = "Same title";
        one.workspace = "F:\\Alpha";
        one.delivery = {"2026-12-12",one.what,"Awaiting customer review",7};
        two=one;
        two.delivery.line=12;
        records::current=two;
        waits.rows={one,two};
        bool ambiguous=false;
        CHECK(records::match(ambiguous)==&waits.rows[1]);
        waits.rows[1].delivery.line=13;
        CHECK(!records::match(ambiguous) && ambiguous);
        waits.rows[0].workspace="F:\\Beta";
        ambiguous=false;
        CHECK(records::match(ambiguous)==&waits.rows[1] && !ambiguous);
        waits={};
        records::current={};
    }
    folder = fs::temp_directory_path() / ("agenthub-tick-test-" + std::to_string(GetCurrentProcessId()));
    ownSnapshot = true;  // Never starts the watcher.
    auto mine = planIn(realFloor);
    mine.palette = 2;

    // The file is let go between rereadFloors() and addOffices(), in the first tick or a later one.
    for (const bool own : {false, true}) for (const bool later : {false, true}) {
        during = string(own ? "own" : "shared") + " file, " + (later ? "later" : "first") + " tick";
        start();
        const fs::path shared = floorPath, file = office::floorFile(shared, app);
        const string saved = own ? written(mine) : realFloor;
        put(shared, realFloor);
        if (own) put(file, saved);
        hold(own ? file : shared);
        if (later) tick();
        bool stoodIn = false;
        onRepaint = [&] { stoodIn = floorOf(app).unread && roomName(8) != "ERLANG'S OFFICE"; markers["x"].position = {100, 100}; letGo(); };
        tick();
        CHECK(stoodIn && markers.empty() && said.empty() && get(shared) == realFloor && (own ? get(file) == saved : !fs::exists(file)));
        tick();
        floorIsBack(saved, file);
        CHECK(get(shared) == realFloor && officeWaiting.empty());
    }

    // Every change the customer can make to stand-in rooms, with the file let go just before it is saved.
    auto release = [] { letGo(); tick(); };  // A tick never swaps the floor under a held room or an open menu.
    auto pick = [&](int choice) { onMenu = [&release, choice] { release(); return choice; }; };
    const std::pair<const char*, std::function<void()>> changes[] = {
        {"drag", [&] { drag(0, 1, release); }},
        {"assign", [&] { pick(3); chooseOffice("designer", 0, 0); }},
        {"grid", [&] { pick(3); chooseGrid(0, 0); }},
        {"colors", [&] { pick(101); chooseGrid(0, 0); }},
    };
    for (const auto& [name, change] : changes) {
        during = name;
        start();
        const auto file = office::floorFile(floorPath, app);
        put(file, realFloor);
        hold(file);
        tick();
        CHECK(floorOf(app).unread);
        change();
        CHECK(said.starts_with(L"Your saved floor can be read again") && get(file) == realFloor && !placingOffices);
        floorIsBack(realFloor, file);
    }

    // An office that grows the floor up moves everyone walking on it along with the rooms.
    during = "growing";
    start();
    const auto file = office::floorFile(floorPath, app);
    office::Layout full;
    CHECK(full.moveRoom(full.slotFor(2), 1));  // Engineering, with rooms on both sides and below.
    put(file, written(full));
    onRepaint = [] { markers["x"].position = {100, 100}; };
    tick();
    const auto& grown = floorOf(app).plan;
    const auto was = full.room(full.slotFor(0)), now = grown.room(grown.slotFor(0));
    CHECK(grown.officeFor(app, "erlang") >= 0 && get(file) == written(grown) && now.y > was.y);
    CHECK(markers.size() == 1 && markers["x"].position.x == 100 + now.x - was.x && markers["x"].position.y == 100 + now.y - was.y);

    during = "customer reviews";
    root = folder.wstring();
    PromotionReview first{app, "one", "Sample", "", "Ada, Ben", {}, 123};
    auto second = first;
    second.id = "two";
    const string followUp = "Check \"blue\"\r\nwith Ben";
    CHECK(saveChoice(first, followUp));
    CHECK(saveChoice(second, ""));
    choices.clear();
    CHECK(loadChoices() && choices.size() == 2);
    CHECK(latestChoice(first) && latestChoice(first)->assignment == followUp);
    CHECK(latestChoice(second) && latestChoice(second)->action == "Approved");
    hold(reviewFile());
    CHECK(!saveChoice(first, ""));
    letGo();
    CHECK(loadChoices() && latestChoice(first) && latestChoice(first)->action == "Postponed");
    CHECK(saveChoice(first, "") && loadChoices() && latestChoice(first)->action == "Approved");
    const auto shows = [&](const PromotionReview& r) { return decisionLine(latestChoice(r), r); };

    // Any change to what the customer decided on asks for a new decision, and keeps the old one in view.
    during = "changed ideas";
    const auto changed = [&](auto change) {
        auto now = first;
        change(now);
        const string line = shows(now);
        return line.starts_with("Changed since your decision (Approved, ") && line.find(localTime(latestChoice(first)->time)) != string::npos;
    };
    first.description = "Line one\r\nLine \"two\"\x1a end";  // Ctrl+Z ends a file read as text.
    CHECK(saveChoice(first, "") && loadChoices() && shows(first) == "Approved, not recorded yet" && shows(second) == "Approved, not recorded yet");
    CHECK(changed([](auto& r) { r.title = "Another title"; }));
    CHECK(changed([](auto& r) { r.description += "."; }));
    CHECK(changed([](auto& r) { r.team = "Ada, Cy"; }));
    CHECK(changed([](auto& r) { r.updated++; }));
    auto edited = first;
    edited.description += ".";
    CHECK(saveChoice(edited, "Try again") && shows(edited) == "Postponed locally" && shows(first).starts_with("Changed since your decision (Postponed, "));

    // Decisions from before the title and description were saved, the second of them with lines saved in text mode.
    during = "old decisions";
    const string old = "1797054929969 \"F:\\\\Maple_Office\" \"old\" 456 \"Programmer Two\" \"Approved\" \"\"\r\n"
        "1797054929970 \"F:\\\\Maple_Office\" \"older\" 456 \"Ada\" \"Postponed\" \"One\r\r\nTwo\"\r\n";
    std::ofstream(reviewFile(), std::ios::binary) << old;
    PromotionReview before{app, "old", "Any title", "Any text", "Programmer Two", {}, 456}, older{app, "older", "Any title", "Any text", "Ada", {}, 456};
    CHECK(loadChoices() && choices.size() == 2 && shows(before) == "Approved, not recorded yet" && shows(older) == "Postponed locally" && latestChoice(older)->assignment == "One\r\nTwo");
    CHECK(saveChoice(first, "") && loadChoices() && choices.size() == 3 && shows(before) == "Approved, not recorded yet" && shows(older) == "Postponed locally" && shows(first) == "Approved, not recorded yet");
    before.updated++;
    CHECK(shows(before).starts_with("Changed since your decision (Approved, "));

    // A decision another viewer saves shows here, and so does a deleted file.
    during = "two viewers";
    reviewLoaded = false;
    refreshChoices();
    const auto here = choices;
    CHECK(saveChoice(second, ""));
    choices = here;  // As if the other viewer had saved it.
    CHECK(shows(second) == "Awaiting decision");
    refreshChoices();
    CHECK(shows(second) == "Approved, not recorded yet");
    fs::remove(reviewFile());
    refreshChoices();
    CHECK(reviewLoaded && choices.empty());

    // An idea that changes while the customer is answering is not decided.
    during = "changed while answering";
    start();
    snapshot.projects.resize(1);
    snapshot.projects[0].path = app;
    snapshot.projects[0].board.present = true;
    snapshot.projects[0].board.ideas = {{"one", "Sample", "Seen", "", "posted"}};
    snapshot.projects[0].board.ideas[0].contributors = {{"Ada", "student"}};
    auto& idea = snapshot.projects[0].board.ideas[0];
    const auto seen = promotionReviews(snapshot).at(0);
    onMessage = [&] { idea.description = "Changed"; return IDYES; };
    decideReview(seen, 1);
    CHECK(said.starts_with(L"This idea changed.") && !fs::exists(reviewFile()));
    onMessage = [] { return IDNO; };
    decideReview(promotionReviews(snapshot).at(0), 1);
    CHECK(!fs::exists(reviewFile()));
    CHECK(awaitingDecisions() == 1);
    onMessage = [] { return IDYES; };
    decideReview(promotionReviews(snapshot).at(0), 1);
    CHECK(loadChoices() && choices.size() == 1 && shows(promotionReviews(snapshot).at(0)) == "Approved, not recorded yet" && shows(seen).starts_with("Changed since"));

    CHECK(awaitingDecisions() == 0);

    // Declining asks first, replaces an approval, promotes nobody and can be taken back.
    during = "declined idea";
    const auto board = promotionReviews(snapshot).at(0);
    onMessage = [] { return IDNO; };
    decideReview(board, 3);
    CHECK(said.starts_with(L"Decline this idea from Ada?") && loadChoices() && latestChoice(board)->action == "Approved" && unrecorded().count() == 1);
    onMessage = [] { return IDYES; };
    decideReview(board, 3);
    CHECK(loadChoices() && shows(board) == "Declined locally" && awaitingDecisions() == 0 && unrecorded().count() == 0);
    idea.description += "!";  // A changed idea is asked about again.
    CHECK(awaitingDecisions() == 1 && shows(promotionReviews(snapshot).at(0)).starts_with("Changed since your decision (Declined, "));
    idea.description = board.description;
    onMessage = [] { return IDYES; };
    decideReview(board, 1);
    CHECK(loadChoices() && shows(board) == "Approved, not recorded yet" && awaitingDecisions() == 0);

    idea.title = "Renamed";
    CHECK(awaitingDecisions() == 1);
    idea.status = "selected";  // Recorded by the manager.
    CHECK(awaitingDecisions() == 0);

    idea.status = "posted";
    idea.contributors.clear();  // Nobody to select, so there are no buttons.
    CHECK(promotionReviews(snapshot).size() == 1 && awaitingDecisions() == 0);

    // The first decision in the file is whole. It must not be shown as if the file could be read.
    during = "damaged decisions";
    put(reviewFile(), "corrupt");
    CHECK(!saveChoice(first, "") && get(reviewFile()) == "corrupt");
    fs::remove(reviewFile());
    CHECK(saveChoice(first, "") && loadChoices() && latestChoice(first));
    std::ofstream(reviewFile(), std::ios::binary | std::ios::app) << "corrupt";
    reviewLoaded = false;
    refreshChoices();
    CHECK(!reviewLoaded && !latestChoice(first) && choices.empty());
    fs::remove(reviewFile());

    during = "keys in decisions";
    CHECK(saveChoice(first, "Use password: madeup1 and sk-ant-usr01-MADEUP") && get(reviewFile()).find("made") == string::npos && get(reviewFile()).find("MADE") == string::npos);
    CHECK(loadChoices() && latestChoice(first)->assignment == "Use password: [hidden password] and [hidden key]");
    put(reviewFile(), "1797054929969 \"F:\\\\Maple_Office\" \"one\" 123 \"Ada, Ben\" \"Postponed\" \"Use sk-ant-usr01-MADEUP\"\n");
    CHECK(loadChoices() && latestChoice(first)->assignment == "Use [hidden key]");

    recordedApprovals();

    // The top buttons and the header say the same, also after a page that rebuilds the view while paused.
    during = "top buttons";
    const auto reads = [](bool isPaused, bool isFresh, int64_t started) { paused = isPaused; view.fresh = isFresh; watcherStarted = started; return cardDetail("2 open"); };
    CHECK(reads(false, true, 0) == "2 open" && updateState() == "Live");
    CHECK(reads(true, true, 0) == "Paused" && updateState() == "Paused");
    CHECK(reads(true, false, 0) == "Paused" && updateState() == "Paused");
    CHECK(reads(false, false, nowMs()) == "Starting updates…" && updateState() == "Starting updates…");
    CHECK(reads(false, false, 0) == "Disconnected" && updateState() == "Disconnected");
    paused = false;
    during = "Codex skill list";
    {
        auto skillFile = [](const char* place, const string& name, const string& body) {
            const auto file = folder / place / name / "SKILL.md";
            fs::create_directories(file.parent_path());
            put(file, "---\nname: " + name + "\ndescription: Made up\n---\n" + body);
            return file.generic_string();
        };
        auto pointer = [&](const char* place, const string& name, const string& target) {
            return skillFile(place, name, "\nRead this skill file and follow its instructions for the current task:\n\n`" + target +
                "`\n\nResolve any relative references from the original skill's directory.\n");
        };
        SetEnvironmentVariableW(L"USERPROFILE", (folder / "home").c_str());
        SetEnvironmentVariableW(L"CODEX_HOME", nullptr);
        pointer("floor/.agents/skills", "agenthub-arena", skillFile("home/.agents/skills", "arena", "Body\n"));
        view = {}; snapshot = {};
        view.workspace = folder.string() + "\\floor";
        Session session;
        session.id = string(36, 'a');
        session.provider = "codex";
        session.workspace = view.workspace;
        session.skillFiles = {pointer("used", "agenthub-arena", folder.generic_string() + "/home/.agents/skills/arena/SKILL.md"),
            pointer("used", "agenthub-plugin", skillFile("plugins", "plugin", "Body\n")), pointer("used", "agenthub-gone", folder.generic_string() + "/gone/SKILL.md")};
        snapshot.sessions = {session};
        refreshCodexSkills();
        vector<string> names;
        for (const auto& skill : codexSkills) names.push_back(skill.name);
        CHECK(listed(names) == "[arena,plugin]");
        view = {}; snapshot = {};
    }
    during = "idle seat report for Codex";
    root=wide(app);
    const string nonce(32, 'b');
    snapshot=readSnapshot(snapshotText);
    auto when=snapshot.updated;
    snapshot.updated+=office::loungeDelay;
    idle.clear();
    office::trackIdle(idle,snapshot);
    problem.clear();
    view=buildView(snapshot,app,snapshot.updated);
    CHECK(loungeSeats(view,mine,when+office::loungeDelay-1,nonce).find("erlang")==string::npos);
    CHECK(loungeSeats(view,mine,snapshot.updated,nonce).find("\t"+nonce+"\t"+app+"\nerlang\t")!=string::npos);
    auto deskOnly=mine;
    for (int id=office::roleRooms; id<office::maxRooms; ++id)
        if (deskOnly.roomType(id)==office::RoomType::Lounge) CHECK(deskOnly.setRoomType(id,office::RoomType::Office));
    CHECK(loungeSeats(view,deskOnly,snapshot.updated,nonce).find("erlang")==string::npos);
    paused=true;
    CHECK(loungeSeats(view,mine,snapshot.updated,nonce).empty());
    paused=false;
    view.fresh=false;
    CHECK(loungeSeats(view,mine,snapshot.updated,nonce).empty());
    view.fresh=true;
    snapshot.sessions[0].active=true;
    office::trackIdle(idle,snapshot);
    CHECK(loungeSeats(view,mine,snapshot.updated,nonce).find("erlang")==string::npos);
    findTests();
    fs::remove_all(folder);
    std::cout << (failures ? "Tick tests failed\n" : "All tick tests passed\n");
    return failures != 0;
}
