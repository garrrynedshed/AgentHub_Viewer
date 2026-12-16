// AgentHub desktop: the Live office, drawn with Direct2D.
// Usage: AgentHub.exe [--snapshot file [--layout file]]
// A custom snapshot never starts the watcher, and changes to the floor are saved only with a floor file of its own.
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <d2d1.h>
#include <dwmapi.h>
#include <dwrite.h>
#include <shellapi.h>
#include <winhttp.h>
#include <algorithm>
#include <climits>
#include <cmath>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <map>
#include <optional>
#include <set>
#include "demo_monitor.hpp"
#include "demo_picture.hpp"
#include "desk_targets.hpp"
#include "find.hpp"
#include "live.hpp"
#include "lounge.hpp"
#include "manage.hpp"
#include "model.hpp"
#include "name_tags.hpp"
#include "office_colors.hpp"
#include "office_layout.hpp"
#include "run_stats.hpp"
#include "secrets.hpp"
#include "studio.hpp"
#include "studio_skills.hpp"
#include "waiting.hpp"

using std::string;
using std::vector;
using std::wstring;

// ---------- Text and time ----------
static wstring wide(const string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}
static string utf8(const wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}
static const int64_t epochGap = 116444736000000000LL;  // 1601 to 1970 in 100 ns units.
static int64_t nowMs() {
    FILETIME f;
    GetSystemTimeAsFileTime(&f);
    return ((int64_t(f.dwHighDateTime) << 32 | f.dwLowDateTime) - epochGap) / 10000;
}
static string localTime(int64_t ms, bool clock = false) {
    if (!ms) return clock ? "" : "Time not recorded";
    int64_t ticks = ms * 10000 + epochGap;
    FILETIME f{DWORD(ticks), DWORD(ticks >> 32)};
    SYSTEMTIME utc, local;
    FileTimeToSystemTime(&f, &utc);
    SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local);
    wchar_t d[64] = L"", t[64] = L"";
    GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &local, L"MMM d", d, 64, nullptr);
    GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, clock ? 0 : TIME_NOSECONDS, &local, nullptr, t, 64);
    return clock ? utf8(t) : utf8(wstring(d) + L", " + t);
}
static string ago(int64_t ms) {
    int64_t m = std::max<int64_t>(0, nowMs() - ms) / 60000;
    if (!ms) return "";
    return m < 1 ? "just now" : m < 60 ? std::to_string(m) + "m ago" : m < 1440 ? std::to_string(m / 60) + "h ago" : std::to_string(m / 1440) + "d ago";
}

// ---------- State ----------
struct Scroll { float y = 0, max = 0, content = 0; D2D1_RECT_F area{}; };
struct Hit { D2D1_RECT_F r; std::function<void()> click; string tip; };
using Point = office::Point;

static HWND window;
static wstring root, snapshotPath, floorPath;  // floorPath: the floor every app used to share. Each app's own is beside it.
static bool ownSnapshot = false, paused = false, showTasks = false, showLive = false, liveGrew = false, showManagement = false;
static string selectedFloor, selectedAgent, selectedSession, problem;
static Snapshot snapshot;
static View view;
static LiveLog live;
static Management manage;
static WaitList waits;   // R15: built once per snapshot; the banner and Overview both draw it.
static FILETIME lastWrite{};
static int64_t watcherStarted = 0;
static const int64_t opened = nowMs();
static std::set<string> openTurns, filters;
static std::map<string, office::Walker> markers;
static office::IdleSince idle;
static std::map<string, std::map<string, office::Seat>> seats;  // By workspace and agent.
static std::map<string, vector<OfficeRecord>> officeRecords;  // By workspace, like the floors.
static std::map<std::pair<string, string>, string> officeWaiting;  // Why an agent's office isn't built yet.
static Scroll agentScroll, detailScroll, feedScroll, floorScroll, liveScroll, pageScroll;
static std::map<string, office::SavedFloor> floors;  // By appKey.
static string shownFloor;  // The app whose floor is drawn.
static bool savesFloors = true, menuOpen = false;
static vector<std::pair<int, D2D1_RECT_F>> floorCells;
static int draggedSlot = -1;
static POINT dragOrigin{};
static Point floorOrigin{}, roomGrab{};
static float floorScale = 1.f, dragScale = 1.f;
static vector<office::DeskTarget> shownDesks;  // R29: this frame's computers. An empty owner is a dark screen.
static ULONGLONG roomLiftStarted = 0;
static bool draggingRoom = false;
static bool placingOffices = false;
static int boxStart = -1, boxEnd = -1;
static void addRoom(int slot);
static void roomOptions(int slot, float x, float y);
static void rebuildStats();
static studio::Settings badgeSettings;
static studio::SkillCatalog skillCatalog;
static bool showStudio = false, showSkillSources = false, showCodexSkills = false;
static std::filesystem::path codexSkillWorkspace;
static vector<studio::CodexSkill> codexSkills, claudeSkills;
static vector<studio::ClaudeRole> claudeRoles;
static string claudeSkillNotice;
static string studioAgentId;
static int studioFocus = -1;
static Scroll skillScroll;
static vector<Hit> studioControls;
static vector<Hit> hits;
static POINT mouse{-1, -1};
static string activeTip;
static Scroll tipScroll;
static float scale = 1;
// R26: the item Find opened, marked until the next click or page change. task: its ID, if it is one line of the row.
static struct { string key, task, where; bool scroll = false; D2D1_RECT_F spot{}; } landing;
namespace finder {
static bool showing = false;
static const char* const tip = "Find an agent, task, requirement or idea (Ctrl+F)";
static void land(const string& key, D2D1_RECT_F row, const Row* r = nullptr, D2D1_RECT_F body = {});
}
namespace computer {  // R29: an agent's monitor (monitor.inl). It covers the page, so Live office is underneath.
static bool showing = false;
static void open(const string& id);
static void close();
static void refresh();
static const Session* session();
}

static ID2D1Factory* factory;
static IDWriteFactory* writer;
static ID2D1HwndRenderTarget* target;
static ID2D1SolidColorBrush* brush;
enum Font { Body, Bold, Small, Title, Mono, Pixel, Code, Big, NameTag, FontCount };
static IDWriteTextFormat* fonts[FontCount];

const UINT Bg = 0x0d1018, Panel = 0x141925, Line = 0x272f40, Muted = 0x98a5bb, Text = 0xedf2fc, Accent = 0x79e0c6, Amber = 0xefb978, Red = 0xf3a99d, Raised = 0x1d2636, Quiet = 0x64728a;

static void redraw() { InvalidateRect(window, nullptr, FALSE); }
static const Agent* currentAgent() {
    for (auto& a : view.agents) if (a.id == selectedAgent) return &a;
    return nullptr;
}
// The session Live work follows: the one picked, else the agent's busiest or newest.
static const Session* liveSession() {
    const Agent* a = currentAgent();
    if (!a || a->members.empty()) return nullptr;
    for (auto* m : a->members) if (m->id == selectedSession) return m;
    return a->working.empty() ? a->members[0] : a->working[0];
}
static string taskSkills(const Session& session) {
    string result;
    for (const auto& skill : session.skills) result += (result.empty() ? "" : ", ") + skill;
    return result.empty() ? "No skill activity recorded for this turn" : "Skills loaded or read this turn · " + result;
}
static void followLive() {
    if ((!showLive && !computer::showing) || showManagement) return;  // R29: the monitor shows the steps too.
    if (const Session* s = computer::showing ? computer::session() : liveSession()) liveGrew |= live.follow(*s);
}
static office::SavedFloor& floorOf(const string& app) {
    const auto [found, first] = floors.try_emplace(appKey(app));
    if (first) found->second = office::readFloor(floorPath, app);
    if (!savesFloors) found->second.file.clear();
    return found->second;
}
// The rooms drawn are always the shown app's plan itself. A copy could miss a reread and then be saved over the real floor.
static const office::Layout& officeLayout() { return floorOf(shownFloor).plan; }
// Where an agent is, or is walking to.
static const office::Seat& seatOf(const Agent& a) { return seats[view.workspace][a.id]; }
static void reseat() { office::seatAgents(seats[view.workspace], office::residents(snapshot, view, officeLayout(), idle, nowMs()), officeLayout(), view.fresh); }
// The agents whose lounge session is in this room, but for one. Nothing old passes for live.
static vector<string> sessionIn(int room, const Agent* but = nullptr) {
    vector<string> names;
    if (view.fresh) for (const auto& a : view.agents) if (&a != but && office::inSession(a) && seatOf(a).room == room) names.push_back(office::signName(a));
    return names;
}
static string loungeLine(const Agent& a) {
    const int room = seatOf(a).room;
    if (!view.fresh || !office::inSession(a)) return officeLayout().roomType(room) == office::RoomType::Lounge ? "In the lounge" : "";
    const auto others = sessionIn(room, &a);
    return others.empty() ? "In a lounge session" : "In a lounge session with " + office::joined(others);
}
// Every app has its own rooms, so nothing held, half placed or walking on the last floor carries over.
static void showFloor() {
    shownFloor = view.workspace;
    if (GetCapture() == window) ReleaseCapture();  // WM_CAPTURECHANGED lets go of the room or the box.
    placingOffices = false;
    markers.clear();
    hits.clear();
    floorCells.clear();
}
static void rebuild() {
    const string previousFloor = view.workspace;
    view = buildView(snapshot, selectedFloor, nowMs());
    waits = buildWaitList(snapshot);
    if (selectedFloor.empty() && previousFloor != view.workspace) {
        filters.clear();
        markers.clear();
        selectedAgent.clear();
        selectedSession.clear();
        agentScroll.y = detailScroll.y = feedScroll.y = liveScroll.y = 0;
    }
    if (selectedFloor.empty() && std::any_of(view.floors.begin(), view.floors.end(),
            [](const Floor& floor) { return floor.path == view.workspace && !floor.active.empty(); }))
        selectedFloor = view.workspace;
    if (shownFloor != view.workspace) showFloor();
    if (!currentAgent()) selectedAgent = view.agents.empty() ? "" : view.agents[0].id;
    if (showManagement) manage = buildManagement(snapshot, nowMs(), [](int64_t t) { return localTime(t); });
    reseat();
    static bool connected = false;
    if (!connected) markers.clear();  // The viewer just started: nobody walks to where they already were.
    connected |= view.fresh;
    followLive();
    computer::refresh();
    rebuildStats();
    redraw();
}
static void setManagement(bool on) { showManagement = on; rebuild(); }
static void pickAgent(const string& id, const string& session = "") {
    if (id != selectedAgent) detailScroll.y = 0;
    selectedAgent = id;
    selectedSession = session;
    liveScroll.y = 0;
    followLive();
    redraw();
}
static void pickFloor(const string& path, const string& agent = "") {
    if (path != view.workspace) { filters.clear(); markers.clear(); agentScroll.y = feedScroll.y = 0; }
    selectedFloor = path;
    selectedAgent = agent;
    selectedSession.clear();
    detailScroll.y = liveScroll.y = 0;
    rebuild();
}
static void setLive(bool on) {
    showLive = on;
    liveScroll.y = 0;
    if (!on) liveScroll.area = {};
    followLive();
    redraw();
}

static void ensureWatcher() {
    if (ownSnapshot) return;
    if (HANDLE m = OpenMutexW(SYNCHRONIZE, FALSE, L"Local\\AgentHub_ViewPlatform_Watcher")) { CloseHandle(m); return; }
    if (nowMs() - watcherStarted < 30000) return;
    watcherStarted = nowMs();
    wchar_t system[MAX_PATH];
    GetSystemDirectoryW(system, MAX_PATH);
    wstring exe = wstring(system) + L"\\WindowsPowerShell\\v1.0\\powershell.exe";
    wstring command = L"\"" + exe + L"\" -NoProfile -NonInteractive -WindowStyle Hidden -ExecutionPolicy Bypass -File \"" + root + L"\\watch-office.ps1\"";
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, root.c_str(), &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

// Reads a file that changed since `seen`, and updates `seen`. False if it can't be opened.
static bool readChanged(const wstring& path, FILETIME& seen, string& text) {
    // Sharing delete access lets the watcher replace the file while it is being read.
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    FILETIME t{};
    LARGE_INTEGER size{};
    GetFileTime(f, nullptr, nullptr, &t);
    GetFileSizeEx(f, &size);
    if (CompareFileTime(&t, &seen) != 0 && size.QuadPart < 256 * 1024 * 1024) {
        text.resize(size_t(size.QuadPart));
        DWORD got = 0;
        if (ReadFile(f, text.data(), DWORD(text.size()), &got, nullptr)) {
            text.resize(got);
            seen = t;
        }
    }
    CloseHandle(f);
    return true;
}
static void load() {
    FILETIME t = lastWrite;
    string text;
    if (!readChanged(snapshotPath, t, text)) { if (!snapshot.updated) problem = "Waiting for the first agent snapshot"; return; }
    if (CompareFileTime(&t, &lastWrite) == 0) return;
    try {
        Snapshot next = readSnapshot(text);
        string floor = view.workspace;
        view = {};  // The old view points into the old snapshot.
        view.workspace = floor;
        snapshot = std::move(next);
        office::trackIdle(idle, snapshot);
        lastWrite = t;
        problem.clear();
        officeRecords.clear();
        for (auto& p : snapshot.projects) officeRecords[p.path] = promotedOffices(snapshot, p.board, p.path, p.board.problems);
    } catch (const std::exception&) { problem = "The agent snapshot could not be read"; }
}

// A trusted lounge hook requests a short-lived seat report while it has a draft.
// No session IDs, titles or messages leave the viewer. Never use a replay floor.
static string loungeSeats(const View& floor, const office::Layout& plan, int64_t now, const string& nonce) {
    if (!floor.fresh || paused || !problem.empty() || appKey(floor.workspace)!=appKey(utf8(root))) return {};
    auto people=office::residents(snapshot,floor,plan,idle,now);
    auto& assigned=seats[floor.workspace];
    office::seatAgents(assigned,people,plan,true);
    string report=std::to_string(now)+"\t"+std::to_string(snapshot.updated)+"\t"+nonce+"\t"+floor.workspace+"\n";
    for (const auto& a:people) {
        const auto& seat=assigned.at(a.id);
        if (!a.rests || a.session || seat.session || plan.roomType(seat.room)!=office::RoomType::Lounge ||
            seat.index<0 || seat.index>=office::loungeSeats || plan.slotFor(seat.room)<0) continue;
        auto role=office::roleKey(a.id);
        std::replace(role.begin(),role.end(),' ','-');
        if (role.empty() || role.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-")!=string::npos) continue;
        report+=role+"\t"+std::to_string(seat.room)+"\t"+std::to_string(seat.index)+"\n";
    }
    return report;
}
static void reportLounge() {
    if (ownSnapshot) return;
    const auto now=nowMs();
    int64_t request=0;
    string nonce;
    std::ifstream input((root+L"\\lounge-request.local.txt").c_str());
    if (!(input>>request>>nonce) || request>now || now-request>10000 || nonce.size()!=32 ||
        nonce.find_first_not_of("0123456789abcdef")!=string::npos) return;
    input.close();
    string report;
    if (!paused && view.fresh && problem.empty()) {
        const auto app=utf8(root);
        const bool shown=appKey(view.workspace)==appKey(app);
        const auto other=shown?View{}:buildView(snapshot,app,now);
        const auto& floor=shown?view:other;
        auto& saved=floorOf(app);
        if (office::standInNotice(saved).empty()) report=loungeSeats(floor,saved.plan,now,nonce);
    }
    const auto file=root+L"\\lounge-seats.local.txt";
    const auto temp=file+L"."+std::to_wstring(GetCurrentProcessId())+L".tmp";
    // CREATE_NEW avoids following an existing link or clobbering another writer.
    auto handle=CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (handle==INVALID_HANDLE_VALUE) return;
    DWORD written=0;
    bool ok=WriteFile(handle,report.data(),DWORD(report.size()),&written,nullptr) && written==report.size();
    CloseHandle(handle);
    if (!ok || !MoveFileExW(temp.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING)) DeleteFileW(temp.c_str());
}
static void addOffices();
static void rereadFloors();
namespace away { static void update(); }
static void tick() {
    ensureWatcher();
    rereadFloors();
    if (!paused) { load(); rebuild(); addOffices(); }
    else rebuildStats();
    reportLounge();
    away::update();
}

static void respond(const Session& s) {
    if (s.codex()) ShellExecuteW(window, L"open", (L"codex://threads/" + wide(s.id)).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

// ---------- Drawing ----------
static D2D1_RECT_F box(float x, float y, float w, float h) { return D2D1::RectF(x, y, x + w, y + h); }
static bool inside(const D2D1_RECT_F& r, float x, float y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }
static bool hovered(const D2D1_RECT_F& r) { return inside(r, mouse.x / scale, mouse.y / scale); }
static ID2D1Brush* ink(UINT rgb, float alpha = 1) { brush->SetColor(D2D1::ColorF(rgb, alpha)); return brush; }
static void fill(D2D1_RECT_F r, UINT c, float radius = 0) {
    if (radius) target->FillRoundedRectangle(D2D1::RoundedRect(r, radius, radius), ink(c));
    else target->FillRectangle(r, ink(c));
}
static void outline(D2D1_RECT_F r, UINT c, float radius) {
    r.left += .5f; r.top += .5f; r.right -= .5f; r.bottom -= .5f;
    target->DrawRoundedRectangle(D2D1::RoundedRect(r, radius, radius), ink(c));
}
static void dot(float x, float y, float r, UINT c) { target->FillEllipse(D2D1::Ellipse({x, y}, r, r), ink(c)); }

static IDWriteTextLayout* layout(const string& s, Font f, float w, bool wrap) {
    wstring t = wide(s);
    IDWriteTextLayout* l = nullptr;
    writer->CreateTextLayout(t.c_str(), UINT32(t.size()), fonts[f], std::max(1.f, w), 10000, &l);
    if (l && wrap) l->SetWordWrapping(DWRITE_WORD_WRAPPING_EMERGENCY_BREAK);
    if (l && !wrap) {
        IDWriteInlineObject* dots = nullptr;
        DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        l->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        writer->CreateEllipsisTrimmingSign(fonts[f], &dots);
        l->SetTrimming(&trim, dots);
        if (dots) dots->Release();
    }
    return l;
}
// Draws one trimmed line or wrapped text, and returns its height.
static float text(const string& s, float x, float y, float w, Font f = Body, UINT c = Text, bool wrap = false, bool center = false) {
    IDWriteTextLayout* l = layout(s, f, w, wrap);
    if (!l) return 0;
    if (center) l->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    DWRITE_TEXT_METRICS m{};
    l->GetMetrics(&m);
    target->DrawTextLayout({x, y}, l, ink(c), D2D1_DRAW_TEXT_OPTIONS(D2D1_DRAW_TEXT_OPTIONS_CLIP | 4));  // 4: color emoji
    l->Release();
    return m.height;
}
static D2D1_SIZE_F measure(const string& s, Font f, float w = 2000) {
    DWRITE_TEXT_METRICS m{};
    if (IDWriteTextLayout* l = layout(s, f, w, true)) { l->GetMetrics(&m); l->Release(); }
    return {m.widthIncludingTrailingWhitespace, m.height};
}
static void hit(D2D1_RECT_F r, std::function<void()> click, const string& tip = "", const D2D1_RECT_F* clip = nullptr) {
    if (clip) { r.top = std::max(r.top, clip->top); r.bottom = std::min(r.bottom, clip->bottom); }
    if (r.bottom > r.top) hits.push_back({r, std::move(click), tip});
}
// A text button. Returns its width.
static float buttonWidth(const string& label) { return std::ceil(measure(label, Small).width) + 24; }
static float button(const string& label, float x, float y, std::function<void()> click, bool on = false, const D2D1_RECT_F* clip = nullptr) {
    float w = buttonWidth(label);
    auto r = box(x, y, w, 26);
    fill(r, on ? 0x203332 : hovered(r) ? 0x263248 : 0x1a2130, 6);
    outline(r, on ? 0x487c70 : Line, 6);
    text(label, x, y + 5, w, Small, on ? Accent : Text, false, true);
    hit(r, std::move(click), "", clip);
    return w;
}
static void panel(D2D1_RECT_F r) { fill(r, Panel, 10); outline(r, Line, 10); }
static void beginScroll(Scroll& s, D2D1_RECT_F r) {
    s.area = r;
    target->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
}
static void endScroll(Scroll& s, float content) {
    target->PopAxisAlignedClip();
    float h = s.area.bottom - s.area.top;
    s.content = content;
    s.max = std::max(0.f, content - h);
    if (s.y > s.max) { s.y = s.max; redraw(); }
    if (s.max <= 0) return;
    float bar = std::max(24.f, h * h / content);
    fill(box(s.area.right - 5, s.area.top + (h - bar) * s.y / s.max, 3, bar), 0x3d4a60, 1.5f);
}
static UINT stateColor(const string& s) {
    return s == "Awaiting response" || s == "Collaborating" ? Amber : s == "Working" || s == "Monitoring" ? Accent : Quiet;
}

static int badgeType(const Agent& a) {
    return a.git ? -1 : studio::typeFor(a.badge);
}

static void drawBadgeIcon(int type, D2D1_RECT_F bounds, UINT color, UINT backdrop, bool detail) {
    float unit = (bounds.right - bounds.left) / 22;
    auto point = [&](float x, float y) { return D2D1::Point2F(bounds.left + x * unit, bounds.top + y * unit); };
    auto stroke = [&](float x, float y, float toX, float toY) {
        target->DrawLine(point(x, y), point(toX, toY), ink(color), 1.8f * unit);
    };
    auto rect = [&](float x, float y, float w, float h, UINT inkColor, float radius = 0) {
        fill(box(bounds.left + x * unit, bounds.top + y * unit, w * unit, h * unit), inkColor, radius * unit);
    };
    auto disc = [&](float x, float y, float radius, UINT inkColor) {
        const auto p = point(x, y);
        dot(p.x, p.y, radius * unit, inkColor);
    };
    auto polygon = [&](std::initializer_list<Point> vertices, UINT inkColor) {
        ID2D1PathGeometry* path = nullptr;
        if (FAILED(factory->CreatePathGeometry(&path))) return;
        ID2D1GeometrySink* sink = nullptr;
        if (SUCCEEDED(path->Open(&sink))) {
            const Point first = *vertices.begin();
            sink->BeginFigure(point(first.x, first.y), D2D1_FIGURE_BEGIN_FILLED);
            for (auto vertex = vertices.begin() + 1; vertex != vertices.end(); ++vertex)
                sink->AddLine(point(vertex->x, vertex->y));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            if (SUCCEEDED(sink->Close())) target->FillGeometry(path, ink(inkColor));
            sink->Release();
        }
        path->Release();
    };
    switch (type) {
        case 0: // Flag
            rect(5, 3, 2, 16.5f, color, 1);
            polygon({{7, 4}, {17.5f, 4}, {14.5f, 8.5f}, {17.5f, 13}, {7, 13}}, color);
            break;
        case 1: // Clipboard
            rect(5, 4, 12, 16, color, 1);
            rect(7, 4, 8, 3, backdrop);
            rect(8, 2, 6, 4, color, 1);
            polygon({{7.3f, 13.7f}, {8.7f, 12.3f}, {10.4f, 14}, {13.6f, 10.1f}, {15, 11.4f}, {10.5f, 16.9f}}, backdrop);
            if (detail) disc(11, 4, .8f, backdrop);
            break;
        case 2: // Code brackets
            stroke(7, 6.5f, 2.8f, 11); stroke(2.8f, 11, 7, 15.5f);
            stroke(15, 6.5f, 19.2f, 11); stroke(19.2f, 11, 15, 15.5f); stroke(12.6f, 5, 9.4f, 17);
            break;
        case 3: // Three panes
            rect(3, 5, 16, 14, color);
            rect(5, 9, 4, 8, backdrop); rect(11, 9, 6, 3, backdrop); rect(11, 14, 6, 3, backdrop);
            if (detail) { disc(5.7f, 7, .7f, backdrop); disc(8.1f, 7, .7f, backdrop); }
            break;
        case 4: // Paint palette
            target->FillEllipse(D2D1::Ellipse(point(11, 11.2f), 8.5f * unit, 8.2f * unit), ink(color));
            target->FillEllipse(D2D1::Ellipse(point(17.5f, 17.9f), 4.7f * unit, 4 * unit), ink(backdrop));
            disc(6.5f, 12.5f, 1.5f, backdrop); disc(7.5f, 7.5f, 1.5f, backdrop); disc(13.5f, 6.5f, 1.5f, backdrop);
            if (detail) disc(16.6f, 10.8f, 1.1f, backdrop);
            break;
        case 5: // Graduation cap
            polygon({{11, 4}, {20.5f, 8.5f}, {11, 13}, {1.5f, 8.5f}}, color);
            polygon({{5.5f, 12}, {11, 14.6f}, {16.5f, 12}, {16.5f, 15.5f}, {15, 17}, {11, 18.2f}, {7, 17}, {5.5f, 15.5f}}, color);
            rect(18, 9, 1.6f, 7, color);
            if (detail) disc(11, 8.5f, .8f, backdrop);
            break;
        case 6: // Git branch
            stroke(7, 5, 7, 17); stroke(7, 14, 12, 12.5f); stroke(12, 12.5f, 15.5f, 8.5f);
            disc(7, 4.8f, 2.8f, color); disc(7, 17.2f, 2.8f, color); disc(15.5f, 8.5f, 2.8f, color);
            if (detail) { disc(7, 4.8f, 1.1f, backdrop); disc(7, 17.2f, 1.1f, backdrop); disc(15.5f, 8.5f, 1.1f, backdrop); }
            break;
        default: // Person
            disc(11, 7, 4, color);
            polygon({{3.5f, 19}, {4.5f, 15.5f}, {7, 13.2f}, {11, 12.5f}, {15, 13.2f}, {17.5f, 15.5f}, {18.5f, 19}}, color);
            if (detail) rect(12.8f, 15.2f, 2.8f, 1.8f, backdrop);
    }
}

static void drawBadgeTile(int type, const studio::BadgeLook& look, D2D1_RECT_F r, const string& status, bool detail = false, float dotScale = 1) {
    UINT c = studio::colors[look.color].hex;
    bool quiet = stateColor(status) == Quiet;
    UINT backdrop = quiet ? 0x141923 : c;
    fill(r, backdrop, 5);
    if (quiet) outline(r, c, 5);
    drawBadgeIcon(type, r, quiet ? c : 0x141923, backdrop, detail);
    float x = r.right - 2 * dotScale, y = r.top + 2 * dotScale;
    D2D1::Matrix3x2F before;
    target->GetTransform(&before);
    target->SetTransform(D2D1::Matrix3x2F::Scale(dotScale, dotScale, {x, y}) * before);
    dot(x, y, 5.8f, 0x141923);
    if (status == "Working") {
        target->DrawLine({x - 2, y + 2}, {x, y - 2}, ink(Accent), 1.4f);
        target->DrawLine({x, y - 2}, {x + 2, y + 2}, ink(Accent), 1.4f);
        target->DrawLine({x + 2, y + 2}, {x - 2, y + 2}, ink(Accent), 1.4f);
    } else if (status == "Collaborating") {
        dot(x - 2, y, 1.3f, Amber); dot(x + 2, y, 1.3f, Amber);
    } else if (status == "Awaiting response") {
        target->DrawLine({x, y - 3}, {x, y}, ink(Amber), 1.5f);
        dot(x, y + 2, .8f, Amber);
    } else if (status == "Disconnected") {
        target->DrawLine({x - 2, y - 2}, {x + 2, y + 2}, ink(Muted), 1.3f);
        target->DrawLine({x + 2, y - 2}, {x - 2, y + 2}, ink(Muted), 1.3f);
    } else if (status == "Idle") target->DrawLine({x - 2, y}, {x + 2, y}, ink(Muted), 1.3f);
    else target->DrawEllipse(D2D1::Ellipse({x, y}, 2, 2), ink(Muted), 1.3f);
    target->SetTransform(before);
}

// The pixel-art floor plan from office.js.
static void px(float x, float y, float w, float h, UINT c) { target->FillRectangle(box(x, y, w, h), ink(c)); }
static void tiles(float x, float y, float w, float h, UINT base, UINT other, Point corner) {
    px(x, y, w, h, base);
    for (int r = int((y - corner.y) / 16); corner.y + r * 16 < y + h; ++r) for (int c = int((x - corner.x) / 16); corner.x + c * 16 < x + w; ++c) {
        if ((r + c) % 2) continue;
        const float left = std::max(x, corner.x + c * 16), top = std::max(y, corner.y + r * 16);
        px(left, top, std::min(x + w, corner.x + c * 16 + 16) - left, std::min(y + h, corner.y + r * 16 + 16) - top, other);
    }
}
static void plant(float x, float y) {
    px(x+2, y+4, 19, 20, 0x17212c); px(x, y+6, 19, 15, 0x795d59); px(x+2, y+8, 15, 11, 0x344f48);
    px(x+6, y, 7, 16, 0x52957a); px(x+2, y+5, 15, 7, 0x70b591); px(x+7, y+4, 5, 5, 0xa4cda0);
}
static void chair(float x, float y, UINT c = 0x667a99) {
    px(x+2, y+3, 20, 19, 0x182132); px(x+2, y, 16, 16, c); px(x, y+4, 20, 9, c); px(x+3, y+14, 14, 4, 0x344258);
}
static void desk(float x, float y, UINT screen) {
    px(x+4, y+6, 94, 38, 0x17212d); px(x, y, 94, 39, 0x9a7464); px(x, y, 94, 4, 0xc39a81); px(x+3, y+34, 88, 3, 0x6d554f);
    px(x+29, y+4, 34, 17, 0x182331);
    if (screen) { px(x+32, y+6, 28, 11, 0x2b465b); px(x+35, y+9, 19, 2, screen); px(x+35, y+13, 12, 1, screen); }  // R29: 0 is a dark screen.
    px(x+43, y+21, 7, 4, 0x232c38); px(x+35, y+28, 22, 3, 0xd2c0ae); px(x+76, y+11, 9, 11, 0xd2b78f); px(x+79, y+13, 4, 1, 0x9f816d);
    chair(x+37, y+45);
}
static void shelf(float x, float y) {
    px(x+2, y+5, 49, 21, 0x17212d); px(x, y, 49, 21, 0x6e5961); px(x+3, y+4, 43, 12, 0x373247);
    const UINT books[] = {0xaa826c, 0x6e9d99, 0x8477a0, 0xc0a181, 0x79a0bd, 0xa47687};
    for (int i = 0; i < 6; ++i) px(x + 5 + i*7, y+6, 5, 9, books[i]);
}
using office::roomTypeNames;
static string roomName(int i) { return office::roomName(officeLayout(), i, officeRecords[shownFloor]); }

static void drawMeetingTable(float x, float y) {
    px(x+45, y+53, 161, 105, 0x4b4359); px(x+52, y+60, 147, 91, 0x55475a);
    px(x+69, y+88, 116, 42, 0x1d2633); px(x+65, y+82, 116, 42, 0xa17d68); px(x+65, y+82, 116, 4, 0xc3a088);
    for (float seat : {77.f, 111.f, 145.f}) { chair(x+seat, y+61, 0x7b718e); chair(x+seat, y+127, 0x7b718e); }
    px(x+108, y+94, 27, 14, 0xd1bb9f); px(x+113, y+98, 17, 2, 0x8c756d);
    px(x+113, y+103, 13, 2, 0x8c756d); px(x+149, y+98, 7, 7, 0xe0aa87);
}

static void drawWorkshop(float x, float y) {
    px(x+39, y+46, 167, 60, 0x262535);
    px(x+43, y+50, 159, 28, 0x63584d);
    for (float peg : {50.f, 73.f, 96.f, 119.f, 142.f, 165.f, 188.f})
        px(x+peg, y+55, 3, 3, 0x282f38);
    px(x+64, y+54, 4, 18, 0xa6b5bc); px(x+60, y+55, 12, 5, 0xc2cdd0);
    px(x+111, y+56, 14, 4, 0x9fabaf); px(x+111, y+56, 4, 15, 0x9fabaf);
    px(x+158, y+55, 5, 15, 0xdbad62); px(x+157, y+66, 7, 6, 0xa36247);
    px(x+39, y+78, 167, 26, 0xb38759); px(x+39, y+78, 167, 4, 0xd6b580);
    px(x+43, y+104, 163, 18, 0x5a5551);
    for (float drawer : {50.f, 68.f, 165.f, 183.f}) {
        px(x+drawer, y+106, 14, 12, 0x776e64);
        px(x+drawer+4, y+109, 6, 2, 0xc1bab3);
    }
    px(x+71, y+87, 30, 12, 0x546879); px(x+74, y+87, 24, 3, 0x849aaa);
    px(x+150, y+84, 34, 14, 0x9c5540); px(x+160, y+83, 14, 4, 0x502d2c);
}

static void drawSofa(float x, float y, bool right) {
    px(x, y, 33, 144, 0x4b766a); px(x, y, 33, 4, 0x5b8a7c);
    const float seat = right ? x : x+11;
    px(seat, y+8, 22, 130, 0x729987); px(right ? seat : seat+19, y+8, 3, 130, 0x9eb7a8);
    for (float seam : {35.f, 71.f, 107.f}) px(seat, y+seam, 22, 2, 0x4b766a);
    px(seat+5, y+10, 12, 14, 0xb99479); px(seat+5, y+122, 12, 14, 0x849bb0);
}

static void drawCoffeeTable(float x, float y) {
    px(x+3, y+4, 66, 23, 0x2b3938); px(x, y, 66, 23, 0xa47e65); px(x, y, 66, 3, 0xc9a788);
    px(x+14, y+5, 16, 10, 0xd0ccb6); px(x+46, y+7, 8, 7, 0x658f8d);
    if (!openTeamIdeas(snapshot).empty()) { px(x+32, y+6, 9, 8, 0xf2d16b); px(x+34, y+8, 5, 1, 0x8c756d); px(x+34, y+10, 4, 1, 0x8c756d); }
}

#include "board.inl"

// r: where the room is drawn, which is under the mouse while it is dragged.
static void drawFurniture(int slot, const office::Room& r) {
    const float x = r.x, y = r.y;
    const auto type = officeLayout().roomType(officeLayout().roomAt(slot));
    D2D1::Matrix3x2F upright;
    target->GetTransform(&upright);
    auto mirror = [&](bool on) { target->SetTransform(on ? D2D1::Matrix3x2F(1, 0, 0, -1, 0, 2*y + office::flipLine) * upright : upright); };
    if (type == office::RoomType::Lounge) {
        px(x+46, y+42, 150, 140, 0x8a6650); px(x+50, y+46, 142, 132, 0xb58b66); px(x+53, y+49, 136, 126, 0x6f4f45);
        px(x+62, y+58, 118, 108, 0x8a6650); px(x+64, y+60, 114, 104, 0x63473f);
    }
    mirror(!officeLayout().opensDown(slot));
    if (officeLayout().roomAt(slot) == 0) px(x+27, y+48, 126, 98, 0x3b4c63);
    if (type == office::RoomType::Office) px(x+104, y+45, 34, 117, 0x3e5669);
    int deskIndex = 0;
    for (const auto& item : office::roomItems(officeLayout(), slot)) {
        mirror(item.flipped);
        const float ix = x + item.x, iy = y + item.y;
        // R29: a screen is lit only while an agent with a computer sits at it. Desks are numbered like deskTargets numbers them.
        UINT screen = 0;
        if (item.piece == office::Piece::Desk || item.piece == office::Piece::CompactDesk) {
            const office::Seat seat{officeLayout().roomAt(slot), deskIndex++};
            if (std::any_of(shownDesks.begin(), shownDesks.end(), [&](auto& d) { return d.seat == seat && !d.owner.empty(); })) screen = item.color;
        }
        switch (item.piece) {
            case office::Piece::Desk: desk(ix, iy, screen); break;
            case office::Piece::CompactDesk: {
                D2D1::Matrix3x2F roomTransform;
                target->GetTransform(&roomTransform);
                const float k = office::compactDeskScale;
                target->SetTransform(D2D1::Matrix3x2F::Scale(k, k) *
                                     D2D1::Matrix3x2F::Translation(ix, iy) * roomTransform);
                desk(0, 0, screen);
                break;
            }
            case office::Piece::Shelf: shelf(ix, iy); break;
            case office::Piece::OrgChart: orgChart(ix, iy); break;
            case office::Piece::WallTv: wallTv(ix, iy); break;
            case office::Piece::MeetingTable: drawMeetingTable(ix, iy); break;
            case office::Piece::Workbench: drawWorkshop(ix, iy); break;
            case office::Piece::Stool: chair(ix, iy, 0x8f7759); break;
            case office::Piece::LeftSofa: drawSofa(ix, iy, false); break;
            case office::Piece::RightSofa: drawSofa(ix, iy, true); break;
            case office::Piece::CoffeeTable: drawCoffeeTable(ix, iy); break;
            case office::Piece::Plant: plant(ix, iy); break;
        }
    }
    target->SetTransform(upright);
}

static int floorSlotAt(float x, float y) {
    for (const auto& [slot, r] : floorCells)
        if (inside(r, x, y)) return slot;
    return -1;
}

static const office::FloorPalette& floorPalette() {
    static_assert(office::paletteNames.size() == office::paletteCount);
    return office::palettes[officeLayout().palette];
}

static UINT wallColor(int id) {
    const auto& palette = floorPalette();
    return id < office::roleRooms ? palette.roleWalls[id] : palette.customWalls[int(officeLayout().roomType(id))];
}

// Room options, in pixels.
static float menuSize() { return std::clamp(28.f * floorScale, 15.f, 24.f); }
// A name in a 22 unit high bar, as big on screen as it has always been, within reason.
static float signSize() { return std::clamp(8.5f / floorScale, 11.f, 14.f); }
static void sign(const string& s, float x, float y, float w, UINT c) {
    IDWriteTextLayout* l = layout(s, Pixel, w, false);
    if (!l) return;
    l->SetFontSize(signSize(), {0, UINT32_MAX});
    l->SetMaxHeight(22);
    l->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    target->DrawTextLayout({x, y}, l, ink(c), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    l->Release();
}

static void drawRoom(int slot, const office::Room& r) {
    const auto& palette = floorPalette();
    const int id = officeLayout().roomAt(slot);
    const UINT wall = wallColor(id);
    tiles(r.x+5, r.y+5, r.w-10, r.h-10, palette.room, palette.roomChecker, {r.x+5, r.y+5});
    px(r.x, r.y, r.w, 6, wall); px(r.x, r.y, 6, r.h, wall); px(r.x+r.w-6, r.y, 6, r.h, wall); px(r.x, r.y+r.h-6, r.w, 6, wall);
    px(r.x+6, r.y+6, r.w-12, 4, palette.trim);
    const float door = officeLayout().opensDown(slot) ? r.y + r.h - 6 : r.y, left = r.x + (r.w - office::hallWidth) / 2;
    px(left, door, office::hallWidth, 6, palette.doorway); px(left, door+2, office::hallWidth, 2, palette.threshold);
    px(r.x+13, r.y+15, r.w-26, 22, palette.label); px(r.x+13, r.y+15, 3, 22, wall);
    // Up to the menu, which R29 can move left off a computer, or the wall TV.
    const float w = id >= office::roleRooms ? office::menuLeft(shownDesks, officeLayout(), slot, menuSize() / floorScale) - 26 : r.w - 40 - (id == office::meetingRoom ? 48 : 0);
    const auto session = sessionIn(id);
    const auto letters = size_t(w / (.5498f * signSize()));
    const auto name = office::floorSign(officeLayout(), id, officeRecords[shownFloor]);
    sign(session.empty() ? name : office::sessionSign(session, letters), r.x+22, r.y+15, w, 0xdce6f2);
    drawFurniture(slot, r);
}

static void drawOffice(int pointedSlot) {
    const auto& palette = floorPalette();
    const auto lit = officeLayout().lit();
    auto halls = [&](auto draw) { for (int slot = 0; slot < officeLayout().slotCount(); ++slot) if (lit[slot]) draw(officeLayout().hall(slot)); };
    for (const auto& [edge, color] : {std::pair{10, palette.emptyOutline}, {8, palette.outerWall}})
        halls([&](const office::Room& h) { px(h.x - edge, h.y - edge, h.w + edge*2, h.h + edge*2, color); });
    halls([&](const office::Room& h) { tiles(h.x, h.y, h.w, h.h, palette.hall, palette.hallChecker, {0, 0}); });
    for (const auto& p : officeLayout().hallPlants()) plant(p.x, p.y);
    for (int slot = 0; slot < officeLayout().slotCount(); ++slot) {
        const auto r = officeLayout().room(slot);
        const int i = officeLayout().roomAt(slot);
        const bool targetSlot = draggingRoom && slot == pointedSlot && slot != draggedSlot;
        const auto bounds = box(r.x, r.y, r.w, r.h);
        if (i < 0 || (draggingRoom && slot == draggedSlot)) {
            if (draggingRoom)
                target->DrawRoundedRectangle(D2D1::RoundedRect(bounds, 8, 8),
                                             ink(targetSlot ? Accent : Muted), targetSlot ? 4.f : 2.f);
            else if (lit[slot]) target->DrawRoundedRectangle(D2D1::RoundedRect(bounds, 8, 8), ink(palette.emptyOutline), std::max(1.f, 1 / (floorScale * scale)));
            const float cx = r.x + r.w / 2, cy = r.y + r.h / 2;
            if (i < 0 && officeLayout().count < office::maxRooms && (lit[slot] || slot == pointedSlot)) {
                const float arm = std::max(4.f, 1.5f / (floorScale * scale));
                px(cx - 15, cy - arm/2, 30, arm, Accent);
                px(cx - arm/2, cy - 15, arm, 30, Accent);
            }
            continue;
        }
        const float mat = officeLayout().opensDown(slot) ? r.y + r.h + 3 : r.y - 11;
        px(r.x + r.w/2 - 20, mat, 40, 8, palette.doormat); px(r.x + r.w/2 - 18, mat + 2, 36, 4, wallColor(i));
        drawRoom(slot, r);
        if (targetSlot)
            target->DrawRoundedRectangle(D2D1::RoundedRect(bounds, 6, 6), ink(Accent), 4);
    }
    const auto name = officeLayout().mainHall();
    sign("MAIN HALL", name.x, name.y - 11, 100, palette.hallText);
}

static string tipFor(const Agent& a) {
    string s = a.title + (a.person.empty() ? "" : " " + a.person) + " · " + a.status;
    const int office = a.git ? -1 : officeLayout().officeFor(view.workspace, a.id);
    if (office >= 0) s += "\nOffice · " + roomName(office);
    if (const auto line = loungeLine(a); !line.empty()) s += "\n" + line;
    if (!a.git && a.members.size() > 1)
        s += "\n" + std::to_string(a.members.size()) + " sessions · " + std::to_string(a.working.size()) + " active";
    if (const auto waiting = officeWaiting.find({view.workspace, a.id}); waiting != officeWaiting.end()) s += "\n" + waiting->second;
    s += a.git ? "\n" + a.git->status : !a.working.empty() ? "\n" + a.working[0]->task : "\nLast activity " + localTime(a.time);
    for (auto* r : a.requests) s += "\nRequest: " + r->request.text;
    if (!a.partner.empty()) s += "\nLast worked with " + a.partner + (a.shared.empty() ? "" : " on: " + a.shared);
    return s;
}

// Returns what can be clicked, which doesn't shrink with the icon.
static D2D1_RECT_F drawFloorBadge(const Agent& a, float x, float y, float k, bool hover) {
    const float half = office::iconHalf(k), reach = office::iconClickHalf(k), shrink = office::iconShrink(k);
    const auto m = box(x - half, y - half, half*2, half*2), click = box(x - reach, y - reach, reach*2, reach*2);
    const int badge = badgeType(a), type = badge < 0 ? studio::typeFor("github") : badge;
    const float edge = 3 * shrink;
    if (a.id == selectedAgent || (hover && hovered(click))) fill(box(m.left - edge, m.top - edge, (half + edge)*2, (half + edge)*2), 0xf4f7ff, 9 * shrink);
    drawBadgeTile(type, badgeSettings.saved(type), m, a.status, false, shrink);
    return click;
}

static bool drawHeldRoom() {
    const int id = officeLayout().roomAt(draggedSlot);
    if (id < 0) return false;
    const auto room = officeLayout().room(draggedSlot);
    const float progress = std::min(1.f, float(GetTickCount64() - roomLiftStarted) / 190.f);
    const float lift = progress < .4f ? progress / .4f : 1.f - (progress - .4f) * .95f;
    const float k = dragScale * (1.f + .075f * lift);
    const float x = mouse.x / scale - roomGrab.x * k, y = mouse.y / scale - roomGrab.y * k;
    target->FillRoundedRectangle(D2D1::RoundedRect(box(x + 4, y + 7, room.w*k, room.h*k), 6, 6),
                                 ink(0x080c14, .65f));
    target->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
    target->SetTransform(D2D1::Matrix3x2F::Scale(k, k) * D2D1::Matrix3x2F::Translation(x, y));
    drawRoom(draggedSlot, {0, 0, room.w, room.h});
    target->SetTransform(D2D1::Matrix3x2F::Identity());
    target->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    outline(box(x, y, room.w*k, room.h*k), Accent, 4);
    for (const auto& a : view.agents) if (seatOf(a).room == id) {
        const Point p = office::seatPoint(officeLayout(), id, seatOf(a).index);
        drawFloorBadge(a, x + (p.x - room.x)*k, y + (p.y - room.y)*k, k, false);
    }
    return progress < 1.f;
}

static float tagWidth(const string& s) {
    static std::map<string, float> known;  // Kept, because a walk repaints 60 times a second.
    const auto [at, first] = known.try_emplace(s);
    if (first) at->second = measure(s, NameTag).width;
    return at->second;
}

#include "desk_hits.inl"
// R29: a click on the computer of an agent at its desk, C, or Open computer in its details.
static void openComputer(const string& id) { computer::open(id); }

static bool drawMap(D2D1_RECT_F r) {
    const float w = r.right - r.left, h = r.bottom - r.top;
    if (w <= 0 || h <= 0) return false;
    const float k = officeLayout().zoom(w, h), mapHeight = officeLayout().height();
    const float ox = r.left + (w - officeLayout().width()*k) / 2, oy = r.top + (h - mapHeight*k) / 2;
    floorOrigin = {ox, oy};
    floorScale = k;
    const int heldRoom = draggingRoom ? officeLayout().roomAt(draggedSlot) : -1;
    for (int slot = 0; slot < officeLayout().slotCount(); ++slot) {
        const auto cell = officeLayout().room(slot);
        auto bounds = box(ox + cell.x*k, oy + cell.y*k, cell.w*k, cell.h*k);
        bounds.top = std::max(bounds.top, r.top);
        bounds.bottom = std::min(bounds.bottom, r.bottom);
        if (bounds.bottom <= bounds.top) continue;
        floorCells.emplace_back(slot, bounds);
        if (!placingOffices && officeLayout().roomAt(slot) < 0 && officeLayout().count < office::maxRooms)
            hit(bounds, [slot] { addRoom(slot); }, "Add a room in this cell");
    }
    // Every marker moves once before anything is drawn, so a screen lights only when its agent has arrived.
    static ULONGLONG walked = 0;
    const auto now = GetTickCount64();
    const float distance = .28f * float(std::min<ULONGLONG>(50, now - walked));
    walked = now;
    vector<const Agent*> walking;
    std::map<int, std::map<int, const Agent*>> seated;  // By room and seat, walking there or not.
    for (auto& a : view.agents) {
        const auto& seat = seatOf(a);
        if (seat.room == heldRoom) continue;
        const Point goal = office::seatPoint(officeLayout(), seat.room, seat.index);
        auto& walk = markers.try_emplace(a.id, office::Walker{goal, goal}).first->second;
        seated[seat.room][seat.index] = &a;
        if (advanceWalker(walk, officeLayout(), officeLayout().slotFor(seat.room), goal, distance)) walking.push_back(&a);
    }
    shownDesks = office::deskTargets(officeLayout(), view.agents, seats[view.workspace], markers);

    beginScroll(floorScroll, r);
    fill(r, floorPalette().background, 6);
    target->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
    target->SetTransform(D2D1::Matrix3x2F::Scale(k, k) * D2D1::Matrix3x2F::Translation(ox, oy));
    drawOffice(floorSlotAt(mouse.x / scale, mouse.y / scale));
    target->SetTransform(D2D1::Matrix3x2F::Identity());
    target->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    // R11: the wall TV in the Meeting Room and the org chart in the Project Management office (frame only, no shadow).
    if (!placingOffices && !draggingRoom) {
        const int64_t at = nowMs();
        for (int id : {4, 0}) {
            const int slot = officeLayout().slotFor(id);
            if (slot < 0) continue;
            const auto room = officeLayout().room(slot);
            if (id == 4) hit(box(ox + (room.x+176)*k, oy + (room.y+12)*k, 64*k, 37*k), [] { showBoard = true; showOrg = false; boardTab = 0; rebuild(); },
                             tvTipText(tvCounts(snapshot, at), snapshot), &r);
            else hit(box(ox + (room.x+168)*k, oy + (room.y+11)*k, 58*k, 40*k), [] { showOrg = true; showBoard = false; rebuild(); },
                     orgTipText(buildOrgChart(snapshot, at)), &r);
        }
        for (int id = office::roleRooms; id < office::maxRooms; ++id) {
            if (officeLayout().roomType(id) != office::RoomType::Lounge) continue;
            const auto room = officeLayout().room(officeLayout().slotFor(id));
            const auto session = sessionIn(id);
            const auto others = std::count_if(view.agents.begin(), view.agents.end(), [&](const Agent& a) {
                return seatOf(a).room == id && a.working.empty() && (session.empty() || !office::inSession(a));
            });
            const auto ideas = ideaBoard(snapshot);
            const bool team = std::any_of(ideas.begin(), ideas.end(), [](const Idea* i) { return !i->contributors.empty(); });
            hit(box(ox + (room.x+87)*k, oy + (room.y+97)*k, 69*k, 27*k), [] { showBoard = true; showOrg = false; boardTab = 1; pageScroll.y = 0; rebuild(); },
                office::loungeTip(session, int(others), view.fresh, openTeamIdeas(snapshot).size(), team), &r);
        }
    }

    if (placingOffices) {
        const int pointed = floorSlotAt(mouse.x / scale, mouse.y / scale);
        const int first = boxStart >= 0 ? boxStart : pointed;
        const int last = boxStart >= 0 ? boxEnd : pointed;
        bool hasOutline = false;
        D2D1_RECT_F selection{};
        for (const auto& [slot, bounds] : floorCells) {
            if (first < 0 || last < 0 || !officeLayout().inBox(slot, first, last)) continue;
            if (!hasOutline) selection = bounds;
            else {
                selection.left = std::min(selection.left, bounds.left);
                selection.top = std::min(selection.top, bounds.top);
                selection.right = std::max(selection.right, bounds.right);
                selection.bottom = std::max(selection.bottom, bounds.bottom);
            }
            hasOutline = true;
            if (officeLayout().roomAt(slot) < 0) {
                target->FillRectangle(bounds, ink(Accent, .18f));
                outline(bounds, Accent, 5);
            }
        }
        if (hasOutline && boxStart >= 0) outline(selection, Accent, 5);
    }

    const size_t firstMenu = hits.size();
    if (!placingOffices && !draggingRoom) for (const auto& [slot, bounds] : floorCells) {
        if (!officeLayout().canDeleteRoom(slot)) continue;
        const auto cell = officeLayout().room(slot);
        const float size = menuSize();
        const auto menu = box(ox + (cell.x + office::menuLeft(shownDesks, officeLayout(), slot, size / k))*k, oy + (cell.y + 26)*k - size/2, size, size);
        if (menu.bottom <= bounds.top || menu.top >= bounds.bottom) continue;
        fill(menu, hovered(menu) ? Raised : 0x222b3c, 4);
        const float cx = menu.left + size/2, cy = menu.top + size/2;
        for (float dx : {-4.5f, 0.f, 4.5f}) dot(cx + dx, cy, 1.25f, Text);
        hit(menu, [slot, menu] { roomOptions(slot, menu.left, menu.bottom); }, "Room options", &bounds);
    }
    const size_t firstBadge = hits.size();

    // R29: over a computer or a dark screen a badge's invisible margin loses, so only its drawn tile may light up.
    const bool overComputer = !placingOffices && !draggingRoom && std::any_of(shownDesks.begin(), shownDesks.end(), [&](const office::DeskTarget& d) {
        const auto c = d.owner.empty() ? office::Room{d.frame.x*k, d.frame.y*k, d.frame.w*k, d.frame.h*k} : office::deskClick(d.frame, k);
        return hovered(box(ox + c.x, oy + c.y, c.w, c.h));
    });
    auto badge = [&](const Agent& a) {
        const Point p = markers.at(a.id).position;
        const float half = office::iconHalf(k);
        const auto m = drawFloorBadge(a, ox + p.x*k, oy + p.y*k, k, !overComputer || hovered(box(ox + p.x*k - half, oy + p.y*k - half, 2*half, 2*half)));
        hit(m, [id = a.id] { pickAgent(id); }, tipFor(a), &r);
    };
    for (auto& a : view.agents) if (seatOf(a).room != heldRoom && !std::count(walking.begin(), walking.end(), &a)) badge(a);
    auto pixels = [&](const office::Room& f) { return office::Box{ox + f.x*k, oy + f.y*k, ox + (f.x + f.w)*k, oy + (f.y + f.h)*k}; };

    // The selected agent's bigger label. Its place is needed first, because the tags under it are hidden.
    string label;
    D2D1_RECT_F labelBox{};
    if (const auto* a = currentAgent(); a && seatOf(*a).room != heldRoom && markers.count(a->id)) {
        const Point& p = markers.at(a->id).position;
        label = a->git ? "Git check" : a->name;
        float w = std::min({160.f, r.right - r.left, measure(label, Bold).width + 20});
        float x = std::clamp(ox + p.x * k - w / 2, r.left, r.right - w);
        float y = std::max(r.top, oy + p.y * k - 43);
        const auto& walk = markers.at(a->id);
        const bool onSign = walk.next >= walk.path.size() && y < oy + (officeLayout().room(officeLayout().slotFor(seatOf(*a).room)).y + 37) * k;
        if (onSign || oy + p.y*k < r.top || oy + p.y*k > r.bottom || w <= 6) label.clear();
        labelBox = box(x, y, w, 21);
        // R29: never over the agent's own computer. Its name tag shows instead.
        for (const auto& d : shownDesks)
            if (d.owner == a->id && office::overlap({labelBox.left, labelBox.top, labelBox.right, labelBox.bottom}, pixels(d.frame))) label.clear();
    }

    // Name tags go over the seated badges and under the walking ones. They take no clicks.
    for (const auto& [room, agents] : seated) {
        vector<office::Sitter> sitters;
        for (const auto& [index, a] : agents) sitters.push_back({markers.at(a->id).goal, office::tagName(*a)});
        // R29: off the computers of the agents seated here, by seat, so no tag moves while someone walks.
        vector<office::Box> computers;
        for (const auto& d : shownDesks) {
            const auto at = d.seat.room == room ? agents.find(d.seat.index) : agents.end();
            if (at == agents.end() || at->second->git || at->second->members.empty()) continue;
            const auto b = pixels(d.frame);
            computers.push_back({b.l - ox, b.t - oy, b.r - ox, b.b - oy});
        }
        const auto tags = office::placeTags(officeLayout(), officeLayout().slotFor(room), sitters, k, tagWidth, computers);
        auto tag = tags.begin();
        for (const auto& [index, a] : agents) {
            const auto& [b, name] = *tag++;
            const bool hidden = !label.empty() && (a->id == selectedAgent || office::overlap(b, {labelBox.left - ox, labelBox.top - oy, labelBox.right - ox, labelBox.bottom - oy}));
            if (name.empty() || hidden || std::count(walking.begin(), walking.end(), a)) continue;
            fill(box(ox + b.l, oy + b.t, b.r - b.l, b.b - b.t), Bg, 2);
            text(name, ox + b.l + office::tagPad, oy + b.t, b.r - b.l - 2*office::tagPad, NameTag);
        }
    }
    for (const auto* a : walking) {
        const auto& walk = markers.at(a->id);
        if (a->id == selectedAgent) {
            Point corner = walk.position;
            for (size_t i = walk.next; i < walk.path.size(); ++i) {
                const Point next = walk.path[i];
                target->DrawLine({ox + corner.x*k, oy + corner.y*k}, {ox + next.x*k, oy + next.y*k},
                                 ink(Accent, .55f), 1.5f);
                corner = next;
            }
            dot(ox + walk.goal.x*k, oy + walk.goal.y*k, 2.5f, Accent);
        }
        badge(*a);
    }
    const auto* pointed = registerDeskHits(shownDesks, firstMenu, firstBadge, openComputer);
    if (!label.empty()) {
        fill(labelBox, Bg, 5);
        text(label, labelBox.left + 3, labelBox.top + 2, labelBox.right - labelBox.left - 6, Bold, Text, false, true);
    }
    if (pointed) highlightComputer(*pointed);
    endScroll(floorScroll, 0);  // The floor always fits.
    return !walking.empty();
}

// Live work's rows: their height at this width, remembered between paints.
static Font stepFont(const Step& t) { return t.kind == Step::Say || t.kind == Step::State ? Body : Code; }
static float stepsHeight(float inner) {
    float total = 0;
    for (auto& t : live.steps) {
        if (t.width != inner) { t.width = inner; t.height = 24 + (t.detail.empty() ? 0 : measure(t.detail, stepFont(t), inner).height + 6); }
        total += t.height;
    }
    return total;
}
// Newest first from y, skipping rows outside `area`. Live work and the R29 monitor both draw them.
static void drawSteps(float x, float y, float inner, const D2D1_RECT_F& area) {
    for (auto t = live.steps.rbegin(); t != live.steps.rend(); y += t->height, ++t) {
        if (y + t->height < area.top || y > area.bottom) continue;
        UINT c = t->kind == Step::Say ? Accent : t->kind == Step::Tool ? 0x89c9f0 : t->kind == Step::Error ? Red : Muted;
        text(localTime(t->time, true), x, y, 84, Small, Muted);
        text(t->title, x + 88, y, inner, Bold, c);
        if (!t->detail.empty()) text(t->detail, x + 88, y + 19, inner, stepFont(*t), t->kind == Step::Say || t->kind == Step::Tool ? Text : t->kind == Step::Error ? Red : Muted, true);
    }
}

// What the selected agent is doing, newest first.
static void drawLive(D2D1_RECT_F r) {
    float x = r.left + 8, w = r.right - r.left - 16, y = r.top;
    const Session* s = liveSession();
    int busy = 0;
    for (auto& a : view.agents) busy += int(a.working.size());
    if (busy) {
        for (auto& a : view.agents) for (auto* m : a.working) {
            string label = m->name + " · " + m->id.substr(m->id.size() > 6 ? m->id.size() - 6 : 0);
            if (x + buttonWidth(label) > r.right - 8 && x > r.left + 8) { x = r.left + 8; y += 31; }
            x += button(label, x, y, [agent = a.id, id = m->id] { pickAgent(agent, id); }, m == s) + 6;
        }
        x = r.left + 8;
        y += 34;
    }
    if (!s) {
        liveScroll.area = {};
        text(currentAgent() && currentAgent()->git ? "The GitHub status check has no session to follow. Choose another agent." : "Choose an agent to follow its work.", x, y + 4, w, Body, Muted, true);
        return;
    }
    const Agent* a = currentAgent();
    bool working = std::find(a->working.begin(), a->working.end(), s) != a->working.end();
    text(s->label() + " · " + localTime(s->time), x, y, w, Small, Muted);
    y += 18;
    auto summaryLine = [&](const string& line, Font font, UINT color) {
        text(line, x, y, w, font, color, true);
        y += measure(line, font, w).height + 5;
    };
    summaryLine(s->statusText(view.fresh, working), Small, working ? Accent : Muted);
    summaryLine(s->task, Bold, Text);
    if (s->codex()) summaryLine(taskSkills(*s), Small, s->skills.empty() ? Muted : Accent);
    const auto& update = s->request.text.empty() ? s->action : s->request.text;
    if (!update.empty() && update != s->task) summaryLine(update, Body, Muted);
    fill(box(r.left + 1, y, r.right - r.left - 2, 1), Line);
    auto area = D2D1::RectF(r.left + 1, y + 1, r.right - 1, r.bottom);
    float before = liveScroll.content;
    beginScroll(liveScroll, area);
    const float inner = w - 92;
    const float total = 8 + stepsHeight(inner);
    // Keep the reader's place when new steps arrive above it.
    if (liveGrew && liveScroll.y > 0) liveScroll.y = std::max(0.f, liveScroll.y + total - before);
    liveGrew = false;
    y = area.top + 8 - liveScroll.y;
    drawSteps(x, y, inner, area);
    if (live.steps.empty()) text(live.problem.empty() ? "No steps recorded yet." : live.problem, x, y, w, Body, Muted);
    endScroll(liveScroll, total);
}
#include "monitor.inl"

// After the shown plan has changed.
static void useFloor() {
    for (auto& [id, walk] : markers) walk.goal = {-1, -1};  // Look for a new way.
    hits.clear();  // They know cells by number, and growing changes the numbers.
    floorCells.clear();
    reseat();
    redraw();
}

static bool saveOfficeLayout(const office::Layout& next) {
    auto& floor = floorOf(shownFloor);
    const auto saving = office::saveFloor(floor, next, true);
    if (saving != office::Saving::Saved) {
        if (saving == office::Saving::Reread) { markers.clear(); useFloor(); }
        MessageBoxW(window, saving == office::Saving::Reread ? L"Your saved floor can be read again, so it is back. The change you just made to the stand-in rooms was not kept."
            : floor.inUse ? L"Your saved floor is in use by another program, so this change was not saved. The app keeps trying to read it."
            : L"The floor plan could not be saved. Try again.", L"Floor plan", MB_OK | MB_ICONWARNING);
        return false;
    }
    useFloor();
    return true;
}

// Brings back a saved floor as soon as it can be read, but not while a cell is held or a menu is open.
static void rereadFloors() {
    if (draggedSlot >= 0 || boxStart >= 0 || menuOpen) return;
    for (auto& [app, floor] : floors)
        if (office::rereadFloor(floor) && app == appKey(shownFloor)) { markers.clear(); useFloor(); }
}

// Builds the offices the Project Manager has recorded, each on its own app's floor, but not while a cell is held or a menu is open. Never with a message box.
static void addOffices() {
    if (!savesFloors || draggedSlot >= 0 || boxStart >= 0 || menuOpen) return;
    officeWaiting.clear();
    for (auto& project : snapshot.projects) {
        const auto& records = officeRecords[project.path];
        if (records.empty()) continue;
        auto& floor = floorOf(project.path);
        auto next = floor.plan;
        const auto placed = office::placeOffices(next, records);
        const bool changed = std::find(placed.begin(), placed.end(), office::Placing::Changed) != placed.end();
        const auto old = floor.plan.room(floor.plan.slotFor(0));
        const auto saving = changed ? office::saveFloor(floor, next, false) : office::Saving::Failed;
        const bool saved = saving == office::Saving::Saved;
        for (size_t i = 0; i < placed.size(); ++i) {
            const auto& r = records[i];
            if (placed[i] == office::Placing::FloorFull) officeWaiting[{r.workspace, r.agent}] = "Office waiting · the floor is full";
            if (placed[i] == office::Placing::Changed && !saved) officeWaiting[{r.workspace, r.agent}] = "Office waiting · could not save the floor";
            if (placed[i] != office::Placing::NoSuchRoom) continue;
            auto& problems = project.board.problems;
            const auto missing = "office for " + r.name + ", because no room is called " + r.beside;
            if (std::find(problems.begin(), problems.end(), missing) == problems.end()) problems.push_back(missing);
        }
        if (saving == office::Saving::Failed || project.path != shownFloor) continue;
        if (!saved) markers.clear();  // The saved floor is back instead. The next tick builds on it.
        const auto now = floor.plan.room(floor.plan.slotFor(0));
        for (auto& [id, walk] : markers) { walk.position.x += now.x - old.x; walk.position.y += now.y - old.y; }
        useFloor();
    }
}

static int popUp(HMENU menu, float x, float y) {
    POINT anchor{LONG(x * scale), LONG(y * scale)};
    ClientToScreen(window, &anchor);
    const string floor = shownFloor;
    menuOpen = true;
    const int choice = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, anchor.x, anchor.y, 0, window, nullptr);
    menuOpen = false;
    DestroyMenu(menu);
    return floor == shownFloor ? choice : 0;  // The menu was about a room on that floor.
}

static void addRoom(int slot) {
    auto next = officeLayout();
    if (!next.addRoom(slot)) {
        const wchar_t* reason = next.count >= office::maxRooms ? L"The floor plan can hold up to 30 rooms."
            : L"There are no open cells in this grid. Choose a larger grid in Grid setup.";
        MessageBoxW(window, reason, L"Add room", MB_OK | MB_ICONINFORMATION);
        return;
    }
    saveOfficeLayout(next);
}

static void roomOptions(int slot, float x, float y) {
    if (!officeLayout().canDeleteRoom(slot)) return;
    const int id = officeLayout().roomAt(slot);
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    constexpr int deleteRoomCommand = 100;
    for (int i = 0; i < int(std::size(roomTypeNames)); ++i) {
        const auto label = wide(roomTypeNames[i]);
        AppendMenuW(menu, MF_STRING | (i == int(officeLayout().roomType(id)) ? MF_CHECKED : 0),
                    i + 1, label.c_str());
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, deleteRoomCommand, L"Delete room");
    const int choice = popUp(menu, x, y);
    auto next = officeLayout();
    if (choice == deleteRoomCommand) {
        if (next.deleteRoom(next.slotFor(id))) saveOfficeLayout(next);
    } else if (choice && next.setRoomType(id, static_cast<office::RoomType>(choice - 1))) {
        saveOfficeLayout(next);
    }
}

static void chooseOffice(const string& agent, float x, float y) {
    const string workspace = view.workspace;
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    const int assigned = officeLayout().officeFor(workspace, agent);
    constexpr int automatic = office::maxRooms + 1;
    AppendMenuW(menu, MF_STRING | (assigned < 0 ? MF_CHECKED : 0), automatic, L"Automatic");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    for (int slot = 0; slot < officeLayout().slotCount(); ++slot) {
        const int room = officeLayout().roomAt(slot);
        if (room < 0) continue;
        const auto name = wide(roomName(room));
        AppendMenuW(menu, MF_STRING | (assigned == room ? MF_CHECKED : 0), room + 1, name.c_str());
    }
    const int choice = popUp(menu, x, y);
    if (!choice) return;
    const int room = choice == automatic ? -1 : choice - 1;
    auto next = officeLayout();
    if (!next.assignOffice(workspace, agent, room)) return;
    if (room >= office::roleRooms && next.roomType(room) == office::RoomType::Unassigned)
        next.setRoomType(room, office::RoomType::Office);
    saveOfficeLayout(next);
}

static void chooseGrid(float x, float y) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    constexpr int paletteCommand = 100;
    constexpr int grids[][2] = {{3, 2}, {4, 2}, {4, 3}, {5, 2}, {5, 3}, {5, 4},
                                {6, 2}, {6, 3}, {6, 4}, {6, 5}, {7, 3}, {7, 4},
                                {7, 5}, {8, 3}, {8, 4}};
    AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, L"Columns × rows");
    for (int i = 0; i < int(std::size(grids)); ++i) {
        const auto [cols, rows] = grids[i];
        const auto label = std::to_wstring(cols) + L" × " + std::to_wstring(rows);
        UINT flags = MF_STRING;
        if (cols * rows < officeLayout().count) flags |= MF_GRAYED;
        if (cols == officeLayout().columns && rows == officeLayout().slotCount() / cols) flags |= MF_CHECKED;
        AppendMenuW(menu, flags, i + 1, label.c_str());
    }
    if (HMENU palettes = CreatePopupMenu()) {
        for (int i = 0; i < int(office::paletteNames.size()); ++i) {
            const auto name = wide(office::paletteNames[i]);
            AppendMenuW(palettes, MF_STRING | (i == officeLayout().palette ? MF_CHECKED : 0),
                        paletteCommand + i, name.c_str());
        }
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(palettes), L"Colors");
    }
    int choice = popUp(menu, x, y);
    if (!choice) return;
    auto next = officeLayout();
    if (choice >= paletteCommand && choice < paletteCommand + office::paletteCount) {
        next.palette = choice - paletteCommand;
        if (next.palette != officeLayout().palette) saveOfficeLayout(next);
    } else if (choice > 0 && choice <= int(std::size(grids)) &&
               next.setGrid(grids[choice - 1][0], grids[choice - 1][1]) && saveOfficeLayout(next)) {
        markers.clear();
        placingOffices = next.slotCount() > next.count && next.count < office::maxRooms;
    }
}

static bool drawFloor(D2D1_RECT_F r) {
    panel(r);
    float x = r.left + 12;
    x += button("Floor plan", x, r.top + 9, [] { setLive(false); }, !showLive) + 6;
    x += button("Live work", x, r.top + 9, [] { setLive(true); }, showLive) + 6;
    if (!showLive) {
        const auto label = "Grid setup · " + std::to_string(officeLayout().columns) + " × " +
                           std::to_string(officeLayout().slotCount() / officeLayout().columns);
        x += button(label, x, r.top + 9, [x, y = r.top + 35] { chooseGrid(x, y); }) + 6;
        button(placingOffices ? "Cancel placing" : "Place offices", x, r.top + 9, [] {
            placingOffices = !placingOffices;
            redraw();
        }, placingOffices);
    }
    const string standIn = showLive ? "" : office::standInNotice(floorOf(shownFloor));
    const string hint = !standIn.empty() || showLive || !placingOffices ? standIn : "Drag a box to place offices in empty cells. Press Esc to cancel.";
    if (!hint.empty()) text(hint, r.left + 12, r.top + 39, r.right - r.left - 24, Small, standIn.empty() ? Muted : Amber);
    auto body = D2D1::RectF(r.left + 6, r.top + (hint.empty() ? 43 : 59), r.right - 6, r.bottom - 6);
    if (!showLive) return drawMap(body);
    drawLive(body);
    return false;
}

static void drawAgents(D2D1_RECT_F r) {
    panel(r);
    float w = r.right - r.left;
    text("Agents", r.left + 14, r.top + 10, 120, Bold);
    text(std::to_string(view.agents.size()), r.right - 54, r.top + 11, 40, Mono, Muted, false, true);
    if (const auto* agent = currentAgent(); agent && !agent->git) {
        const float x = r.right - 54 - buttonWidth("Assign office");
        button("Assign office", x, r.top + 6, [id = agent->id, x, y = r.top + 32] { chooseOffice(id, x, y); });
    }
    auto area = D2D1::RectF(r.left + 1, r.top + 38, r.right - 1, r.bottom - 6);
    beginScroll(agentScroll, area);
    float y = area.top - agentScroll.y;
    for (auto& a : view.agents) {
        auto row = box(r.left + 8, y, w - 18, 42);
        if (a.id == selectedAgent || (hovered(row) && hovered(area))) fill(row, Raised, 7);
        if (int type = badgeType(a); type >= 0)
            drawBadgeTile(type, badgeSettings.saved(type), box(row.left + 7, y + 8, 25, 25), a.status);
        text(a.name, row.left + 45, y + 4, w - 150, Bold);
        text(a.working.size() > 1 ? a.status + " · " + std::to_string(a.working.size()) + " sessions" : a.status, row.left + 45, y + 22, w - 150, Small, Muted);
        const string key = "agent/" + view.workspace + "/" + a.id;
        text(ago(a.time), row.right - 82, y + (landing.key == key ? 4 : 13), 64, Small, Muted, false, true);  // Room for the word Found.
        dot(row.right - 10, y + 21, 3.5f, stateColor(a.status));
        finder::land(key, row);
        hit(row, [id = a.id] { pickAgent(id); }, "", &area);
        y += 44;
    }
    endScroll(agentScroll, y + agentScroll.y - area.top);
}

static bool finishStudioEdit() {
    if (!showStudio || !badgeSettings.dirty()) return true;
    int answer = MessageBoxW(window,
        L"Save these badge changes?\n\nYes: Save badge\nNo: Discard changes\nCancel: Keep editing",
        L"Unsaved badge changes", MB_YESNOCANCEL | MB_ICONQUESTION | MB_DEFBUTTON3);
    if (answer == IDCANCEL) return false;
    if (answer == IDNO) badgeSettings.cancel();
    else if (!badgeSettings.save()) {
        redraw();
        return false;
    }
    return true;
}

static void leaveStudio(bool management) {
    if (!finishStudioEdit()) return;
    showStudio = false;
    studioFocus = -1;
    setManagement(management);
}

static void chooseStudioType(int type) {
    if (type != badgeSettings.selected && finishStudioEdit()) {
        badgeSettings.select(type);
        studioAgentId.clear();
        claudeSkillNotice.clear();
        skillScroll.y = 0;
        studioFocus = type;
        redraw();
    }
}

static std::filesystem::path environmentPath(const wchar_t* name) {
    wchar_t path[32768];
    DWORD len = GetEnvironmentVariableW(name, path, 32768);
    return len && len < 32768 ? std::filesystem::path(path) : std::filesystem::path{};
}

static std::filesystem::path studioProject() {
    if (!snapshot.primary.empty()) return wide(snapshot.primary);
    auto configured = environmentPath(L"AGENTHUB_PROJECT");
    return configured.empty() ? std::filesystem::path(root).parent_path() / "SimulationDev_App" : configured;
}

static void refreshCodexSkills() {
    codexSkillWorkspace = view.workspace.empty() ? studioProject() : std::filesystem::path(wide(view.workspace));
    auto home = environmentPath(L"USERPROFILE");
    auto codexHome = environmentPath(L"CODEX_HOME");
    if (codexHome.empty() && !home.empty()) codexHome = home / ".codex";
    vector<std::filesystem::path> directories{codexSkillWorkspace / ".agents" / "skills",
                                              codexSkillWorkspace / ".codex" / "skills"};
    if (!home.empty()) directories.push_back(home / ".agents" / "skills");
    if (!codexHome.empty()) directories.push_back(codexHome / "skills");
    codexSkills = studio::loadCodexSkills(directories, true);
    std::set<string> names;
    for (const auto& skill : codexSkills) names.insert(skill.name);
    for (const auto& session : snapshot.sessions) {
        if (!session.codex() || session.workspace != view.workspace) continue;
        for (const auto& file : session.skillFiles) {
            const auto path = std::filesystem::path(wide(file));
            if (!path.is_absolute() || path.filename() != "SKILL.md") continue;
            auto skill = studio::realSkill(studio::readCodexSkill(path));
            if (!skill.name.empty() && !skill.description.empty() && names.insert(skill.name).second)
                codexSkills.push_back(std::move(skill));
        }
    }
    std::sort(codexSkills.begin(), codexSkills.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
}

static void refreshClaudeRoles() {
    const auto folder = std::filesystem::path(root) / ".claude";
    claudeSkills = studio::loadCodexSkills({folder / "skills"});
    claudeRoles = studio::loadClaudeRoles(folder / "agents", claudeSkills);
}

static void openStudio() {
    if (showStudio) return;
    showManagement = false;
    if (const auto* a = currentAgent(); a && badgeType(*a) >= 0) {
        badgeSettings.select(badgeType(*a));
        studioAgentId = a->id;
    }
    showStudio = true;
    showSkillSources = false;
    claudeSkillNotice.clear();
    const auto* session = liveSession();
    showCodexSkills = session && (session->provider == "codex" || session->codex());
    if (showCodexSkills) refreshCodexSkills();
    else refreshClaudeRoles();
    skillScroll.y = 0;
    studioFocus = -1;
    redraw();
}

static void findStudioBadge() {
    auto matches = [](const Agent& a) { return badgeType(a) == badgeSettings.selected; };
    auto found = std::find_if(view.agents.begin(), view.agents.end(),
        [&](const Agent& a) { return matches(a) && a.id == studioAgentId; });
    if (found == view.agents.end()) found = std::find_if(view.agents.begin(), view.agents.end(), matches);
    string floor = view.workspace, agent;
    if (found != view.agents.end()) agent = found->id;
    for (const auto& candidate : view.floors) {
        if (!agent.empty()) break;
        if (candidate.path == floor) continue;
        auto agents = groupAgents(snapshot, candidate.path, view.fresh, nowMs());
        auto worker = std::find_if(agents.begin(), agents.end(), matches);
        if (worker != agents.end()) { floor = candidate.path; agent = worker->id; }
    }
    if (agent.empty()) {
        badgeSettings.notice = "No workers of this type are on the recorded office floors.";
        redraw();
        return;
    }
    if (!finishStudioEdit()) return;
    showStudio = false;
    studioFocus = -1;
    showLive = false;
    setManagement(false);
    pickFloor(floor, agent);
}

static void studioButton(const string& label, D2D1_RECT_F r, std::function<void()> click, bool selected = false, UINT swatch = 0) {
    const bool focused = studioFocus == int(studioControls.size());
    fill(r, selected ? 0x203332 : hovered(r) ? 0x263248 : Raised, 6);
    outline(r, focused ? Text : selected ? Accent : Line, 6);
    if (swatch) dot(r.left + 12, r.top + 13, 4, swatch);
    text(label, r.left + (swatch ? 22 : 8), r.top + 5, r.right - r.left - (swatch ? 28 : 16), Small,
        selected ? Accent : Text);
    studioControls.push_back({r, click, label});
    hit(r, std::move(click));
}

static void drawStudio(D2D1_RECT_F area) {
    const float x = area.left + 14, right = area.right - 14;
    float y = area.top + 12;
    panel(area);
    text("Agent Studio", x, y, 220, Title);
    y += 31;
    const int type = badgeSettings.selected;
    const auto& look = badgeSettings.draft;
    const string typeName(studio::types[type].name);
    const UINT color = studio::colors[look.color].hex;
    const auto* card = skillCatalog.find(studio::types[type].id);
    for (int i = 0; i < int(studio::types.size()); ++i) {
        string label(studio::types[i].name);
        if (i == type && badgeSettings.dirty()) label += " *";
        studioButton(label, box(x, y + i * 34, 151, 27), [i] { chooseStudioType(i); }, i == type,
            studio::colors[badgeSettings.saved(i).color].hex);
    }
    text("* Unsaved badge", x, y + 279, 151, Small, Muted);
    text("Tab to move · Enter to select", x, y + 306, 140, Small, Muted, true);
    text("S opens Studio", x, y + 344, 155, Small, Muted);

    float cx = x + 172;
    struct PreviewWorker { string name, title, number, status; };
    vector<PreviewWorker> previews;   // One badge per agent, the selected one first.
    for (const auto& a : view.agents) {
        if (badgeType(a) != type) continue;
        char number[16] = "";
        if (a.number) std::snprintf(number, sizeof number, "No. %03d", a.number);
        previews.insert(a.id == selectedAgent ? previews.begin() : previews.end(),
            {a.person.empty() ? a.title : a.person, a.person.empty() ? "" : a.title, number, a.status});
    }
    if (previews.empty()) previews.push_back({typeName, "", "", "Badge preview"});
    if (previews.size() > 2) previews.resize(2);

    text(typeName + " badges", cx, y, 283, Bold);
    for (size_t i = 0; i < previews.size(); ++i) {
        const float bx = cx + i * 144, by = y + 35;
        const auto tile = box(bx + 11, by + 20, 26, 26);
        fill(box(bx, by, 135, 102), 0x19202d, 7);
        outline(box(bx, by, 135, 102), color, 7);
        if (look.background == 1) {
            for (int row = 0; row < 4; ++row)
                for (int col = 0; col < 5; ++col) dot(bx + 89 + col * 8, by + 12 + row * 8, 1, 0x414e62);
        } else if (look.background == 2) {
            target->DrawLine({bx + 103, by + 3}, {bx + 132, by + 31}, ink(color, .45f), 5);
        }
        fill(box(bx + 63, by - 11, 10, look.lanyard == 2 ? 10 : 16), color, 2);
        if (look.lanyard == 1)
            for (int stripe = 0; stripe < 4; ++stripe) fill(box(bx + 63, by - 9 + stripe * 4, 10, 1), 0x141923);
        const auto& worker = previews[i];
        drawBadgeTile(type, look, tile, worker.status, true);
        text("ThatAI", bx + 45, by + 16, 82, Bold);
        text(worker.number, bx + 45, by + 32, 83, Small, Muted);
        text(worker.name, bx + 8, by + 50, 119, Bold);
        text(worker.title, bx + 8, by + 66, 119, Small);
        text(worker.status, bx + 8, by + 82, 119, Small, Muted);
    }
    drawBadgeTile(type, look, box(cx + 2, y + 142, 22, 22), "Working");
    text("Office floor preview", cx + 34, y + 144, 215, Small, Muted);
    float cy = y + 178;
    text("Badge color", cx, cy, 263, Bold);
    cy += 23;
    int palettePos = 0;
    for (int i = 0; i < int(studio::colors.size()); ++i) {
        if (badgeSettings.colorOwner(i) >= 0) continue;
        studioButton(string(studio::colors[i].name), box(cx + palettePos % 3 * 94, cy + palettePos / 3 * 31, 88, 26), [i] {
            badgeSettings.draft.color = i; redraw();
        }, look.color == i, studio::colors[i].hex);
        ++palettePos;
    }
    cy += ((palettePos + 2) / 3) * 31 + 9;
    text("Lanyard · Full badge only", cx, cy, 276, Bold);
    cy += 23;
    for (int i = 0; i < int(studio::lanyards.size()); ++i)
        studioButton(string(studio::lanyards[i]), box(cx + i * 94, cy, 88, 26), [i] {
            badgeSettings.draft.lanyard = i; redraw();
        }, look.lanyard == i);
    cy += 37;
    text("Background · Full badge only", cx, cy, 276, Bold);
    cy += 23;
    for (int i = 0; i < int(studio::backgrounds.size()); ++i)
        studioButton(string(studio::backgrounds[i]), box(cx + i * 94, cy, 88, 26), [i] {
            badgeSettings.draft.background = i; redraw();
        }, look.background == i);
    cy += 38;
    int saveControl = int(studioControls.size());
    studioButton(badgeSettings.notice.find("not saved") != string::npos ? "Try again" : "Save badge",
        box(cx, cy, 88, 27), [saveControl] {
            if (badgeSettings.save()) studioFocus = saveControl + 3;
            else studioFocus = saveControl;
            redraw();
        }, badgeSettings.dirty());
    studioButton("Cancel edits", box(cx + 94, cy, 88, 27), [] { badgeSettings.cancel(); redraw(); });
    studioButton("Reset default", box(cx + 188, cy, 88, 27), [] { badgeSettings.reset(); redraw(); });
    cy += 35;
    studioButton("Find on the office floor", box(cx, cy, 180, 27), findStudioBadge);
    cy += 35;
    if (badgeSettings.dirty()) cy += text("Unsaved changes", cx, cy, 276, Bold, Amber) + 5;
    else if (look == studio::BadgeLook{studio::types[type].defaultColor, 0, 0})
        cy += text("This is the default badge.", cx, cy, 276, Small, Muted) + 5;
    if (!badgeSettings.notice.empty()) cy += text(badgeSettings.notice, cx, cy, 276, Small, Muted, true) + 5;
    auto warning = badgeSettings.readWarning();
    if (!warning.empty() && warning != badgeSettings.notice) text(warning, cx, cy, 276, Small, Amber, true);

    float sx = cx + 303, sw = right - sx;
    text("Role skills", sx, y, sw, Title);
    studioButton("Claude Code", box(sx, y + 31, 87, 27), [] {
        showCodexSkills = false;
        refreshClaudeRoles();
        skillScroll.y = 0;
        redraw();
    }, !showCodexSkills);
    studioButton("Codex", box(sx + 93, y + 31, 58, 27), [] {
        showCodexSkills = true;
        refreshCodexSkills();
        skillScroll.y = 0;
        redraw();
    }, showCodexSkills);
    studioButton(showSkillSources ? "Hide sources" : "Show sources", box(sx + 157, y + 31, 92, 27), [] {
        showSkillSources = !showSkillSources;
        skillScroll.y = 0;
        redraw();
    });
    auto skillArea = D2D1::RectF(sx, y + 68, right, area.bottom - 12);
    beginScroll(skillScroll, skillArea);
    float sy = skillArea.top - skillScroll.y;
    auto add = [&](const string& s, Font font, UINT c, float gap) {
        sy += text(s, sx, sy, sw - 9, font, c, true) + gap;
    };
    if (showCodexSkills) {
        const auto roleFile = codexSkillWorkspace / ".codex" / "agents" / (string(studio::types[type].id) + ".toml");
        const auto description = studio::codexRoleDescription(roleFile);
        if (!description.empty()) {
            add("Codex role · " + typeName, Bold, Text, 4);
            add(description, Body, Text, 5);
            if (showSkillSources) add(utf8(roleFile.wstring()), Small, Accent, 5);
        } else {
            add("No Codex role definition found for " + typeName + " in this workspace.", Body, Muted, 5);
        }
        add("Local Codex skills", Bold, Text, 4);
        add("Skill files from " + utf8(codexSkillWorkspace.filename().wstring()) +
            " and your local skill folders. The list is shared across roles.", Small, Muted, 11);
        const auto role = string(studio::types[type].id);
        const auto claudeRole = codexSkillWorkspace / ".claude" / "agents" / (role + ".md");
        const auto agentSource = studio::readSkillFile(claudeRole);
        if (!agentSource.empty())
            add("Enable a skill to preload it for new Claude Code " + typeName + " subagents in this workspace.", Small, Muted, 8);
        if (!claudeSkillNotice.empty()) add(claudeSkillNotice, Small, Accent, 9);
        if (codexSkills.empty()) add("No local Codex skill files found.", Body, Muted, 5);
        for (const auto& skill : codexSkills) {
            add(skill.name, Bold, Text, 4);
            add(skill.description, Body, Text, 5);
            if (showSkillSources) add(utf8(skill.source.wstring()), Small, Accent, 5);
            if (!agentSource.empty() && studio::validSkillName(skill.name)) {
                const auto alias = "agenthub-" + skill.name;
                const auto update = studio::preloadSkill(agentSource, alias);
                const auto skillFile = codexSkillWorkspace / ".claude" / "skills" / alias / "SKILL.md";
                if (update && *update == agentSource && !studio::readSkillFile(skillFile).empty()) {
                    add("Enabled for Claude Code", Small, Accent, 5);
                } else if (update) {
                    if (sy + 26 >= skillArea.top && sy <= skillArea.bottom)
                        button("Enable for Claude Code", sx, sy, [skill, role] {
                            claudeSkillNotice = studio::enableClaudeSkill(codexSkillWorkspace, role, skill);
                            if (!claudeSkillNotice.starts_with("Enabled ")) skillScroll.y = 0;
                            redraw();
                        }, false, &skillArea);
                    sy += 30;
                }
            }
            sy += 8;
        }
    } else {
        std::map<string, string> preloadedBy;
        bool found = false;
        for (const auto& role : claudeRoles) {
            if (studio::typeFor(role.name) != type) continue;
            found = true;
            add("Claude Code role · " + role.name, Bold, Text, 4);
            add(role.description, Body, Text, 5);
            if (showSkillSources) add(utf8(role.source.wstring()), Small, Accent, 5);
            sy += 8;
            for (const auto& name : role.preloaded) preloadedBy[name] += (preloadedBy[name].empty() ? "" : ", ") + role.name;
        }
        if (!found) add("No Claude Code role file found for " + typeName + ".", Body, Muted, 13);
        if (card) {
            const auto sourceState = studio::skillSourceState(*card, root);
            if (sourceState == studio::SkillSourceState::Changed)
                add("Summary may be out of date. The source file has changed.", Bold, Amber, 12);
            else if (sourceState == studio::SkillSourceState::Missing)
                add("Source file unavailable. Showing the last reviewed summary.", Bold, Amber, 12);
            add("Read-only summary from Claude Code role files.", Small, Muted, 11);
            for (const auto& statement : card->statements) {
                add(statement.part, Bold, Text, 4);
                add(statement.text, Body, Text, 5);
                if (showSkillSources) add(studio::skillSourceName(*card) + " · lines " + statement.lines, Small, Accent, 5);
                sy += 8;
            }
        }
        add("Claude Code skills", Bold, Text, 4);
        add("Skill files from " + utf8(std::filesystem::path(root).filename().wstring()) + ". The list is shared across roles.", Small, Muted, 11);
        if (claudeSkills.empty()) add("No Claude Code skill files found.", Body, Muted, 5);
        for (const auto& skill : claudeSkills) {
            add(skill.name, Bold, Text, 4);
            add(skill.description, Body, Text, 5);
            if (const auto by = preloadedBy.find(skill.name); by != preloadedBy.end())
                add("Preloaded for " + by->second, Small, Accent, 5);
            if (showSkillSources) add(utf8(skill.source.wstring()), Small, Accent, 5);
            sy += 8;
        }
    }
    endScroll(skillScroll, sy + skillScroll.y - skillArea.top);
}

static void drawDetails(D2D1_RECT_F r) {
    panel(r);
    const Agent* a = currentAgent();
    auto area = D2D1::RectF(r.left + 1, r.top + 8, r.right - 1, r.bottom - 8);
    beginScroll(detailScroll, area);
    float x = r.left + 14, w = r.right - r.left - 30, y = area.top + 4 - detailScroll.y;
    auto add = [&](const string& s, Font f, UINT c, float gap) { y += text(s, x, y, w, f, c, true) + gap; };
    if (!a) add("No agents recorded for this workspace.", Body, Muted, 0);
    else if (a->git) {
        add(a->name, Title, Text, 2);
        add(a->status + " · checked " + localTime(a->time), Small, Muted, 12);
        add(a->git->branch.empty() ? "Repository status" : "Branch " + a->git->branch, Bold, Text, 4);
        add(a->git->status, Body, Muted, 4);
        if (a->git->changes >= 0) add("Working tree changes: " + std::to_string(a->git->changes), Body, Muted, 4);
        add("Compared with the last fetched reference.", Small, Muted, 0);
    } else {
        add(a->name, Title, Text, 2);
        add((paused ? "Updates paused" : a->status) + " · " + localTime(a->time), Small, Muted, 12);
        if (const int office = officeLayout().officeFor(view.workspace, a->id); office >= 0)
            add("Office · " + roomName(office), Small, Accent, 10);
        if (const auto line = loungeLine(*a); !line.empty()) add(line, Small, Accent, 10);
        if (const auto waiting = officeWaiting.find({view.workspace, a->id}); waiting != officeWaiting.end())
            add(waiting->second, Small, Amber, 10);
        for (auto* s : a->requests) {
            add(s->name + (s->request.kind == "approval" ? " · Approval requested" : " · Input requested"), Bold, Amber, 3);
            add(s->request.text, Body, Text, 8);
            if (s->codex()) {
                button(s->request.kind == "approval" ? "Review in Codex" : "Respond in Codex", x, y, [copy = *s] { respond(copy); }, true, &area);
                y += 38;
            } else add("Respond in the Claude session " + s->parentSession, Small, Muted, 12);
        }
        add("Codex delegation", Bold, Text, 4);
        if (a->supervisors.empty() && a->reports.empty()) {
            add("No active delegation recorded.", Body, Muted, 10);
        } else {
            for (const auto* s : a->supervisors) add("Delegated by " + s->label(), Body, Muted, 4);
            for (const auto* s : a->reports) add("Delegated to " + s->label(), Body, Muted, 4);
            y += 6;
        }
        add("Current work", Bold, Text, 4);
        const auto asOf = !paused && view.fresh && problem.empty() && snapshot.updated <= nowMs() ? snapshot.updated : 0;
        auto sessions = a->working;
        for (auto* s : a->requests)
            if (std::find(sessions.begin(), sessions.end(), s) == sessions.end()) sessions.push_back(s);
        // A quiet reply remains visible alongside a busy one without changing the agent's activity status.
        for (auto* s : a->members)
            if (s->active && snapshot.updated - s->time < 15 * 60000 &&
                std::find(sessions.begin(), sessions.end(), s) == sessions.end()) sessions.push_back(s);
        if (sessions.empty() && !a->members.empty()) sessions.push_back(a->members.front());
        for (auto* s : sessions) {
            add(s->label(), Small, Accent, 2);
            bool working = std::find(a->working.begin(), a->working.end(), s) != a->working.end();
            add(paused ? "Updates paused." : s->statusText(view.fresh, working), Small, Muted, 3);
            if (const auto line = s->replyText(asOf); !line.empty())
                add(line, Small, line.starts_with("On this reply") ? Text : Muted, 3);
            add(s->task, Body, Text, 3);
            if (s->codex()) add(taskSkills(*s), Small, s->skills.empty() ? Muted : Accent, 3);
            if (s->request.text.empty() && !s->action.empty() && s->action != s->task) add(s->action, Body, Muted, 0);
            y += 10;
        }
        // R29: Open computer shows the demo. View live work shows the full list of steps, as before.
        float bx = x;
        if (demo::hasComputer(*a)) {
            const auto before = hits.size();
            bx += button("Open computer", bx, y, [id = a->id] { openComputer(id); }, false, &area) + 6;
            if (hits.size() > before) hits.back().tip = "Its demo, or its live steps if it has none";
        }
        if (!showLive) button(a->working.empty() ? "View latest work" : "View live work", bx, y, [] { setLive(true); }, false, &area);
        if (bx > x || !showLive) y += 40;
        if (badgeType(*a) >= 0) {
            button("Skills and badge", x, y, openStudio, false, &area);
            y += 40;
        }
        add("Completed turns (" + std::to_string(a->history.size()) + ")", Bold, Text, 6);
        if (a->history.empty()) add("No completed turns recorded.", Body, Muted, 0);
        for (auto* t : a->history) {
            string key = t->session + std::to_string(t->time);
            bool open = openTurns.count(key);
            auto row = box(x - 6, y, w + 10, 38);
            if (hovered(row) && hovered(area)) fill(row, Raised, 6);
            if (row.bottom > area.top && row.top < area.bottom) {
                text(open ? "▾" : "▸", x - 2, y + 3, 14, Body, Muted);
                text(t->task, x + 14, y + 3, w - 16, Body);
                text(t->session + " · " + localTime(t->time), x + 14, y + 20, w - 16, Small, Muted);
            }
            hit(row, [key] { if (!openTurns.erase(key)) openTurns.insert(key); redraw(); }, "", &area);
            y += 41;
            if (!open) continue;
            float left = x, full = w;
            x += 14; w -= 16;
            add(t->task, Body, Text, 6);
            add(t->summary.empty() ? "No completion summary recorded." : t->summary, Body, Muted, 6);
            if (view.workspace == snapshot.primary)
                for (auto& q : snapshot.requirements)
                    if (std::find(t->requirements.begin(), t->requirements.end(), q.id) != t->requirements.end())
                        add(q.id + " · " + q.title + (q.proven ? " · Acceptance test passed" : " · Acceptance test pending"), Small, Accent, 4);
            x = left; w = full; y += 8;
        }
    }
    endScroll(detailScroll, y + detailScroll.y - area.top + 6);
}

#include "away.inl"
static void drawFeed(D2D1_RECT_F r) {
    panel(r);
    float x = r.left + 12, y = r.top + 9;
    if (away::available()) {
        string name = "While you were away";
        if (away::history.periods.size() > 1) name += " · " + std::to_string(away::history.periods.size()) + " absences";
        x += button(name,x,y,away::openTab,away::selected) + 6;
        if (x+buttonWidth("Activity")+buttonWidth("Assignments")+buttonWidth("Dismiss")+30 > r.right) {
            x = r.left + 12; y += 30;
        }
    }
    auto tab = [&](const char* name, bool tasks) {
        x += button(name, x, y, [tasks] { away::selected = false; showTasks = tasks; feedScroll.y = 0; redraw(); }, !away::selected && showTasks == tasks) + 6;
    };
    tab("Activity", false);
    tab("Assignments", true);
    y += 34;
    if (away::selected) { away::draw(r,y); return; }
    if (!showTasks) {
        x = r.left + 12;
        auto chip = [&](const string& id, const string& name) {
            if (x + buttonWidth(name) > r.right - 12 && x > r.left + 12) { x = r.left + 12; y += 31; }
            x += button(name, x, y, [id] {
                if (id.empty()) filters.clear(); else if (!filters.erase(id)) filters.insert(id);
                feedScroll.y = 0;
                redraw();
            }, id.empty() ? filters.empty() : filters.count(id) > 0) + 6;
        };
        chip("", "All agents");
        for (auto& a : view.agents) if (!a.git) chip(a.id, a.name);
        y += 33;
    }
    auto area = D2D1::RectF(r.left + 1, std::min(y, r.bottom - 6), r.right - 1, r.bottom - 6);
    beginScroll(feedScroll, area);
    y -= feedScroll.y;
    float left = r.left + 14, w = r.right - r.left - 32;
    int shown = 0;
    auto row = [&](const string& lead, UINT color, const string& note, const string& tip) {
        text(lead, left, y + 4, 112, Small, color);
        text(note, left + 118, y + 3, w - 118, Body);
        hit(box(left, y, w, 25), nullptr, tip, &area);
        y += 25;
        ++shown;
    };
    if (showTasks) for (auto& t : view.tasks)
        row(t.status == "active" || t.status == "in progress" ? "In progress" : t.status == "complete" ? "Complete" : t.status == "blocked" ? "Blocked" : t.status,
            t.status == "complete" ? Muted : t.status == "blocked" ? Amber : Accent, t.title + " · " + t.owner, t.title + "\n" + t.owner + " · " + t.status);
    else for (auto& e : view.records) {
        if (shown == 30) break;
        bool match = filters.empty();
        for (auto* p : e.people) for (auto& a : view.agents) match |= filters.count(a.id) && std::find(a.members.begin(), a.members.end(), p) != a.members.end();
        if (match) row(localTime(e.time), Muted, e.note, e.note);
    }
    if (!shown) { text(showTasks ? "No assignments recorded for this workspace." : "No recorded activity for this selection.", left, y + 4, w, Body, Muted); y += 25; }
    endScroll(feedScroll, y + feedScroll.y - area.top);
}

static void drawTip(float W, float H) {
    float mx = mouse.x / scale, my = mouse.y / scale;
    tipScroll.area = {};
    for (auto h = hits.rbegin(); h != hits.rend(); ++h) {
        if (!inside(h->r, mx, my)) continue;
        if (h->tip.empty() || W <= 28 || H <= 22) break;
        float maxWidth = W - 28;
        float contentWidth = std::min(320.f, maxWidth);
        auto* tip = layout(h->tip, Small, contentWidth, true);
        if (!tip) break;
        DWRITE_TEXT_METRICS metrics{};
        tip->GetMetrics(&metrics);
        if (metrics.height + 14 > H - 8 && contentWidth < maxWidth) {
            DWRITE_TEXT_METRICS wider{};
            tip->SetMaxWidth(maxWidth);
            tip->GetMetrics(&wider);
            if (wider.height < metrics.height) {
                contentWidth = maxWidth;
                metrics = wider;
            }
        }
        const string scrollHint = "Scroll while hovering";
        float fittedWidth = std::clamp(std::ceil(metrics.widthIncludingTrailingWhitespace), 1.f, contentWidth);
        if (metrics.height + 14 > H - 8)
            fittedWidth = std::min(maxWidth, std::max(fittedWidth, std::ceil(measure(scrollHint, Small).width)));
        tip->SetMaxWidth(fittedWidth);
        if (fittedWidth != contentWidth) {
            tip->GetMetrics(&metrics);
        }
        contentWidth = fittedWidth;
        bool scrollable = metrics.height + 14 > H - 8;
        float footer = scrollable && H >= 54 ? 20.f : 0.f;
        float height = std::min(metrics.height + 14 + footer, H - 8);
        float w = contentWidth + 20;
        float x = std::clamp(mx + 14, 4.f, std::max(4.f, W - w - 4));
        float preferredY = my + 20 + height <= H - 4 ? my + 20 : my - height - 4;
        float y = std::clamp(preferredY, 4.f, std::max(4.f, H - height - 4));
        auto r = box(x, y, w, height);
        if (h->tip != activeTip) tipScroll.y = 0;
        activeTip = h->tip;
        tipScroll.max = std::max(0.f, metrics.height - (height - 14 - footer));
        tipScroll.y = std::clamp(tipScroll.y, 0.f, tipScroll.max);
        if (scrollable) tipScroll.area = h->r;
        fill(r, 0x101824, 6);
        outline(r, 0x52677b, 6);
        auto content = box(x + 6, y + 7, w - 12, height - 14 - footer);
        target->PushAxisAlignedClip(content, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        target->DrawTextLayout({x + 10, y + 7 - tipScroll.y}, tip, ink(Text), D2D1_DRAW_TEXT_OPTIONS(4));
        target->PopAxisAlignedClip();
        if (footer) text(scrollHint, x + 10, y + height - footer - 4, contentWidth, Small, Muted);
        tip->Release();
        return;
    }
    activeTip.clear();
    tipScroll.y = 0;
}

#include "management.inl"
#include "find.inl"

static bool createTarget() {
    if (target) return true;
    RECT c;
    GetClientRect(window, &c);
    auto props = D2D1::RenderTargetProperties();
    props.dpiX = props.dpiY = 96 * scale;
    if (FAILED(factory->CreateHwndRenderTarget(props, D2D1::HwndRenderTargetProperties(window, D2D1::SizeU(c.right, c.bottom)), &target))) return false;
    return SUCCEEDED(target->CreateSolidColorBrush(D2D1::ColorF(0), &brush));
}
static void dropTarget() {
    computer::dropBitmap();
    if (brush) brush->Release();
    if (target) target->Release();
    brush = nullptr;
    target = nullptr;
}

// What the header says about updates, and the top buttons too when nothing new arrives.
static bool startingUpdates() { return !view.fresh && nowMs() - watcherStarted < 60000; }
static string updateState() { return paused ? "Paused" : view.fresh ? "Live" : startingUpdates() ? "Starting updates…" : "Disconnected"; }
static string cardDetail(const string& detail) { return paused || !view.fresh ? updateState() : detail; }

static void paint() {
    if (!createTarget()) { dropTarget(); return; }
    finder::dropOldMark();
    target->BeginDraw();
    target->SetTransform(D2D1::Matrix3x2F::Identity());
    target->Clear(D2D1::ColorF(Bg));
    hits.clear();
    floorCells.clear();
    studioControls.clear();
    for (Scroll* s : {&agentScroll, &detailScroll, &feedScroll, &floorScroll, &liveScroll, &pageScroll, &skillScroll, &computer::scroll, &computer::details}) s->area = {};  // Only drawn lists scroll.
    if (computer::showing && (showManagement || showStudio || showBoard || showOrg || !computer::owner())) computer::close();  // Another page, or its agent left the records.
    float W = target->GetSize().width, H = target->GetSize().height;

    fill(box(0, 0, W, 52), 0x111520);
    fill(box(0, 51, W, 1), Line);
    const string brand = "AgentHub";
    const string version = " Viewer v4";
    float brandEnd = 16 + std::ceil(measure(brand, Title).width);
    float versionWidth = std::ceil(measure(version, Title).width);
    text(brand, 16, 13, brandEnd - 16, Title);
    text(version, brandEnd, 13, versionWidth, Title, Accent);
    float tab = brandEnd + versionWidth + 24;
    tab += button("Live office", tab, 13, [] { showBoard = showOrg = false; computer::close(); leaveStudio(false); }, !showManagement && !showStudio && !showBoard && !showOrg) + 6;
    tab += button("Management", tab, 13, [] { showBoard = showOrg = false; leaveStudio(true); }, showManagement && !showBoard && !showOrg) + 6;
    button("Agent Studio", tab, 13, [] { showBoard = showOrg = false; openStudio(); }, showStudio && !showBoard && !showOrg);
    const bool starting = startingUpdates();
    const string state = updateState();
    UINT stateInk = paused || starting ? Amber : view.fresh ? Accent : Red;
    const string pause = string(paused ? "Resume" : "Pause") + (W < 900 ? "" : " updates");  // Short in a narrow window, to leave room for Find.
    float x = W - 16 - buttonWidth(pause);
    button(pause, x, 13, [] { paused = !paused; tick(); redraw(); });
    x -= buttonWidth("Guide") + 8;
    button("Guide", x, 13, [] { ShellExecuteW(window, L"open", L"https://garrrynedshed.github.io/AgentHub_Viewer/guide/", nullptr, nullptr, SW_SHOWNORMAL); });
    x -= buttonWidth("Find") + 8;
    button("Find", x, 13, finder::open);
    hits.back().tip = finder::tip;
    x -= measure(state, Small).width + 16;
    text(state, x, 18, 200, Small, stateInk);
    dot(x - 10, 26, 3.5f, stateInk);

    float y = 64, pad = 14;
    // R15: the count of everything recorded as waiting on the customer. The same list as Overview, so it never disagrees.
    if (const string s = waitBanner(waits, paused ? "Updates paused" : view.fresh ? "" : "Disconnected", nowMs(), starting ? nowMs() - opened : -1); !s.empty()) {
        const bool stale = paused || !view.fresh;
        const string open = "Open list";
        const float ow = measure(open, Bold).width;
        auto r = box(pad, y, W - pad*2, 34);
        fill(r, stale ? 0x3a1f24 : 0x33291c, 8);
        outline(r, stale ? 0x7a3844 : 0x7a6038, 8);
        text(s, pad + 14, y + 8, W - pad*2 - ow - 48, Bold, stale ? Red : Amber);
        text(open + " ›", W - pad - ow - 30, y + 8, ow + 20, Bold, stale ? Red : Amber);
        hit(r, openWaitList, "Open the Waiting on you list (W)");
        y += 44;
    }
    float fx = pad;
    // The floors, then Ideas and Promotions, all alike.
    auto card = [&](const string& number, const string& name, string detail, bool on, bool active, const string& tip, std::function<void()> click, UINT colour = Accent) {
        detail = cardDetail(detail);
        float w = std::clamp(std::max(measure(name, Bold).width + 24, measure(detail, Small).width) + 28, 150.f, 280.f);
        if (fx + w > W - pad && fx > pad) { fx = pad; y += 54; }
        auto r = box(fx, y, w, 46);
        fill(r, on || hovered(r) ? Raised : Panel, 8);
        outline(r, on ? Accent : Line, 8);
        text(number + name, fx + 12, y + 5, w - 20, Bold);
        text(detail, fx + 12, y + 24, w - 20, Small, active && !paused ? colour : Muted);
        hit(r, std::move(click), tip);
        fx += w + 8;
    };
    if (!showManagement && !showStudio && !showBoard && !showOrg && !computer::showing) {
        for (size_t i = 0; i < view.floors.size(); ++i) {
            auto& f = view.floors[i];
            string names;
            for (auto& n : f.active) names += "\n" + n;
            card(std::to_string(i + 1) + " · ", f.name, f.active.empty() ? "No recent activity" : std::to_string(f.active.size()) + " active · " + f.active[0],
                 f.path == view.workspace, !f.active.empty(), f.path + names, [path = f.path] { pickFloor(path); });
        }
        const auto ideas = ideaBoard(snapshot);
        const auto openIdeas = std::count_if(ideas.begin(), ideas.end(), [](auto* i) { return ideaSection(*i) == IdeaSection::Open; });
        card("", "Ideas", std::to_string(openIdeas) + " open", false, view.fresh && openIdeas, "Open the idea board",
             [] { showBoard = true; boardTab = 1; pageScroll.y = 0; rebuild(); });
        refreshChoices();
        const auto reviews = allReviews();
        const int waiting = awaitingDecisions(reviews);
        const auto approvals = unrecorded(reviews);
        const auto approved = approvals.count();
        const bool unchecked = !approvals.unchecked.empty();
        card("", "Promotions", reviewLoaded ? promotionsDetail(waiting, approved, unchecked) : "Could not read decisions", false,
             view.fresh && reviewLoaded && (waiting || approved || unchecked), "Decide which ideas to select", [] { showBoard = true; boardTab = 2; pageScroll.y = 0; rebuild(); },
             approved || unchecked ? Amber : Accent);
        y += 56;
    }

    bool moving = false;
    if (!showBoard) cards::resetColumns();
    if (computer::showing) computer::draw(D2D1::RectF(pad, y, W - pad, H - pad), W);  // R29: over the whole page under the banner.
    else if (showBoard) drawBoard(D2D1::RectF(pad, y, W - pad, H - pad));
    else if (showOrg) drawOrg(D2D1::RectF(pad, y, W - pad, H - pad));
    else if (showStudio) drawStudio(D2D1::RectF(pad, y, W - pad, H - pad));
    else if (showManagement && !view.floors.empty()) drawManagement(D2D1::RectF(pad, y, W - pad, H - pad));
    else if (!view.floors.empty() && H - y > 120) {
        float side = std::clamp(W * .29f, 290.f, 420.f), lw = W - pad*3 - side, tall = H - y - pad;
        float top = showLive ? tall * .68f : std::min((lw - 12) * 496 / 832 + 49, tall * (tall < 560 ? .55f : .68f)), sx = pad*2 + lw;
        if (!showLive && tall >= 560) top = std::max(top, std::min(tall - 152, 49 + officeLayout().height() * std::min(.625f, (lw - 12) / officeLayout().width())));  // A grown floor.
        if (away::selected) top = std::min(top, std::max(80.f,tall-228));
        float agentsH = std::min(tall * .45f, 46 + 44.f * view.agents.size());
        moving = drawFloor(box(pad, y, lw, top));
        drawFeed(D2D1::RectF(pad, y + top + 12, pad + lw, H - pad));
        drawAgents(box(sx, y, side, agentsH));
        drawDetails(D2D1::RectF(sx, y + agentsH + 12, W - pad, H - pad));
    } else if (view.floors.empty()) text(problem.empty() ? "Waiting for agents" : problem, 0, H / 2 - 12, W, Title, Muted, false, true);
    if (draggingRoom) moving = drawHeldRoom() || moving;
    else if (finder::showing) target->FillRectangle(box(0, 0, W, H), ink(0x080c14, .65f));
    else if (boxStart < 0) drawTip(W, H);
    if (target->EndDraw() == D2DERR_RECREATE_TARGET) { dropTarget(); redraw(); }
    if (moving) SetTimer(window, 2, 16, nullptr);
    else KillTimer(window, 2);
}

// ---------- Window ----------
static void step(int by) {
    if (view.agents.empty()) return;
    int n = int(view.agents.size()), i = 0;
    while (i < n && view.agents[i].id != selectedAgent) ++i;
    i = std::clamp(i + by, 0, n - 1);
    float top = i * 44.f, low = std::max(0.f, top + 44 - (agentScroll.area.bottom - agentScroll.area.top));
    agentScroll.y = std::min(std::max(agentScroll.y, low), top);
    pickAgent(string(view.agents[i].id));
}

static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b) {
    switch (m) {
        case WM_PAINT: ValidateRect(w, nullptr); paint(); return 0;  // Painting may ask for another pass.
        case WM_ERASEBKGND: return 1;
        case WM_SIZE:
            if (target) target->Resize(D2D1::SizeU(LOWORD(b), HIWORD(b)));
            InvalidateRect(w, nullptr, FALSE);
            return 0;
        case WM_DPICHANGED: {
            scale = LOWORD(a) / 96.f;
            if (target) target->SetDpi(96 * scale, 96 * scale);
            auto* r = reinterpret_cast<RECT*>(b);
            SetWindowPos(w, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case WM_GETMINMAXINFO: reinterpret_cast<MINMAXINFO*>(b)->ptMinTrackSize = {LONG(860 * scale), LONG(700 * scale)}; return 0;
        case WM_TIMER:
            if (a == 1) tick(); else if (a == 3) computer::poll(); else redraw();
            return 0;
        case WM_MOUSEMOVE: {
            mouse = {GET_X_LPARAM(b), GET_Y_LPARAM(b)};
            if (boxStart >= 0) {
                const int slot = floorSlotAt(mouse.x / scale, mouse.y / scale);
                if (slot >= 0) boxEnd = slot;
            }
            if (draggedSlot >= 0 && !draggingRoom &&
                (std::abs(mouse.x - dragOrigin.x) >= GetSystemMetrics(SM_CXDRAG) ||
                 std::abs(mouse.y - dragOrigin.y) >= GetSystemMetrics(SM_CYDRAG))) {
                draggingRoom = true;
                roomLiftStarted = GetTickCount64();
                tipScroll.area = {};
            }
            TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, w, 0};
            TrackMouseEvent(&t);
            redraw();
            return 0;
        }
        case WM_MOUSELEAVE:
            if (draggedSlot < 0 && boxStart < 0) mouse = {-1, -1};
            redraw();
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(b) == HTCLIENT) {
                bool link = false;
                POINT p;
                GetCursorPos(&p);
                ScreenToClient(w, &p);
                for (auto& h : hits) link |= h.click && inside(h.r, p.x / scale, p.y / scale);
                const int slot = floorSlotAt(p.x / scale, p.y / scale);
                SetCursor(LoadCursor(nullptr, placingOffices && (slot >= 0 || boxStart >= 0) ? IDC_CROSS :
                    draggedSlot >= 0 || (!link && slot >= 0 && officeLayout().roomAt(slot) >= 0)
                    ? IDC_SIZEALL : link ? IDC_HAND : IDC_ARROW));
                return TRUE;
            }
            break;
        case WM_LBUTTONDOWN: {
            if (finder::closed && DWORD(GetMessageTime()) - finder::closed < GetDoubleClickTime()) return 0;  // The second half of a double-click on a match or on Close.
            const POINT p{GET_X_LPARAM(b), GET_Y_LPARAM(b)};
            const int slot = floorSlotAt(p.x / scale, p.y / scale);
            if (std::none_of(hits.begin(), hits.end(), [&](auto& h) { return h.tip == finder::tip && inside(h.r, p.x / scale, p.y / scale); })) {
                landing = {};
                redraw();
            }
            if (placingOffices && inside(floorScroll.area, p.x / scale, p.y / scale)) {
                if (slot >= 0) {
                    boxStart = boxEnd = slot;
                    tipScroll.area = {};
                    SetCapture(w);
                    redraw();
                }
                return 0;
            }
            for (auto h = hits.rbegin(); h != hits.rend(); ++h)
                if (h->click && inside(h->r, p.x / scale, p.y / scale)) {
                    auto click = h->click;  // The click can repaint and clear the list.
                    click();
                    return 0;
                }
            if (slot >= 0 && officeLayout().roomAt(slot) >= 0) {
                draggedSlot = slot;
                dragOrigin = p;
                dragScale = floorScale;
                const auto room = officeLayout().room(slot);
                roomGrab = {(p.x / scale - floorOrigin.x) / floorScale - room.x,
                            (p.y / scale - floorOrigin.y) / floorScale - room.y};
                SetCapture(w);
            }
            return 0;
        }
        case WM_LBUTTONUP:
            if (boxStart >= 0) {
                const float x = GET_X_LPARAM(b) / scale, y = GET_Y_LPARAM(b) / scale;
                const int first = boxStart, pointed = floorSlotAt(x, y);
                const int last = pointed >= 0 ? pointed : boxEnd;
                boxStart = boxEnd = -1;
                ReleaseCapture();
                if (inside(floorScroll.area, x, y)) {
                    auto next = officeLayout();
                    const int added = next.addOffices(first, last);
                    if (added > 0 && saveOfficeLayout(next)) placingOffices = false;
                    else if (added < 0)
                        MessageBoxW(w, L"The selection exceeds the 30-room limit. Select fewer cells.",
                                    L"Place offices", MB_OK | MB_ICONINFORMATION);
                }
                redraw();
            } else if (draggedSlot >= 0) {
                const int source = draggedSlot;
                const int dest = floorSlotAt(GET_X_LPARAM(b) / scale, GET_Y_LPARAM(b) / scale);
                bool moved = draggingRoom;
                draggedSlot = -1;
                draggingRoom = false;
                ReleaseCapture();
                auto next = officeLayout();
                if (moved && dest >= 0 && next.moveRoom(source, dest) && saveOfficeLayout(next)) markers.clear();
                redraw();
            }
            return 0;
        case WM_RBUTTONUP:
            landing = {};
            redraw();
            if (draggedSlot < 0 && !placingOffices && !computer::showing) {
                const float x = GET_X_LPARAM(b) / scale, y = GET_Y_LPARAM(b) / scale;
                roomOptions(floorSlotAt(x, y), x, y);
            }
            return 0;
        case WM_CAPTURECHANGED:
            boxStart = boxEnd = -1;
            draggedSlot = -1;
            draggingRoom = false;
            redraw();
            return 0;
        case WM_MOUSEWHEEL: {
            POINT p{GET_X_LPARAM(b), GET_Y_LPARAM(b)};
            ScreenToClient(w, &p);
            if (tipScroll.max > 0 && tipScroll.area.bottom > tipScroll.area.top &&
                inside(tipScroll.area, p.x / scale, p.y / scale)) {
                tipScroll.y = std::clamp(tipScroll.y - GET_WHEEL_DELTA_WPARAM(a) * .6f, 0.f, tipScroll.max);
                redraw();
                return 0;
            }
            for (Scroll* s : {&agentScroll, &detailScroll, &feedScroll, &floorScroll, &liveScroll, &pageScroll, &skillScroll, &computer::scroll, &computer::details})
                if (inside(s->area, p.x / scale, p.y / scale)) s->y = std::clamp(s->y - GET_WHEEL_DELTA_WPARAM(a) * .6f, 0.f, s->max);
            redraw();
            return 0;
        }
        case WM_KEYDOWN:
            if (a == 'F' && finder::ctrlOnly()) {
                if (draggedSlot < 0 && boxStart < 0 && !menuOpen && !finder::showing) finder::open();
                return 0;
            }
            if (a == VK_ESCAPE && (b & (1LL << 30))) return 0;  // Still held down after closing Find or a form.
            if (computer::showing) {  // R29: the monitor keeps every key but Find. Nothing underneath changes.
                if (a == VK_ESCAPE) computer::close();
                else if (a == VK_RETURN && !(b & (1LL << 30))) computer::openDemo();  // Held, it would open many tabs.
                else computer::scrollBy(a);
                return 0;
            }
            if (a == VK_ESCAPE && (showBoard || showOrg)) {
                if (showOrg && !orgCard.empty()) orgCard.clear();
                else showBoard = showOrg = false;
                redraw();
                return 0;
            }
            if (a == VK_ESCAPE && placingOffices && !showManagement && !showStudio && !showLive) {
                placingOffices = false;
                if (boxStart >= 0) ReleaseCapture();
                redraw();
                return 0;
            }
            if (a == VK_ESCAPE && draggedSlot >= 0) {
                ReleaseCapture();
                return 0;
            }
            if (showStudio) {
                int n = int(studioControls.size());
                if (a == VK_ESCAPE) leaveStudio(false);
                else if (a == 'W') openWaitList();   // Asks about unsaved badge changes first.
                else if (a == 'S' && (GetKeyState(VK_CONTROL) < 0)) {
                    if (badgeSettings.save())
                        for (int i = 0; i < n; ++i)
                            if (studioControls[i].tip == "Find on the office floor") studioFocus = i;
                    redraw();
                } else if (a == VK_TAB && n) {
                    bool backwards = GetKeyState(VK_SHIFT) < 0;
                    studioFocus = studioFocus < 0 ? (backwards ? n - 1 : 0)
                        : (studioFocus + (backwards ? n - 1 : 1)) % n;
                    redraw();
                } else if ((a == VK_RETURN || a == VK_SPACE) && studioFocus >= 0 && studioFocus < n) {
                    auto click = studioControls[studioFocus].click;
                    click();
                } else if (n && (a == VK_UP || a == VK_DOWN)) {
                    studioFocus = std::clamp(studioFocus + (a == VK_DOWN ? 1 : -1), 0, n - 1);
                    redraw();
                } else if (a == VK_NEXT || a == VK_PRIOR) {
                    skillScroll.y = std::clamp(skillScroll.y + (a == VK_NEXT ? 240.f : -240.f), 0.f, skillScroll.max);
                    redraw();
                }
            }
            else if (a == 'S') openStudio();
            else if (a == 'W') openWaitList();
            else if (a == 'M') setManagement(!showManagement);
            else if (showManagement && a == VK_ESCAPE && records::opened) records::back();
            else if (showManagement && a == VK_ESCAPE) setManagement(false);
            else if (showManagement) {
                const float leap = page == 6 ? statsLeap : 500;
                float jump = a == VK_DOWN ? 60 : a == VK_UP ? -60 : a == VK_NEXT ? leap : a == VK_PRIOR ? -leap : 0;
                pageScroll.y = std::clamp(pageScroll.y + jump, 0.f, pageScroll.max);
                if (a >= '1' && a <= '7') showPage(int(a - '1'));
                if (page == 6 && (a == VK_LEFT || a == VK_RIGHT)) showWindow(a == VK_LEFT ? StatsWindow::Today : StatsWindow::Previous);
                redraw();
            }
            else if (showBoard || showOrg) return 0;
            else if (a == 'A' && away::available()) away::openTab();
            else if (a == 'D' && away::selected && !(b & (1LL<<30))) away::dismiss();
            else if (a == VK_NEXT || a == VK_PRIOR) {
                float leap = std::max(20.f,feedScroll.area.bottom-feedScroll.area.top-24);
                feedScroll.y = std::clamp(feedScroll.y + (a == VK_NEXT ? leap : -leap), 0.f, feedScroll.max);
                redraw();
            }
            else if (a == 'C' && !(b & (1LL << 30)) && GetKeyState(VK_CONTROL) >= 0 && GetKeyState(VK_MENU) >= 0) openComputer(selectedAgent);
            else if (a == VK_DOWN) step(1);
            else if (a == VK_UP) step(-1);
            else if (a == 'L') setLive(!showLive);
            else if (a >= '1' && a <= '9' && a - '1' < view.floors.size()) pickFloor(string(view.floors[a - '1'].path));
            return 0;
        case WM_APP: {  // The token update finished.
            auto* result = reinterpret_cast<string*>(b);
            usageStatus = *result;
            delete result;
            updatingUsage = false;
            redraw();
            return 0;
        }
        case WM_CLOSE: if (!finishStudioEdit()) return 0; break;
        case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(w, m, a, b);
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    root = exe;
    root.erase(root.find_last_of(L'\\'));
    badgeSettings.load(std::filesystem::path(root) / "badge-settings.json");
    skillCatalog.load(root);
    snapshotPath = root + L"\\office-state.js";
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    floorPath = root + L"\\office-layout.local.txt";
    if ((argc == 3 || argc == 5) && !lstrcmpW(argv[1], L"--snapshot")) { snapshotPath = argv[2]; ownSnapshot = true; }
    const bool ownFloor = ownSnapshot && argc == 5 && !lstrcmpW(argv[3], L"--layout");
    if (ownFloor) floorPath = argv[4];
    LocalFree(argv);
    savesFloors = !ownSnapshot || ownFloor;

    if (!ownSnapshot) {
        CreateMutexW(nullptr, FALSE, L"Local\\AgentHub_Desktop");
        if (GetLastError() == ERROR_ALREADY_EXISTS) {
            if (HWND other = FindWindowW(L"AgentHubDesktop", nullptr)) {
                if (IsIconic(other)) ShowWindow(other, SW_RESTORE);
                SetForegroundWindow(other);
            }
            return 0;
        }
    }
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)) ||
        FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &factory)) ||
        FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&writer)))) {
        MessageBoxW(nullptr, L"AgentHub Viewer v4 could not start Direct2D.", L"AgentHub Viewer v4", MB_ICONERROR);
        return 1;
    }
    auto font = [](Font f, const wchar_t* name, DWRITE_FONT_WEIGHT weight, float size) {
        writer->CreateTextFormat(name, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"", &fonts[f]);
    };
    font(Body, L"Segoe UI", DWRITE_FONT_WEIGHT_NORMAL, 13);
    font(Bold, L"Segoe UI", DWRITE_FONT_WEIGHT_SEMI_BOLD, 13);
    font(Small, L"Segoe UI", DWRITE_FONT_WEIGHT_NORMAL, 12);
    font(Title, L"Segoe UI", DWRITE_FONT_WEIGHT_BOLD, 18);
    font(Mono, L"Consolas", DWRITE_FONT_WEIGHT_BOLD, 12);
    font(Pixel, L"Consolas", DWRITE_FONT_WEIGHT_SEMI_BOLD, 11);
    font(Code, L"Consolas", DWRITE_FONT_WEIGHT_NORMAL, 12);
    font(Big, L"Segoe UI", DWRITE_FONT_WEIGHT_SEMI_BOLD, 28);
    font(NameTag, L"Segoe UI", DWRITE_FONT_WEIGHT_SEMI_BOLD, 10);
    fonts[NameTag]->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, office::tagHeight, 9.5f);  // The baseline, from the strip's top.

    WNDCLASSEXW c{};
    c.cbSize = sizeof c;
    c.lpfnWndProc = proc;
    c.hInstance = instance;
    c.hIcon = c.hIconSm = LoadIconW(instance, MAKEINTRESOURCEW(1));
    c.lpszClassName = L"AgentHubDesktop";
    RegisterClassExW(&c);
    scale = GetDpiForSystem() / 96.f;
    RECT work;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int w = std::min<int>(int(1280 * scale), work.right - work.left), h = std::min<int>(int(880 * scale), work.bottom - work.top);
    window = CreateWindowExW(0, c.lpszClassName, L"AgentHub Viewer v4", WS_OVERLAPPEDWINDOW,
        work.left + (work.right - work.left - w) / 2, work.top + (work.bottom - work.top - h) / 2, w, h, nullptr, nullptr, instance, nullptr);
    if (!window) return 1;
    scale = GetDpiForWindow(window) / 96.f;
    BOOL dark = TRUE;
    DwmSetWindowAttribute(window, 20, &dark, sizeof dark);  // Dark title bar
    tick();
    ShowWindow(window, show);
    SetTimer(window, 1, 2000, nullptr);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    return 0;
}
