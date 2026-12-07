// AgentHub desktop: the Live office, drawn with Direct2D.
// Usage: AgentHub.exe [--snapshot file]   (a custom snapshot never starts the watcher)
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <d2d1.h>
#include <dwmapi.h>
#include <dwrite.h>
#include <shellapi.h>
#include <winhttp.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <set>
#include "live.hpp"
#include "manage.hpp"
#include "model.hpp"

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
struct Point { float x, y; };

static HWND window;
static wstring root, snapshotPath;
static bool ownSnapshot = false, paused = false, showTasks = false, showLive = false, liveGrew = false, showManagement = false;
static string selectedFloor, selectedAgent, selectedSession, problem;
static Snapshot snapshot;
static View view;
static LiveLog live;
static Management manage;
static FILETIME lastWrite{};
static int64_t watcherStarted = 0;
static std::set<string> openTurns, filters;
static std::map<string, Point> markers;
static Scroll agentScroll, detailScroll, feedScroll, liveScroll, pageScroll;
static vector<Hit> hits;
static POINT mouse{-1, -1};
static float scale = 1;

static ID2D1Factory* factory;
static IDWriteFactory* writer;
static ID2D1HwndRenderTarget* target;
static ID2D1SolidColorBrush* brush;
enum Font { Body, Bold, Small, Title, Mono, Pixel, Code, Big, FontCount };
static IDWriteTextFormat* fonts[FontCount];

const UINT Bg = 0x0d1018, Panel = 0x141925, Line = 0x272f40, Muted = 0x98a5bb, Text = 0xedf2fc, Accent = 0x79e0c6, Amber = 0xefb978, Red = 0xf3a99d, Raised = 0x1d2636, Quiet = 0x64728a;
const UINT roomColors[] = {0xf2bf79, 0xc7a6fa, 0x79e0c6, 0x89c9f0, 0xefb978, 0xf3a99d};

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
static void followLive() {
    if (!showLive || showManagement) return;
    if (const Session* s = liveSession()) liveGrew |= live.follow(*s);
}
static void rebuild() {
    view = buildView(snapshot, selectedFloor, nowMs());
    if (!currentAgent()) selectedAgent = view.agents.empty() ? "" : view.agents[0].id;
    if (showManagement) manage = buildManagement(snapshot, nowMs(), [](int64_t t) { return localTime(t); });
    followLive();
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

static void load() {
    // Sharing delete access lets the watcher replace the file while it is being read.
    HANDLE f = CreateFileW(snapshotPath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) { if (!snapshot.updated) problem = "Waiting for the first agent snapshot"; return; }
    FILETIME t{};
    LARGE_INTEGER size{};
    GetFileTime(f, nullptr, nullptr, &t);
    GetFileSizeEx(f, &size);
    if (CompareFileTime(&t, &lastWrite) != 0 && size.QuadPart < 256 * 1024 * 1024) {
        string text(size_t(size.QuadPart), 0);
        DWORD got = 0;
        if (ReadFile(f, text.data(), DWORD(text.size()), &got, nullptr)) {
            text.resize(got);
            try {
                Snapshot next = readSnapshot(text);
                string floor = view.workspace;
                view = {};  // The old view points into the old snapshot.
                view.workspace = floor;
                snapshot = std::move(next);
                lastWrite = t;
                problem.clear();
            } catch (const std::exception&) { problem = "The agent snapshot could not be read"; }
        }
    }
    CloseHandle(f);
}
static void tick() {
    ensureWatcher();
    if (!paused) { load(); rebuild(); }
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
// "Project lead" is PL and "Programmer" is PR, so neighbors stay distinct.
static string initials(const string& name) {
    size_t gap = name.find_first_of(" -");
    string s = gap == string::npos || gap + 1 >= name.size() ? name.substr(0, 2) : string{name[0], name[gap + 1]};
    for (char& c : s) c = char(toupper((unsigned char)c));
    return s;
}
static UINT stateColor(const string& s) {
    return s == "Awaiting response" || s == "Collaborating" ? Amber : s == "Working" || s == "Monitoring" ? Accent : Quiet;
}

// The pixel-art floor plan from office.js, in its 832 x 496 space.
static void px(float x, float y, float w, float h, UINT c) { target->FillRectangle(box(x, y, w, h), ink(c)); }
static void tiles(float x, float y, float w, float h, UINT base, UINT other) {
    px(x, y, w, h, base);
    for (int r = 0; r < h; r += 16) for (int c = 0; c < w; c += 16)
        if ((r + c) % 32 == 0) px(x + c, y + r, std::min(16.f, w - c), std::min(16.f, h - r), other);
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
    px(x+29, y+4, 34, 17, 0x182331); px(x+32, y+6, 28, 11, 0x2b465b); px(x+35, y+9, 19, 2, screen); px(x+35, y+13, 12, 1, screen);
    px(x+43, y+21, 7, 4, 0x232c38); px(x+35, y+28, 22, 3, 0xd2c0ae); px(x+76, y+11, 9, 11, 0xd2b78f); px(x+79, y+13, 4, 1, 0x9f816d);
    chair(x+37, y+45);
}
static void shelf(float x, float y) {
    px(x+2, y+5, 49, 21, 0x17212d); px(x, y, 49, 21, 0x6e5961); px(x+3, y+4, 43, 12, 0x373247);
    const UINT books[] = {0xaa826c, 0x6e9d99, 0x8477a0, 0xc0a181, 0x79a0bd, 0xa47687};
    for (int i = 0; i < 6; ++i) px(x + 5 + i*7, y+6, 5, 9, books[i]);
}
struct Room { float x, y, w, h; const char* name; UINT wall; };
static const Room rooms[] = {
    {28, 30, 242, 172, "PROJECT MANAGEMENT", 0x385264}, {290, 30, 252, 172, "DESIGN STUDIO", 0x4b4568}, {562, 30, 242, 172, "ENGINEERING", 0x355965},
    {28, 289, 242, 177, "STUDENT OFFICE", 0x3a5554}, {290, 289, 252, 177, "MEETING ROOM", 0x5a4c58}, {562, 289, 242, 177, "OPERATIONS", 0x3f4e66}};
static void drawOffice() {
    px(24, 27, 784, 444, 0x0b101a);
    tiles(28, 32, 776, 432, 0x222c3c, 0x253042);
    for (auto& r : rooms) {
        tiles(r.x+5, r.y+5, r.w-10, r.h-10, 0x303c50, 0x334055);
        px(r.x, r.y, r.w, 6, r.wall); px(r.x, r.y, 6, r.h, r.wall); px(r.x+r.w-6, r.y, 6, r.h, r.wall); px(r.x, r.y+r.h-6, r.w, 6, r.wall);
        px(r.x+6, r.y+6, r.w-12, 4, 0x222b3e);
        float door = r.y < 200 ? r.y + r.h - 6 : r.y;
        px(r.x+r.w/2-17, door, 34, 6, 0x263143); px(r.x+r.w/2-17, door+2, 34, 2, 0x6c7d91);
        px(r.x+13, r.y+15, r.w-26, 22, 0x222b3c); px(r.x+13, r.y+15, 3, 22, r.wall);
        text(r.name, r.x+22, r.y+19, r.w-40, Pixel, 0xcbd7e6);
        plant(r.x+r.w-33, r.y+r.h-38);
    }
    px(55, 78, 126, 98, 0x3b4c63);
    desk(71, 91, 0xefbe85); shelf(194, 84); desk(318, 91, 0xcfaaf3); desk(430, 91, 0xbf9df3); desk(581, 91, 0x77d9b8); desk(691, 91, 0x77d9b8);
    desk(56, 352, 0x84c6df); shelf(190, 353); desk(580, 352, 0xe9a88f); shelf(723, 351);
    px(335, 342, 161, 105, 0x4b4359); px(342, 349, 147, 91, 0x55475a); px(359, 377, 116, 42, 0x1d2633); px(355, 371, 116, 42, 0xa17d68); px(355, 371, 116, 4, 0xc3a088);
    for (float x : {367.f, 401.f, 435.f}) { chair(x, 350, 0x7b718e); chair(x, 416, 0x7b718e); }
    px(398, 383, 27, 14, 0xd1bb9f); px(403, 387, 17, 2, 0x8c756d); px(403, 392, 13, 2, 0x8c756d); px(439, 387, 7, 7, 0xe0aa87);
    px(28, 219, 776, 2, 0x384559); px(28, 272, 776, 2, 0x384559);
    for (float x : {144.f, 410.f, 678.f}) { px(x, 235, 10, 22, 0x37485b); px(x-6, 241, 22, 10, 0x37485b); }
    plant(45, 235); plant(768, 235);
    text("MAIN HALL", 204, 239, 100, Pixel, 0x8294ac);
}

static string tipFor(const Agent& a) {
    string s = a.name + " · " + a.status;
    s += a.git ? "\n" + a.git->status : !a.working.empty() ? "\n" + a.working[0]->task : "\nLast activity " + localTime(a.time);
    for (auto* r : a.requests) s += "\nRequest: " + r->request.text;
    if (!a.partner.empty()) s += "\nLast worked with " + a.partner + (a.shared.empty() ? "" : " on: " + a.shared);
    return s;
}

static bool drawMap(D2D1_RECT_F r) {
    float w = r.right - r.left, h = r.bottom - r.top, k = std::min(w / 832, h / 496);
    float ox = r.left + (w - 832*k) / 2, oy = r.top + (h - 496*k) / 2;
    target->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
    target->SetTransform(D2D1::Matrix3x2F::Scale(k, k) * D2D1::Matrix3x2F::Translation(ox, oy));
    drawOffice();
    target->SetTransform(D2D1::Matrix3x2F::Identity());
    target->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    bool moving = false;
    int seats[6] = {};
    for (auto& a : view.agents) {
        int seat = seats[a.room]++;
        Point goal{rooms[a.room].x + 40 + seat % 5 * 40, rooms[a.room].y + 104 + seat / 5 * 29.f};
        Point& p = markers.try_emplace(a.id, goal).first->second;
        float dx = goal.x - p.x, dy = goal.y - p.y;
        if (std::abs(dx) + std::abs(dy) > .5f) { p.x += dx * .08f; p.y += dy * .08f; moving = true; } else p = goal;
        float x = ox + p.x*k, y = oy + p.y*k, half = std::clamp(13.5f * k, 11.f, 20.f);
        auto m = box(x - half, y - half, half*2, half*2);
        bool quiet = stateColor(a.status) == Quiet;
        if (a.id == selectedAgent || hovered(m)) fill(box(m.left-3, m.top-3, half*2+6, half*2+6), 0xf4f7ff, 9);
        fill(m, roomColors[a.room], 6);
        if (quiet) target->FillRoundedRectangle(D2D1::RoundedRect(m, 6, 6), ink(0x141a26, .35f));
        text(initials(a.name), m.left, y - 7, half*2, Mono, 0x141923, false, true);
        if (!quiet) { dot(m.right - 1, m.top + 1, 5.5f, 0x141a26); dot(m.right - 1, m.top + 1, 4, stateColor(a.status)); }
        hit(m, [id = a.id] { pickAgent(id); }, tipFor(a));
    }
    return moving;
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
    string state = working ? "Working now" : "Last active " + localTime(s->time);
    text(s->label() + " · " + state, x, y, w, Small, working ? Accent : Muted);
    y += 18;
    text(s->task, x, y, w, Bold);
    y += 24;
    fill(box(r.left + 1, y, r.right - r.left - 2, 1), Line);
    auto area = D2D1::RectF(r.left + 1, y + 1, r.right - 1, r.bottom);
    float before = liveScroll.content;
    beginScroll(liveScroll, area);
    const float inner = w - 92;
    auto font = [](const Step& t) { return t.kind == Step::Say || t.kind == Step::State ? Body : Code; };
    float total = 8;
    for (auto& t : live.steps) {
        if (t.width != inner) { t.width = inner; t.height = 24 + (t.detail.empty() ? 0 : measure(t.detail, font(t), inner).height + 6); }
        total += t.height;
    }
    // Keep the reader's place when new steps arrive above it.
    if (liveGrew && liveScroll.y > 0) liveScroll.y = std::max(0.f, liveScroll.y + total - before);
    liveGrew = false;
    y = area.top + 8 - liveScroll.y;
    for (auto t = live.steps.rbegin(); t != live.steps.rend(); y += t->height, ++t) {
        if (y + t->height < area.top || y > area.bottom) continue;
        UINT c = t->kind == Step::Say ? Accent : t->kind == Step::Tool ? 0x89c9f0 : t->kind == Step::Error ? Red : Muted;
        text(localTime(t->time, true), x, y, 84, Small, Muted);
        text(t->title, x + 88, y, inner, Bold, c);
        if (!t->detail.empty()) text(t->detail, x + 88, y + 19, inner, font(*t), t->kind == Step::Say || t->kind == Step::Tool ? Text : t->kind == Step::Error ? Red : Muted, true);
    }
    if (live.steps.empty()) text(live.problem.empty() ? "No steps recorded yet." : live.problem, x, y, w, Body, Muted);
    endScroll(liveScroll, total);
}

static bool drawFloor(D2D1_RECT_F r) {
    panel(r);
    float x = r.left + 12;
    x += button("Floor plan", x, r.top + 9, [] { setLive(false); }, !showLive) + 6;
    button("Live work", x, r.top + 9, [] { setLive(true); }, showLive);
    auto body = D2D1::RectF(r.left + 6, r.top + 43, r.right - 6, r.bottom - 6);
    if (!showLive) return drawMap(body);
    drawLive(body);
    return false;
}

static void drawAgents(D2D1_RECT_F r) {
    panel(r);
    float w = r.right - r.left;
    text("Agents", r.left + 14, r.top + 10, 120, Bold);
    text(std::to_string(view.agents.size()), r.right - 54, r.top + 11, 40, Mono, Muted, false, true);
    auto area = D2D1::RectF(r.left + 1, r.top + 38, r.right - 1, r.bottom - 6);
    beginScroll(agentScroll, area);
    float y = area.top - agentScroll.y;
    for (auto& a : view.agents) {
        auto row = box(r.left + 8, y, w - 18, 42);
        if (a.id == selectedAgent || (hovered(row) && hovered(area))) fill(row, Raised, 7);
        fill(box(row.left + 6, y + 6, 30, 30), 0x222c3d, 7);
        text(initials(a.name), row.left + 6, y + 14, 30, Mono, roomColors[a.room], false, true);
        text(a.name, row.left + 45, y + 4, w - 150, Bold);
        text(a.working.size() > 1 ? a.status + " · " + std::to_string(a.working.size()) + " sessions" : a.status, row.left + 45, y + 22, w - 150, Small, Muted);
        text(ago(a.time), row.right - 82, y + 13, 64, Small, Muted, false, true);
        dot(row.right - 10, y + 21, 3.5f, stateColor(a.status));
        hit(row, [id = a.id] { pickAgent(id); }, "", &area);
        y += 44;
    }
    endScroll(agentScroll, y + agentScroll.y - area.top);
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
        add(a->status + " · " + localTime(a->time), Small, Muted, 12);
        for (auto* s : a->requests) {
            add(s->name + (s->request.kind == "approval" ? " · Approval requested" : " · Input requested"), Bold, Amber, 3);
            add(s->request.text, Body, Text, 8);
            if (s->codex()) {
                button(s->request.kind == "approval" ? "Review in Codex" : "Respond in Codex", x, y, [copy = *s] { respond(copy); }, true, &area);
                y += 38;
            } else add("Respond in the Claude session " + s->parentSession, Small, Muted, 12);
        }
        add("Current work", Bold, Text, 4);
        if (a->working.empty()) add("No recently active assignment recorded.", Body, Muted, 10);
        for (auto* s : a->working) {
            add(s->label(), Small, Accent, 2);
            add(s->task, Body, Text, 3);
            if (!s->action.empty() && s->action != s->task) add(s->action, Body, Muted, 0);
            y += 10;
        }
        if (!showLive) {
            button(a->working.empty() ? "View latest work" : "View live work", x, y, [] { setLive(true); }, false, &area);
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

static void drawFeed(D2D1_RECT_F r) {
    panel(r);
    float x = r.left + 12, y = r.top + 9;
    auto tab = [&](const char* name, bool tasks) {
        x += button(name, x, y, [tasks] { showTasks = tasks; feedScroll.y = 0; redraw(); }, showTasks == tasks) + 6;
    };
    tab("Activity", false);
    tab("Assignments", true);
    y += 34;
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
    for (auto h = hits.rbegin(); h != hits.rend(); ++h) {
        if (!inside(h->r, mx, my)) continue;
        if (h->tip.empty()) return;
        auto size = measure(h->tip, Small, 320);
        float w = std::min(320.f, size.width) + 22, x = std::clamp(mx + 14, 4.f, std::max(4.f, W - w - 4));
        float y = my + 20 + size.height + 16 > H ? std::max(4.f, my - size.height - 24) : my + 20;
        auto r = box(x, y, w, size.height + 14);
        fill(r, 0x101824, 6);
        outline(r, 0x52677b, 6);
        text(h->tip, x + 10, y + 7, w - 20, Small, Text, true);
        return;
    }
}

#include "management.inl"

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
    if (brush) brush->Release();
    if (target) target->Release();
    brush = nullptr;
    target = nullptr;
}

static void paint() {
    if (!createTarget()) { dropTarget(); return; }
    target->BeginDraw();
    target->SetTransform(D2D1::Matrix3x2F::Identity());
    target->Clear(D2D1::ColorF(Bg));
    hits.clear();
    for (Scroll* s : {&agentScroll, &detailScroll, &feedScroll, &liveScroll, &pageScroll}) s->area = {};  // Only drawn lists scroll.
    float W = target->GetSize().width, H = target->GetSize().height;

    fill(box(0, 0, W, 52), 0x111520);
    fill(box(0, 51, W, 1), Line);
    text("Agent", 16, 13, 80, Title);
    text("Hub", 16 + measure("Agent", Title).width, 13, 60, Title, Accent);
    float tab = 128 + button("Live office", 128, 13, [] { setManagement(false); }, !showManagement) + 6;
    button("Management", tab, 13, [] { setManagement(true); }, showManagement);
    bool starting = !view.fresh && nowMs() - watcherStarted < 60000;
    string state = paused ? "Paused" : view.fresh ? "Live" : starting ? "Starting updates…" : "Disconnected";
    UINT stateInk = paused || starting ? Amber : view.fresh ? Accent : Red;
    string pause = paused ? "Resume updates" : "Pause updates";
    float x = W - 16 - buttonWidth(pause);
    button(pause, x, 13, [] { paused = !paused; if (!paused) tick(); redraw(); });
    x -= buttonWidth("Guide") + 8;
    button("Guide", x, 13, [] { ShellExecuteW(window, L"open", L"https://garrrynedshed.github.io/AgentHub_Viewer/guide/", nullptr, nullptr, SW_SHOWNORMAL); });
    x -= measure(state, Small).width + 16;
    text(state, x, 18, 200, Small, stateInk);
    dot(x - 10, 26, 3.5f, stateInk);

    float y = 64, pad = 14;
    if (!view.waiting.empty()) {
        auto& first = view.waiting[0];
        string s = first.name + " in " + workspaceName(first.workspace) + " is waiting for your response";
        if (view.waiting.size() > 1) s += " · " + std::to_string(view.waiting.size() - 1) + " more waiting";
        auto r = box(pad, y, W - pad*2, 34);
        fill(r, 0x33291c, 8);
        outline(r, 0x7a6038, 8);
        text(s, pad + 14, y + 8, W - 60, Bold, Amber);
        // Each click moves on to the next agent that is waiting.
        hit(r, [] {
            if (view.waiting.empty()) return;
            size_t next = 0;
            for (size_t i = 0; i < view.waiting.size(); ++i)
                if (view.waiting[i].workspace == view.workspace && view.waiting[i].agent == selectedAgent) next = (i + 1) % view.waiting.size();
            Waiting w = view.waiting[next];
            showManagement = false;
            pickFloor(w.workspace, w.agent);
        });
        y += 44;
    }
    float fx = pad;
    for (size_t i = 0; i < view.floors.size() && !showManagement; ++i) {
        auto& f = view.floors[i];
        string detail = !view.fresh ? "Disconnected" : f.active.empty() ? "No recent activity" : std::to_string(f.active.size()) + " active · " + f.active[0];
        float w = std::clamp(std::max(measure(f.name, Bold).width + 24, measure(detail, Small).width) + 28, 150.f, 280.f);
        if (fx + w > W - pad && fx > pad) { fx = pad; y += 54; }
        auto r = box(fx, y, w, 46);
        bool on = f.path == view.workspace;
        fill(r, on || hovered(r) ? Raised : Panel, 8);
        outline(r, on ? Accent : Line, 8);
        text(std::to_string(i + 1) + " · " + f.name, fx + 12, y + 5, w - 20, Bold);
        text(detail, fx + 12, y + 24, w - 20, Small, f.active.empty() ? Muted : Accent);
        string names;
        for (auto& n : f.active) names += "\n" + n;
        hit(r, [path = f.path] { pickFloor(path); }, f.path + names);
        fx += w + 8;
    }
    if (!showManagement) y += 56;

    bool moving = false;
    if (showManagement && !view.floors.empty()) drawManagement(D2D1::RectF(pad, y, W - pad, H - pad));
    else if (!view.floors.empty() && H - y > 120) {
        float side = std::clamp(W * .29f, 290.f, 420.f), lw = W - pad*3 - side, tall = H - y - pad;
        float top = showLive ? tall * .68f : std::min((lw - 12) * 496 / 832 + 49, tall * (tall < 560 ? .55f : .68f)), sx = pad*2 + lw;
        float agentsH = std::min(tall * .45f, 46 + 44.f * view.agents.size());
        moving = drawFloor(box(pad, y, lw, top));
        drawFeed(D2D1::RectF(pad, y + top + 12, pad + lw, H - pad));
        drawAgents(box(sx, y, side, agentsH));
        drawDetails(D2D1::RectF(sx, y + agentsH + 12, W - pad, H - pad));
    } else if (view.floors.empty()) text(problem.empty() ? "Waiting for agents" : problem, 0, H / 2 - 12, W, Title, Muted, false, true);
    drawTip(W, H);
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
            if (a == 1) tick(); else redraw();
            return 0;
        case WM_MOUSEMOVE: {
            mouse = {GET_X_LPARAM(b), GET_Y_LPARAM(b)};
            TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, w, 0};
            TrackMouseEvent(&t);
            redraw();
            return 0;
        }
        case WM_MOUSELEAVE: mouse = {-1, -1}; redraw(); return 0;
        case WM_SETCURSOR:
            if (LOWORD(b) == HTCLIENT) {
                bool link = false;
                POINT p;
                GetCursorPos(&p);
                ScreenToClient(w, &p);
                for (auto& h : hits) link |= h.click && inside(h.r, p.x / scale, p.y / scale);
                SetCursor(LoadCursor(nullptr, link ? IDC_HAND : IDC_ARROW));
                return TRUE;
            }
            break;
        case WM_LBUTTONDOWN:
            for (auto h = hits.rbegin(); h != hits.rend(); ++h)
                if (h->click && inside(h->r, GET_X_LPARAM(b) / scale, GET_Y_LPARAM(b) / scale)) {
                    auto click = h->click;  // The click can repaint and clear the list.
                    click();
                    break;
                }
            return 0;
        case WM_MOUSEWHEEL: {
            POINT p{GET_X_LPARAM(b), GET_Y_LPARAM(b)};
            ScreenToClient(w, &p);
            for (Scroll* s : {&agentScroll, &detailScroll, &feedScroll, &liveScroll, &pageScroll})
                if (inside(s->area, p.x / scale, p.y / scale)) s->y = std::clamp(s->y - GET_WHEEL_DELTA_WPARAM(a) * .6f, 0.f, s->max);
            redraw();
            return 0;
        }
        case WM_KEYDOWN:
            if (a == 'M') setManagement(!showManagement);
            else if (showManagement) {
                float jump = a == VK_DOWN ? 60 : a == VK_UP ? -60 : a == VK_NEXT ? 500 : a == VK_PRIOR ? -500 : 0;
                pageScroll.y = std::clamp(pageScroll.y + jump, 0.f, pageScroll.max);
                if (a >= '1' && a <= '6') showPage(int(a - '1'));
                redraw();
            }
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
    snapshotPath = root + L"\\office-state.js";
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argc == 3 && !lstrcmpW(argv[1], L"--snapshot")) { snapshotPath = argv[2]; ownSnapshot = true; }
    LocalFree(argv);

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
        MessageBoxW(nullptr, L"AgentHub could not start Direct2D.", L"AgentHub", MB_ICONERROR);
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
    window = CreateWindowExW(0, c.lpszClassName, L"AgentHub", WS_OVERLAPPEDWINDOW,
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
