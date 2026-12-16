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
#include <shellapi.h>
#include <vector>
static std::vector<std::wstring> shellOpened;  // R29: what the viewer handed to the shell. Nothing is launched.
static DWORD shellTakes = 0;  // Milliseconds the next calls hold the viewer up.
static HINSTANCE WINAPI testShell(HWND, LPCWSTR, LPCWSTR file, LPCWSTR, LPCWSTR, INT) { shellOpened.push_back(file ? file : L""); Sleep(shellTakes); return HINSTANCE(INT_PTR(42)); }
#define ShellExecuteW testShell
#define MessageBoxW testMessage
#define InvalidateRect testInvalidate
#define TrackPopupMenu testMenu
#undef DialogBoxParamW
#define DialogBoxParamW testDialog
#define wWinMain unusedMain
#undef NOMINMAX  // main.cpp defines it again.
#include "main.cpp"
#include "demo_test_files.hpp"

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
    auto size = [&](int w, int h = 880) {
        SetWindowPos(window, nullptr, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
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

    // R29, the floor half: made-up agents in a made-up app, drawn into the picture in memory at both widths.
    {
        const string plant = "F:\\Plant";
        auto pixel = [&](float x, float y) {
            GdiFlush();
            const COLORREF c = GetPixel(dc, int(x), int(y));
            return UINT(GetRValue(c)) << 16 | UINT(GetGValue(c)) << 8 | UINT(GetBValue(c));
        };
        auto apart = [](UINT a, UINT b) { int d = 0; for (int s : {0, 8, 16}) d += std::abs(int(a >> s & 255) - int(b >> s & 255)); return d; };
        auto frameOf = [](const office::DeskTarget& d) { const float k = floorScale; return box(floorOrigin.x + d.frame.x*k, floorOrigin.y + d.frame.y*k, d.frame.w*k, d.frame.h*k); };
        auto topHit = [](float x, float y) -> const Hit* { for (auto h = hits.rbegin(); h != hits.rend(); ++h) if (inside(h->r, x, y)) return &*h; return nullptr; };
        auto points = [](const D2D1_RECT_F& f) { vector<std::pair<float, float>> p; for (float y = std::ceil(f.top); y < f.bottom; ++y) for (float x = std::ceil(f.left); x < f.right; ++x) p.push_back({x, y}); return p; };
        std::set<UINT> screenInk{0x2b465b};  // What only a lit screen shows.
        { office::Layout all(4, 7); all.setRoomType(6, office::RoomType::Office); for (int s = 0; s < all.slotCount(); ++s) for (auto& i : office::roomItems(all, s)) if (i.color) screenInk.insert(i.color); }
        auto lights = [&](const office::DeskTarget& d) { for (auto [x, y] : points(frameOf(d))) if (screenInk.count(pixel(x, y))) return true; return false; };
        int menusOpened = 0, inMargin = 0, unresolved = 0;
        onMenu = [&] { ++menusOpened; return 0; };
        finder::closed = 0;  // A click straight after Find closes is the second half of a double-click.
        struct Grid { int w, h, cols, rows; };
        for (const Grid g : {Grid{1240, 880, 4, 3}, {860, 880, 4, 3}, {1240, 880, 8, 4}, {860, 880, 6, 4}, {860, 880, 8, 4}, {860, 700, 4, 3}, {860, 700, 6, 4}, {860, 700, 8, 4}}) {
            during = "R29 floor " + std::to_string(g.cols) + "x" + std::to_string(g.rows) + " at " + std::to_string(g.w) + "x" + std::to_string(g.h);
            size(g.w, g.h);
            landing = {}; showBoard = showOrg = showStudio = showManagement = showLive = false;
            snapshot = {}; view = {}; selectedFloor = plant; seats.clear(); markers.clear(); mouse = {-1, -1};
            snapshot.primary = plant;
            snapshot.updated = nowMs();
            snapshot.projects.push_back({});
            snapshot.projects[0].path = plant;
            snapshot.projects[0].git.known = true;  // The GitHub status badge.
            for (const char* role : {"project-manager", "designer", "programmer", "programmer-two", "erlang", "playfair"}) {
                Session s;
                s.id = string("sample-") + role; s.role = s.name = role; s.workspace = plant; s.provider = "claude"; s.task = "Made up"; s.time = nowMs();
                snapshot.sessions.push_back(s);
            }
            // The shared office top right, opening down, so its computers lie just under its sign and Room options.
            office::Layout l(4, 7);
            CHECK(l.setRoomType(6, office::RoomType::Office) && l.setGrid(g.cols, g.rows) && l.moveRoom(l.slotFor(6), g.cols - 1) && l.opensDown(g.cols - 1));
            CHECK(l.assignOffice(plant, "erlang", 6) && l.assignOffice(plant, "playfair", 6));
            floorOf(plant).plan = l;
            rebuild();
            selectedAgent = "github-status";
            paintAll(); paintAll();
            CHECK(view.agents.size() == 7 && shownDesks.size() == 11);

            // Lit exactly where an agent sits. GitHub status stands and owns nothing.
            int lit = 0;
            for (const auto& d : shownDesks) {
                const Agent* sitter = nullptr;
                for (const auto& a : view.agents) if (seatOf(a).room == d.seat.room && seatOf(a).index == d.seat.index) sitter = &a;
                CHECK(d.owner == (sitter && !sitter->git ? sitter->id : string()));
                lit += !d.owner.empty();
                if (floorScale > .4f) CHECK(lights(d) == !d.owner.empty());  // Larger rooms: enough pixels to tell.
            }
            CHECK(lit == 6);
            for (const auto& a : view.agents) if (a.git) CHECK(seatOf(a).room == 5 && seatOf(a).index > 0);

            // Room options covers no computer and still opens its menu.
            vector<D2D1_RECT_F> menus;
            for (const auto& h : hits) if (h.tip == "Room options") menus.push_back(h.r);
            CHECK(menus.size() == 1);
            for (const auto& m : menus) {
                for (const auto& d : shownDesks) {
                    const auto f = frameOf(d);
                    if (!(m.left < f.right && f.left < m.right && m.top < f.bottom && f.top < m.bottom)) continue;
                    ++unresolved;
                    std::cout << "UNRESOLVED " << during << ": Room options " << m.left << "," << m.top << "," << m.right << "," << m.bottom
                              << " covers " << (d.owner.empty() ? "dark" : d.owner) << " computer " << f.left << "," << f.top << "," << f.right << "," << f.bottom << "\n";
                }
                const auto before = menusOpened;
                const float cx = (m.left + m.right) / 2, cy = (m.top + m.bottom) / 2;
                CHECK(topHit(cx, cy) && topHit(cx, cy)->tip == "Room options");
                proc(nullptr, WM_LBUTTONDOWN, 0, MAKELPARAM(int(cx), int(cy)));
                CHECK(menusOpened == before + 1);
            }

            // Every lit computer: its center points at it, it lights up, and a click opens its agent. Dark ones take no click.
            const auto desks = shownDesks;  // A copy: each paint below rebuilds shownDesks.
            for (const auto& d : desks) {
                const auto f = frameOf(d);
                if (d.owner.empty()) {
                    for (auto [x, y] : points(f)) CHECK(!topHit(x, y));
                    continue;
                }
                const string tip = d.name + "\xE2\x80\x99s computer\nClick to see its work";
                const float cx = std::round((f.left + f.right) / 2), cy = std::round((f.top + f.bottom) / 2);
                CHECK(topHit(cx, cy) && topHit(cx, cy)->tip == tip);
                // Where the computer is also in its agent's invisible badge margin, the badge does not light up as well.
                const auto at = markers.at(d.owner).position;
                const float bx = floorOrigin.x + at.x*floorScale, by = floorOrigin.y + at.y*floorScale;
                const float half = office::iconHalf(floorScale), reach = office::iconClickHalf(floorScale);
                const float ringX = bx - half - 1.5f * office::iconShrink(floorScale);  // In the white ring a hovered badge gets.
                const bool margin = std::abs(cx - bx) < reach && std::abs(cy - by) < reach && !(std::abs(cx - bx) < half && std::abs(cy - by) < half);
                const UINT unlit = pixel(cx, cy), ring = pixel(ringX, by);
                mouse = {LONG(cx), LONG(cy)};
                paintAll();
                CHECK(apart(pixel(cx, cy), Accent) < apart(unlit, Accent));
                CHECK(topHit(cx, cy) && topHit(cx, cy)->tip == tip);
                if (margin) {
                    ++inMargin;
                    CHECK(pixel(ringX, by) == ring);
                    mouse = {LONG(bx), LONG(by)};  // The badge itself still lights up, so the ring is where it is looked for.
                    paintAll();
                    CHECK(pixel(ringX, by) != ring);
                }
                selectedAgent = "github-status";
                proc(nullptr, WM_LBUTTONDOWN, 0, MAKELPARAM(int(cx), int(cy)));
                CHECK(selectedAgent == d.owner && !draggingRoom && draggedSlot < 0 && computer::showing && computer::agent == d.owner);
                proc(nullptr, WM_KEYDOWN, VK_ESCAPE, 0);  // Part 2: the click opened its monitor. Back to the floor.
                CHECK(!computer::showing && selectedAgent == d.owner);
                mouse = {-1, -1};
                // Selected, its big label never hides its own computer.
                paintAll();
                if (floorScale > .4f) CHECK(lights(d));
            }
            std::cout << "R29 floor " << g.cols << "x" << g.rows << " at " << g.w << "x" << g.h << ": zoom " << floorScale << ", " << lit << " lit of " << shownDesks.size() << " computers\n";
        }
        CHECK(inMargin > 0 && unresolved == 0);  // Below zoom .15 (six or more rows in a 700 px tall window) the sign has no free place: reported, not built.
        onMenu = nullptr;
        snapshot = {}; view = {}; seats.clear(); markers.clear();
    }

    // R29, the monitor half: made-up agents and demo files in a private folder, drawn in memory at both widths.
    // Nothing is launched: the shell is replaced by testShell, which only records what it was given.
    {
        namespace made = demo::testing;
        const fs::path plantDir = folder / "Plant", page = plantDir / "design/shift/index.html", shot = plantDir / "design/shift/index.png";
        const string plant = plantDir.string();
        SetEnvironmentVariableW(L"USERPROFILE", (folder / "monitor-home").c_str());  // Live steps look only in here.
        auto files = [&] {
            made::put(page, "<title>Blue shift</title>", 10);
            made::put(shot, made::png(64, 44, 40, 90, 200), 20);
            made::put(plantDir / "prototypes/pump/check.ps1", "# never run", 15);
            // The designer's own made-up Claude log, where Live work looks for it.
            std::wstring project = plantDir.wstring();
            for (auto& c : project) if (c > 127 || !std::isalnum(c)) c = L'-';
            made::put(folder / "monitor-home/.claude/projects" / project / "sample-designer.jsonl",
                      R"({"type":"assistant","timestamp":"2026-12-14T14:31:00Z","message":{"content":[{"type":"text","text":"Reading the schedule now."}]}})" "\n", 0);
        };
        auto records = [&] {
            snapshot = {}; view = {}; seats.clear(); markers.clear();
            snapshot.primary = plant;
            snapshot.updated = nowMs();
            snapshot.projects.push_back({});
            auto& p = snapshot.projects[0];
            p.path = plant;
            p.git.known = true;  // The GitHub status badge.
            auto task = [](const char* id, const char* owner, const char* title, const char* status, const char* evidence) {
                Task t; t.id = id; t.owner = owner; t.title = title; t.status = status; t.evidence = evidence; return t;
            };
            p.tasks = {task("shift", "Designer", "Shift preview", "in progress", "Demo: design/shift/index.html"),
                       task("pump", "Programmer", "Pump order", "complete", "Demo: prototypes/pump/check.ps1. Question: Does blue run first? Yes.")};
            for (const char* role : {"designer", "programmer", "programmer-two", "meitner", "peirce"}) {
                Session s;
                s.id = string("sample-") + role; s.role = s.name = role; s.workspace = plant; s.provider = "claude"; s.time = nowMs() - 30000;
                s.active = true; s.state = "working"; s.task = string("Made-up work for ") + role; s.action = "Reading the schedule";
                if (s.role == "programmer-two") s.request.text = "Keep the test files beside the code?";
                if (s.role == "meitner") { s.active = false; s.state = "finished"; s.time = nowMs() - 3600000; }
                snapshot.sessions.push_back(s);
            }
            floorOf(plant).plan = office::Layout{};
            selectedFloor = plant;
            rebuild();
        };
        auto frameOf = [](const office::DeskTarget& d) { const float k = floorScale; return box(floorOrigin.x + d.frame.x*k, floorOrigin.y + d.frame.y*k, d.frame.w*k, d.frame.h*k); };
        auto click = [&](float x, float y) {  // Down and up. On free floor the press alone would start moving the room.
            proc(nullptr, WM_LBUTTONDOWN, 0, MAKELPARAM(int(x), int(y)));
            proc(nullptr, WM_LBUTTONUP, 0, MAKELPARAM(int(x), int(y)));
            paintAll();
        };
        bool ownKeys = false;  // This test sets Ctrl itself. Otherwise a Ctrl or Alt really held on the keyboard must not reach it.
        auto key = [&](WPARAM k, bool held = false) { if (!ownKeys) { BYTE none[256]{}; SetKeyboardState(none); } proc(nullptr, WM_KEYDOWN, k, held ? 1LL << 30 : 0); paintAll(); };
        auto inkIn = [&](UINT rgb) {  // How many pixels of this colour the window shows.
            GdiFlush();
            DIBSECTION ds{};
            GetObject(picture, sizeof ds, &ds);
            const auto* bits = static_cast<const BYTE*>(ds.dsBm.bmBits);
            int n = 0;
            for (int y = 0; y < ds.dsBm.bmHeight; ++y) for (int x = 0; x < ds.dsBm.bmWidth; ++x) {
                const BYTE* p = bits + y * ds.dsBm.bmWidthBytes + x * 4;
                n += (UINT(p[2]) << 16 | UINT(p[1]) << 8 | p[0]) == rgb;
            }
            return n;
        };
        auto logs = [&] { std::wstring n = plantDir.wstring(); for (auto& c : n) if (c > 127 || !std::isalnum(c)) c = L'-'; return (folder / "monitor-home/.claude/projects" / n).wstring(); };
        auto frame = [&] { GdiFlush(); DIBSECTION ds{}; GetObject(picture, sizeof ds, &ds); return string(static_cast<const char*>(ds.dsBm.bmBits), size_t(ds.dsBm.bmWidthBytes) * ds.dsBm.bmHeight); };
        auto waitPicture = [&] { for (int i = 0; i < 300 && (!computer::picture || computer::reader.pending() || computer::retry); ++i) { computer::poll(); Sleep(10); } paintAll(); };
        auto drawn = [&] { return computer::showing && (computer::bitmap || computer::scroll.content > 30); };  // Never a blank screen.
        auto lone = [&](const string& tip) { int n = 0; for (auto& h : hits) n += h.tip == tip; return n; };
        const string openTip = "Its demo, or its live steps if it has none";
        finder::closed = 0;
        for (int w : {1240, 860}) {
            during = "R29 monitor at " + std::to_string(w);
            size(w);
            landing = {}; showBoard = showOrg = showStudio = showManagement = showLive = paused = false; mouse = {-1, -1};
            files(); records();
            paintAll(); paintAll();
            shellOpened.clear();
            computer::launched = 0;
            finder::closed = 0;

            // Every computer with an agent at it opens that agent's monitor. Esc returns to the same agent, list and floor.
            int lit = 0;
            const auto desks = shownDesks;
            for (const auto& d : desks) {
                const auto f = frameOf(d);
                const float cx = std::round((f.left + f.right) / 2), cy = std::round((f.top + f.bottom) / 2);
                selectedAgent = "github-status";
                paintAll();
                click(cx, cy);
                if (d.owner.empty()) { CHECK(!computer::showing && selectedAgent == "github-status"); continue; }
                ++lit;
                CHECK(computer::showing && computer::agent == d.owner && computer::app == plant && selectedAgent == d.owner && drawn());
                // It covers the page under the banner: no floor, lists, cards or their actions.
                CHECK(floorScroll.area.bottom <= floorScroll.area.top && agentScroll.area.bottom <= agentScroll.area.top && detailScroll.area.bottom <= detailScroll.area.top);
                CHECK(lone("Room options") == 0 && lone(d.name + "\xE2\x80\x99s computer\nClick to see its work") == 0 && lone(openTip) == 0);
                const auto agentsAt = agentScroll.y;
                const auto where = markers;
                key(VK_ESCAPE);
                CHECK(!computer::showing && selectedAgent == d.owner && agentScroll.y == agentsAt && floorScroll.area.bottom > floorScroll.area.top);
                CHECK(where.size() == markers.size());
            }
            CHECK(lit >= 3);

            // The current demo: its picture, Enter opens the page once, and a held or doubled Enter adds nothing.
            selectedAgent = "designer";
            paintAll();
            key('C');
            CHECK(computer::showing && computer::shown.kind == demo::Kind::Page && computer::shown.timing == demo::Timing::Current);
            CHECK(!showLive && live.steps.size() == 1 && live.steps[0].detail == "Reading the schedule now.");  // Its steps, with Live work closed.
            waitPicture();
            CHECK(computer::picture && computer::picture->state == demo::PictureStatus::Ready && computer::bitmap && inkIn(0x285ac8) > 100);
            CHECK(inkIn(0x3a1f24) == 0);  // No red line while live.
            key(VK_RETURN);
            CHECK(shellOpened.size() == 1 && fs::equivalent(shellOpened.back(), page));
            key(VK_RETURN);  // The second half of a double-click, or a quick second press.
            computer::launched = 0;
            key(VK_RETURN, true);  // Held down.
            CHECK(shellOpened.size() == 1);
            const auto button = computer::openAt;
            CHECK(button.right > button.left);
            click((button.left + button.right) / 2, (button.top + button.bottom) / 2);
            CHECK(shellOpened.size() == 2 && fs::equivalent(shellOpened.back(), page));
            click((button.left + button.right) / 2, (button.top + button.bottom) / 2);  // A double-click.
            CHECK(shellOpened.size() == 2);
            {   // Real queued clicks, with their own times: a slow shell never turns a double-click into two pages, and a later click still opens one.
                const size_t before = shellOpened.size();
                const LPARAM at = MAKELPARAM(int((button.left + button.right) / 2), int((button.top + button.bottom) / 2));
                auto queued = [&](int clicks) {
                    for (int i = 0; i < clicks; ++i) PostMessageW(window, WM_LBUTTONDOWN, 0, at);
                    MSG m;
                    for (int i = 0; i < clicks && PeekMessageW(&m, window, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_REMOVE); ++i) proc(nullptr, m.message, m.wParam, m.lParam);
                    paintAll();
                };
                computer::launched = 0;
                shellTakes = GetDoubleClickTime() + 200;
                queued(2);
                CHECK(shellOpened.size() == before + 1);
                shellTakes = 0;
                queued(1);
                CHECK(shellOpened.size() == before + 2);
                shellOpened.resize(before);
            }
            // Deleted after it was shown: rechecked at the press, not opened, and it says why.
            computer::launched = 0;
            fs::remove(page);
            key(VK_RETURN);
            CHECK(shellOpened.size() == 2 && computer::refused == demo::notOpened && computer::showing);
            files();
            rebuild(); paintAll();
            CHECK(computer::refused.empty() && computer::shown.kind == demo::Kind::Page);  // The page is back, so the line goes.
            // Paused: the red line, and the label keeps its time but is no longer green.
            const int green = inkIn(0x203332);  // The live label's fill. Open demo and Live office use it too.
            paused = true; paintAll();
            CHECK(inkIn(0x3a1f24) > 100 && inkIn(0x203332) < green);
            paused = false; paintAll();
            CHECK(inkIn(0x3a1f24) == 0 && inkIn(0x203332) == green);
            // An older picture says so. A damaged one says it can't be read, and the steps show instead.
            made::put(shot, made::png(64, 44, 40, 90, 200), 1);
            rebuild(); waitPicture();
            CHECK(computer::picture && computer::picture->state == demo::PictureStatus::Older && inkIn(0x33291c) > 100 && drawn());
            auto broken = made::png(64, 44, 40, 90, 200);
            broken[broken.size() - 20] ^= 1;
            made::put(shot, broken, 30);
            rebuild(); waitPicture();
            CHECK(computer::picture && computer::picture->state == demo::PictureStatus::Unreadable && !computer::bitmap && drawn());
            fs::remove(shot);
            rebuild(); paintAll();
            CHECK(computer::picture && computer::picture->state == demo::PictureStatus::Missing && drawn());
            files();
            // The monitor stays with its agent and follows new records: Current becomes Latest.
            snapshot.projects[0].tasks[0].status = "complete";
            rebuild(); paintAll();
            CHECK(computer::showing && computer::agent == "designer" && computer::shown.timing == demo::Timing::LatestTaskNotInProgress);
            snapshot.projects[0].tasks[0].status = "in progress";
            // Disconnected: the last snapshot decides, and the red line gives its time.
            snapshot.updated = nowMs() - 60000;
            for (auto& x : snapshot.sessions) x.time = std::min(x.time, snapshot.updated - 30000);
            rebuild(); paintAll();
            CHECK(!view.fresh && computer::shown.timing == demo::Timing::CurrentAsOf && inkIn(0x3a1f24) > 100 && drawn());
            snapshot.updated = nowMs();
            rebuild(); paintAll();

            // On the monitor, the other keys change nothing underneath. Long steps scroll by keys and wheel.
            const auto floorBefore = view.workspace;
            for (WPARAM k : {WPARAM(VK_UP), WPARAM(VK_DOWN), WPARAM(VK_NEXT), WPARAM(VK_PRIOR), WPARAM('L'), WPARAM('A'), WPARAM('D'), WPARAM('1'), WPARAM('2'), WPARAM('M'), WPARAM('S'), WPARAM('W'), WPARAM('C')}) key(k);
            CHECK(computer::showing && selectedAgent == "designer" && view.workspace == floorBefore && !showLive && !showManagement && !showStudio && away::selected == false);
            fs::remove(shot);  // Words and steps instead of the picture.
            rebuild(); paintAll();
            for (int i = 0; i < 60; ++i) live.steps.push_back({Step::Tool, nowMs() - i * 1000, "Read", "F:\\Plant\\design\\shift\\notes-" + std::to_string(i) + ".md"});
            paintAll();
            CHECK(computer::scroll.max > 0 && computer::scroll.y == 0);
            key(VK_NEXT);
            CHECK(computer::scroll.y > 0 && selectedAgent == "designer");
            const auto a = computer::scroll.area;
            proc(nullptr, WM_MOUSEWHEEL, MAKEWPARAM(0, 120 * 20), MAKELPARAM(int((a.left + a.right) / 2), int((a.top + a.bottom) / 2)));
            paintAll();
            CHECK(computer::scroll.y == 0);
            // New steps keep the reader's place further down, and show at once at the top.
            auto arrives = [&] {
                std::ofstream(fs::path(logs()) / "sample-designer.jsonl", std::ios::binary | std::ios::app) << R"({"type":"assistant","timestamp":"2026-12-14T14:32:00Z","message":{"content":[{"type":"text","text":"One more step."}]}})" "\n";
                const size_t had = live.steps.size();
                rebuild(); paintAll();
                CHECK(live.steps.size() == had + 1);
                return live.steps.back().height;
            };
            arrives();
            CHECK(computer::scroll.y == 0);
            computer::scroll.y = 300; paintAll();
            const float grown = arrives();
            CHECK(grown > 0 && std::abs(computer::scroll.y - 300 - grown) < .5f);
            live.steps.clear();
            files();
            key(VK_ESCAPE);
            CHECK(!computer::showing && selectedAgent == "designer");

            // Open computer is in the details, just before View live work, and opens the same monitor.
            paintAll();
            size_t at = hits.size();
            for (size_t i = 0; i < hits.size(); ++i) if (hits[i].tip == openTip) at = i;
            CHECK(at + 1 < hits.size() && hits[at + 1].r.top == hits[at].r.top && hits[at + 1].r.left > hits[at].r.right);
            if (at < hits.size()) click((hits[at].r.left + hits[at].r.right) / 2, (hits[at].r.top + hits[at].r.bottom) / 2);
            CHECK(computer::showing && computer::agent == "designer");
            // The Close button returns too.
            const float right = target->GetSize().width - 14 - 16;
            for (auto& h : vector<Hit>(hits)) if (h.r.top > 100 && h.r.top < 150 && std::abs(h.r.right - right) < 1) { click(h.r.left + 5, h.r.top + 5); break; }
            CHECK(!computer::showing && selectedAgent == "designer");

            // A test program: question and result, no picture, nothing to open, and Enter does nothing.
            selectedAgent = "programmer"; paintAll(); key('C');
            CHECK(computer::showing && computer::shown.kind == demo::Kind::TestProgram && computer::shown.question == "Does blue run first?" && computer::shown.result == "Yes.");
            CHECK(computer::openAt.right <= computer::openAt.left && drawn());
            key(VK_RETURN);
            CHECK(shellOpened.size() == 2);
            key(VK_ESCAPE);
            // Waiting for the customer, no demo: live steps. Not working: last recorded steps.
            for (const char* who : {"programmer-two", "meitner"}) {
                selectedAgent = who; paintAll(); key('C');
                CHECK(computer::showing && computer::shown.kind == demo::Kind::NoRecord && drawn());
                CHECK(computer::shown.busy == (string(who) == "programmer-two"));
                key(VK_RETURN);
                CHECK(shellOpened.size() == 2);
                // No log at all says what Live work says. A log without steps says so instead.
                CHECK(live.steps.empty() && computer::stepsNote() == "This agent's session log could not be found.");
                const auto missing = frame();
                const fs::path log = fs::path(logs()) / (string("sample-") + who + ".jsonl");
                made::put(log, R"({"type":"system"})" "\n", 0);
                rebuild(); paintAll();
                CHECK(live.steps.empty() && live.problem.empty() && computer::stepsNote() == demo::noSteps && frame() != missing);
                fs::remove(log);
                key(VK_ESCAPE);
            }
            {   // Two sessions, one waiting for an answer: the steps are that session's too. After closing, Live work has its own again.
                Session second = snapshot.sessions[0];
                second.id = "sample-designer-b"; second.time -= 60000; second.request.text = "Blue or green?";
                snapshot.sessions.push_back(second);
                made::put(fs::path(logs()) / "sample-designer-b.jsonl", R"({"type":"assistant","timestamp":"2026-12-14T14:31:00Z","message":{"content":[{"type":"text","text":"Asking about the colour."}]}})" "\n", 0);
                files(); rebuild();
                selectedAgent = "designer"; showLive = true; paintAll(); key('C');
                CHECK(liveSession()->id == "sample-designer" && computer::session()->id == "sample-designer-b");
                CHECK(live.steps.size() == 1 && live.steps[0].detail == "Asking about the colour.");
                key(VK_ESCAPE);
                CHECK(live.steps.size() == 1 && live.steps[0].detail == "Reading the schedule now.");
                showLive = false;
                snapshot.sessions.pop_back();
                view = {}; rebuild(); paintAll();
            }
            // Without a desk: C still opens it, and it says where the agent is.
            string standing;
            for (const auto& ag : view.agents)
                if (demo::hasComputer(ag) && std::none_of(shownDesks.begin(), shownDesks.end(), [&](auto& d) { return d.owner == ag.id; })) standing = ag.id;
            CHECK(!standing.empty());
            selectedAgent = standing; paintAll(); key('C');
            CHECK(computer::showing && computer::agent == standing && computer::whereNow(*computer::owner()) == "standing in Operations");
            markers[standing].position.x += 40;  // Still on its way: the place it is going to, which stays true.
            CHECK(computer::whereNow(*computer::owner()) == "standing in Operations");
            markers[standing].position.x -= 40;
            key(VK_ESCAPE);
            // GitHub status: no Open computer, and C does nothing. Nor does C held, Ctrl+C, or c in Agent Studio.
            selectedAgent = "github-status"; paintAll();
            CHECK(lone(openTip) == 0);
            key('C');
            CHECK(!computer::showing);
            selectedAgent = "designer"; paintAll();
            key('C', true);
            CHECK(!computer::showing);
            BYTE keys[256]{};
            keys[VK_CONTROL] = 0x80; SetKeyboardState(keys); ownKeys = true;
            key('C');
            keys[VK_CONTROL] = 0; SetKeyboardState(keys); ownKeys = false;
            CHECK(!computer::showing);
            showStudio = true; key('C');
            CHECK(!computer::showing);
            showStudio = false;
            // Another page closes it: the banner's list, Agent Studio, or a match chosen in Find.
            key('C'); CHECK(computer::showing);
            showManagement = true; paintAll();
            CHECK(!computer::showing);
            showManagement = false; paintAll();
            key('C');
            onFind = [&](HWND dlg) { hit(dlg, VK_ESCAPE); return result(dlg); };
            ctrlF(); paintAll();
            CHECK(computer::showing && computer::agent == "designer");  // Find closed without a choice.
            onFind = [&](HWND dlg) { type(dlg, L"meitner"); hit(dlg, VK_RETURN); return result(dlg); };
            ctrlF(); paintAll();
            CHECK(!computer::showing && selectedAgent == "meitner");
            // Its agent leaves the records: the monitor closes, and never shows another agent's work.
            selectedAgent = "designer"; paintAll(); key('C');
            std::erase_if(snapshot.sessions, [](const Session& s) { return s.role == "designer"; });
            view = {}; rebuild(); paintAll();
            CHECK(!computer::showing);
            std::cout << "R29 monitor at " << w << ": " << lit << " computers opened and closed, " << shellOpened.size() << " pages handed to the shell\n";
        }
        // Long details: Open demo stays whole and works, and the last word of the text is reached by wheel and by keys.
        struct Window { int w, h; };
        for (const Window g : {Window{1240, 880}, {860, 880}, {860, 700}}) {
            size(g.w, g.h);
            files(); records(); paintAll();
            auto& maker = snapshot.sessions[0];
            auto words = [](size_t n) { string s; for (int i = 0; s.size() < n; ++i) s += "word" + std::to_string(i) + " "; s.resize(n - 5); return s + "last."; };
            selectedAgent = "designer"; paintAll(); key('C');
            CHECK(computer::showing && computer::details.max == 0 && computer::openAt.right > computer::openAt.left);  // Short text has no scroll bar.
            for (const bool stopped : {false, true}) for (const bool pictured : {true, false}) for (int text = 0; text < 4; ++text) {
                during = "R29 details at " + std::to_string(g.w) + "x" + std::to_string(g.h) + (stopped ? " paused" : " live") + (pictured ? " picture" : " steps") + " text " + std::to_string(text);
                paused = stopped;
                files();
                if (!pictured) fs::remove(shot);
                maker.request.text = text == 0 ? words(2600) : "";
                maker.task = text == 1 ? words(280) : "Check pump order";
                maker.action = text == 1 ? words(280) : "Reading the schedule";
                snapshot.projects[0].tasks[0].title = text == 2 ? words(3000) : "Shift preview";
                if (text == 3) fs::remove(page);  // Then the refusal takes room too.
                if (text != 3) rebuild();
                computer::launched = 0;
                shellOpened.clear();
                if (pictured && text) { paintAll(); CHECK(computer::bitmap); }  // Longer or shorter text resizes the picture. It never blinks to the steps.
                waitPicture();
                if (!pictured) { live.steps.assign(60, {Step::Tool, nowMs(), "Read", "notes.md"}); paintAll(); }
                const auto& d = computer::details;
                auto whole = [&] {
                    const auto o = computer::openAt;
                    const auto page = target->GetSize();
                    return o.right > o.left && std::abs(o.bottom - o.top - 26) < .01f && o.bottom <= page.height - 28 && o.right <= page.width - 14 && o.top > 150 &&
                        (g.w < 900 || o.top >= d.area.bottom) && (g.w >= 900 || o.left >= d.area.right);
                };
                if (text == 3) {
                    key(VK_RETURN);
                    CHECK(shellOpened.empty() && computer::refused == demo::notOpened && whole());
                    files(); rebuild(); paintAll();
                    continue;
                }
                CHECK(whole() && d.area.bottom <= target->GetSize().height - 25);
                CHECK(d.content + .5f >= measure(text == 0 ? maker.request.text : maker.task + "\n" + maker.action, Body, g.w < 900 ? (g.w - 100) / 2.3f : 280).height);  // All of it, never shortened.
                if (text == 0 || (text == 1 && g.h == 700)) CHECK(d.max > 0 && d.y == 0);
                if (text == 2) CHECK(d.max == 0 || g.w >= 900);
                key(VK_RETURN);
                CHECK(shellOpened.size() == 1);
                computer::launched = 0;
                click((computer::openAt.left + computer::openAt.right) / 2, (computer::openAt.top + computer::openAt.bottom) / 2);
                CHECK(shellOpened.size() == 2);
                // The wheel moves only the part under the pointer.
                const float screenAt = computer::scroll.y;
                proc(nullptr, WM_MOUSEWHEEL, MAKEWPARAM(0, WORD(-120 * 100)), MAKELPARAM(int(d.area.left + 20), int(d.area.top + 10)));
                paintAll();
                CHECK(d.y == d.max && computer::scroll.y == screenAt && whole());
                if (text == 0 && g.h == 880 && !stopped) { const float was = d.y; maker.request.text += " More?"; rebuild(); paintAll(); CHECK(was > 0 && d.y == 0); }  // A new question starts at the top.
                for (int i = 0; i < 40; ++i) key(VK_PRIOR);
                CHECK(d.y == 0 && (pictured || computer::scroll.y == 0));
                key(VK_DOWN);
                CHECK(d.y == std::min(60.f, d.max) && computer::scroll.y == (pictured ? screenAt : 60));
                for (int i = 0; i < 40; ++i) key(VK_NEXT);
                CHECK(d.y == d.max && (pictured || (computer::scroll.max > 0 && computer::scroll.y == computer::scroll.max)) && whole());
            }
            paused = false;
            key(VK_ESCAPE);
            std::cout << "R29 details at " << g.w << "x" << g.h << ": long question, long steps, long title and a refusal, live and paused, with picture and steps\n";
        }
        computer::close();
        while (computer::reader.pending()) { computer::poll(); Sleep(5); }
        onFind = nullptr;
        snapshot = {}; view = {}; seats.clear(); markers.clear();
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
