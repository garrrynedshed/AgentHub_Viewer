// The Management tab. Included by main.cpp after the drawing helpers.
static const char* const pages[] = {"Overview", "Assignments", "Requirements", "AI usage", "Agents", "Activity", "Agent stats"};
static int page = 0;
static bool allRequirements = false, updatingUsage = false;
static string usageStatus;
static std::set<string> openRows, feedRoles;
static StatsWindow statsWindow = StatsWindow::Today;
static StatsPage stats;
static vector<LogLine> statsLog;
static FILETIME logWrite{};
static float statsLeap = 0;  // Page Down on Agent stats: as far as possible without skipping a row.

static void rebuildStats() {
    if (!showManagement || page != 6) return;
    FILETIME t = logWrite;
    string log;
    if (!readChanged(std::filesystem::path(snapshotPath).replace_filename(L"activity-log.local.txt").wstring(), t, log)) {
        if (GetLastError() == ERROR_FILE_NOT_FOUND) { statsLog.clear(); logWrite = {}; }
    } else if (CompareFileTime(&t, &logWrite) != 0) { statsLog = readLog(log); logWrite = t; }
    stats = statsPage(snapshot, statsLog, statsWindow, ownSnapshot ? snapshot.updated : nowMs(), paused,
                      nullptr, nowMs() - watcherStarted < 60000);
    redraw();
}
#include "delivery.inl"
static void showPage(int p) { records::opened = false; page = p; pageScroll.y = 0; rebuildStats(); redraw(); }
static void showWindow(StatsWindow w) { statsWindow = w; rebuildStats(); }
// R15: the banner, its Open list and W all open the Waiting on you list at the top of Overview.
static void openWaitList() {
    if (!finishStudioEdit()) return;
    records::opened = false;
    showBoard = showOrg = false;
    page = 0;
    pageScroll.y = 0;
    leaveStudio(true);
}

// ---------- Token update, through the Hub's local service ----------
static bool callService(const wchar_t* verb, const wchar_t* path, const wchar_t* headers, DWORD& status, string& body) {
    bool ok = false;
    HINTERNET session = WinHttpOpen(L"AgentHub", WINHTTP_ACCESS_TYPE_NO_PROXY, nullptr, nullptr, 0);
    HINTERNET host = session ? WinHttpConnect(session, L"127.0.0.1", 46831, 0) : nullptr;
    HINTERNET request = host ? WinHttpOpenRequest(host, verb, path, nullptr, nullptr, nullptr, 0) : nullptr;
    if (request) {
        WinHttpSetTimeouts(request, 1000, 1000, 5000, 6 * 60 * 1000);  // Collection may take five minutes.
        DWORD size = sizeof status;
        ok = WinHttpSendRequest(request, headers, DWORD(-1), nullptr, 0, 0, 0) && WinHttpReceiveResponse(request, nullptr) &&
            WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &size, nullptr);
        char part[4096];
        DWORD got = 0;
        while (ok && WinHttpReadData(request, part, sizeof part, &got) && got) if (body.size() < 4096) body.append(part, got);
    }
    for (HINTERNET h : {request, host, session}) if (h) WinHttpCloseHandle(h);
    return ok;
}
static DWORD WINAPI collectUsage(void*) {
    DWORD status = 0;
    string body;
    bool up = callService(L"GET", L"/api/workspace", L"", status, body);
    if (!up) {
        ShellExecuteW(nullptr, L"open", (root + L"\\workspace\\host\\HubWorkspace.exe").c_str(), nullptr, root.c_str(), SW_HIDE);
        for (int i = 0; i < 30 && !up; ++i) { Sleep(200); up = callService(L"GET", L"/api/workspace", L"", status, body); }
    }
    body.clear();
    string result = "Update unsuccessful. The Hub's local service did not start.";
    if (up) {
        if (!callService(L"POST", L"/api/tokens", L"Origin: http://127.0.0.1:46831\r\nX-Hub-Action: tokens\r\n", status, body)) result = "Update unsuccessful. The Hub's local service did not respond.";
        else result = status == 200 ? "Token usage updated." : "Update unsuccessful. " + body.substr(0, 300);
    }
    PostMessageW(window, WM_APP, 0, reinterpret_cast<LPARAM>(new string(result)));
    return 0;
}
static void updateUsage() {
    if (updatingUsage) return;
    HANDLE thread = CreateThread(nullptr, 0, collectUsage, nullptr, 0, nullptr);
    if (!thread) return;
    CloseHandle(thread);
    updatingUsage = true;
    usageStatus = "Collecting local token usage…";
    redraw();
}

// ---------- Drawing ----------
static float heading(const string& s, float x, float y, float w) { return y + text(s, x, y, w, Bold) + 8; }

// Draws a table and returns the y below it. Rows with extra text open on click.
static float drawTable(Table& t, float x, float y, float w, const std::function<bool(const Row&)>& keep = nullptr, int limit = 1 << 30) {
    const D2D1_RECT_F area = pageScroll.area;
    float sum = 0;
    for (float f : t.weights) sum += f;
    auto columns = [&](auto use) {
        float cx = x + 12;
        for (size_t i = 0; i < t.weights.size(); ++i) {
            float cw = (w - 12) * t.weights[i] / sum;
            use(i, cx, cw - 14);
            cx += cw;
        }
    };
    fill(box(x, y, w, 28), 0x1a2130);
    columns([&](size_t i, float cx, float cw) { text(t.head[i], cx, y + 6, cw, Small, Muted); });
    y += 28;
    int shown = 0;
    for (auto& r : t.rows) {
        if (shown == limit) break;
        if (keep && !keep(r)) continue;
        ++shown;
        const bool can = !r.extra.empty(), open = can && openRows.count(r.key);
        const float indent = can ? 16 : 0;
        if (r.width != w) {
            r.width = w;
            r.height = 0;
            r.opened = can ? measure(r.extra, Body, w - 56).height + 14 : 0;
            columns([&](size_t i, float, float cw) { if (i < r.cells.size()) r.height = std::max(r.height, measure(r.cells[i], Body, i ? cw : cw - indent).height + 15); });
        }
        const float full = r.height + (open ? r.opened : 0);
        if (y + full >= area.top && y <= area.bottom) {
            auto line = box(x, y, w, r.height);
            fill(box(x, y, w, full), Panel);
            if (can && hovered(line) && hovered(area)) fill(line, Raised);
            if (can) text(open ? "▾" : "▸", x + 10, y + 7, 14, Body, Muted);
            columns([&](size_t i, float cx, float cw) {
                if (i >= r.cells.size()) return;
                if (!i) { cx += indent; cw -= indent; }
                text(r.cells[i], cx, y + 7, cw, Body, i ? 0xc8d2e2 : Text, true);
                if (int(i) != t.bar || r.whole <= 0) return;
                float bx = cx + 62, bw = cw - 62;
                fill(box(bx, y + 12, std::max(4.f, bw * r.whole), 8), 0x38465c, 4);
                if (r.part > 0) fill(box(bx, y + 12, std::max(4.f, bw * r.part), 8), Accent, 4);
            });
            if (open) text(r.extra, x + 28, y + r.height, w - 56, Body, Muted, true);
            fill(box(x, y + full - 1, w, 1), Line);
            if (can) hit(line, [key = r.key] { if (!openRows.erase(key)) openRows.insert(key); redraw(); }, "", &area);
        }
        finder::land(r.key, box(x, y, w, full), open ? &r : nullptr, box(x + 28, y + r.height, w - 56, 0));
        y += full;
    }
    if (!shown) {
        fill(box(x, y, w, 34), Panel);
        text(t.empty, x + 12, y + 8, w - 24, Body, Muted);
        y += 34;
    }
    return y + 24;
}

static float drawMetrics(float x, float y, float w) {
    const int n = int(manage.metrics.size()), across = w > 1000 ? n : 3;
    const float gap = 10, cw = (w - gap * (across - 1)) / across;
    float tall = 0;
    for (auto& m : manage.metrics) tall = std::max(tall, measure(m.detail, Small, cw - 28).height + 98);
    for (int i = 0; i < n; ++i) {
        auto& m = manage.metrics[i];
        float cx = x + i % across * (cw + gap), cy = y + i / across * (tall + gap);
        panel(box(cx, cy, cw, tall));
        text(m.title, cx + 14, cy + 12, cw - 28, Small, Muted);
        text(m.value, cx + 14, cy + 30, cw - 28, Big);
        if (m.part >= 0) {
            fill(box(cx + 14, cy + 72, cw - 28, 6), 0x38465c, 3);
            if (m.part > 0) fill(box(cx + 14, cy + 72, std::max(6.f, (cw - 28) * std::min(1.f, m.part)), 6), Accent, 3);
        }
        text(m.detail, cx + 14, cy + 86, cw - 28, Small, Muted, true);
    }
    return y + ((n + across - 1) / across) * (tall + gap) + 14;
}

// Busy, waiting, blocked or unknown time. Each has its own pattern, so color isn't needed to tell them apart.
static void drawState(int state, D2D1_RECT_F r) {
    const float h = r.bottom - r.top, middle = (r.top + r.bottom) / 2;
    if (state == 0) fill(r, Accent);
    else if (state == 1) target->DrawRectangle(D2D1::RectF(r.left + .75f, r.top + .75f, r.right - .75f, r.bottom - .75f), ink(Quiet), 1.5f);
    else if (state == 2) {
        fill(r, 0x3a2d19);
        target->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        for (float x = r.left - h; x < r.right; x += 8.5f) target->DrawLine({x, r.bottom}, {x + h, r.top}, ink(Amber), 3);
        target->PopAxisAlignedClip();
        outline(r, Amber, 0);
    } else for (float x = r.left + std::min(3.5f, (r.right - r.left) / 2); x + 1.2f <= r.right; x += 7) dot(x, middle, 1.2f, Muted);
}
static void drawShare(const StatsRow& row, float x, float y, float w) {
    int order[] = {0, 1, 2, 3};
    std::sort(order, order + 4, [&](int a, int b) { return row.spent[a] < row.spent[b]; });
    // Each part is at least 4 px and ends in a 1 px gap. Smallest first, so the rest share what is left.
    float width[4]{}, room = w + 1;
    int64_t rest = row.to - row.from;
    for (int i : order) if (row.spent[i] > 0) {
        width[i] = std::max(5.f, float(double(room) * row.spent[i] / rest));
        room -= width[i];
        rest -= row.spent[i];
    }
    for (int i = 0; i < 4; ++i) if (width[i] > 0) { drawState(i, box(x, y, width[i] - 1, 13)); x += width[i]; }
}

static void drawStats(D2D1_RECT_F r) {
    const float x = r.left, w = r.right - r.left - 12;
    float y = r.top, bx = x;
    auto choice = [&](const string& label, StatsWindow window) { bx += button(label, bx, y, [window] { showWindow(window); }, statsWindow == window) + 6; };
    choice("Today", StatsWindow::Today);
    choice("Previous session", StatsWindow::Previous);
    text(stats.caption, bx + 6, y + 5, r.right - bx - 6, Small, Muted);
    y += 34;
    if (IDWriteTextLayout* l = layout(statsDefinitions, Small, w, true)) {
        const wstring t = wide(statsDefinitions);
        for (const wchar_t* name : {L"Busy:", L"Waiting:", L"Blocked:", L"Unknown:"}) l->SetFontWeight(DWRITE_FONT_WEIGHT_SEMI_BOLD, {UINT32(t.find(name)), UINT32(lstrlenW(name))});
        DWRITE_TEXT_METRICS m{};
        l->GetMetrics(&m);
        target->DrawTextLayout({x, y}, l, ink(Muted));
        l->Release();
        y += m.height + 8;
    }
    for (auto& n : stats.notices) y += text(n, x, y, w, Body, Amber, true);
    if (!stats.notices.empty()) y += 8;

    static const char* const heads[] = {"Agent", "Share of time", "Busy", "Waiting", "Blocked", "Unknown", "Handled"};
    static const float ends[] = {.23f, .49f, .59f, .69f, .79f, .89f, 1};
    auto columns = [&](auto use) { for (int i = 0; i < 7; ++i) { const float left = i ? x + w * ends[i - 1] + 7 : x + 12; use(i, left, x + w * ends[i] - 7 - left); } };
    fill(box(x, y, w, 28), 0x1a2130);
    columns([&](int i, float cx, float cw) {
        const bool state = i >= 2 && i <= 5;
        if (state) { drawState(i - 2, box(cx, y + 9, 14, 10)); cx += 19; cw -= 12; }
        text(heads[i], cx, y + 6, cw, Small, Muted);
    });
    y += 28;

    const float foot = stats.footnote.empty() ? 0 : measure(stats.footnote, Small, w).height + 8;
    const auto area = D2D1::RectF(x, y, r.right, r.bottom - foot);
    text(stats.footnote, x, area.bottom + 8, w, Small, Muted, true);
    beginScroll(pageScroll, area);
    y -= pageScroll.y;
    float tallest = 0;
    for (auto& row : stats.rows) {
        const bool bar = row.to > row.from;
        auto cell = [&](int i) -> StatsCell {
            return i == 0 ? StatsCell{row.agent, row.app + " · " + row.tool} : i == 1 ? bar ? StatsCell{"", row.when} : StatsCell{row.when, ""}
                : i == 6 ? StatsCell{row.handled, ""} : row.cells[i - 2];
        };
        float h = 0;
        columns([&](int i, float, float cw) {
            const StatsCell c = cell(i);
            h = std::max(h, measure(c.share, Body, cw).height + (c.time.empty() ? 0 : measure(c.time, Small, cw).height) + 15);
        });
        tallest = std::max(tallest, h);
        if (y + h >= area.top && y <= area.bottom) {
            fill(box(x, y, w, h), Panel);
            columns([&](int i, float cx, float cw) {
                const StatsCell c = cell(i);
                const bool quiet = i == 1 || (i == 6 ? !std::isdigit((unsigned char)row.handled[0]) : i > 1 && !row.spent[i - 2]);
                if (i == 1 && bar) drawShare(row, cx, y + 9, cw);
                const float below = y + 7 + text(c.share, cx, y + 7, cw, Body, quiet ? Muted : Text, true);
                if (!c.time.empty()) text(c.time, cx, below, cw, Small, Muted, true);
            });
            fill(box(x, y + h - 1, w, 1), Line);
        }
        y += h;
    }
    if (stats.rows.empty()) {
        fill(box(x, y, w, 34), Panel);
        text(stats.empty, x + 12, y + 8, w - 24, Body, Muted);
        y += 34;
    }
    statsLeap = std::max(60.f, area.bottom - area.top - tallest);
    endScroll(pageScroll, y + pageScroll.y - area.top);
}

// R15: one table per group, in the list's order: What · App · Waiting since · Where to answer.
static float drawWaiting(float x, float y, float w, const D2D1_RECT_F& area) {
    bool ambiguous=false;
    const WaitRow* anchor = records::restoring ? records::match(ambiguous) : nullptr;
    records::restoring=false;
    static const float ends[] = {.46f, .58f, .72f, 1};
    auto column = [&](int i) { const float left = i ? x + w * ends[i - 1] + 7 : x + 12; return std::pair{left, x + w * ends[i] - 7 - left}; };
    const auto [wx, ww] = column(0);
    const auto [ax, aw] = column(1);
    const auto [sx, sw] = column(2);
    const auto [qx, qw] = column(3);
    int group = -1;
    for (auto& r : waits.rows) {
        if (int(r.group) != group) {
            group = int(r.group);
            y += 6 + text(waitHeading(r.group, waits.count[group]), x, y + 6, w, Bold, Text, true) + 6;
            fill(box(x, y, w, 28), 0x1a2130);
            const char* const heads[] = {"What", "App", "Waiting since", "Where to answer"};
            for (int i = 0; i < 4; ++i) text(heads[i], column(i).first, y + 6, column(i).second, Small, Muted);
            y += 28;
        }
        if (&r==anchor) {
            float offset=std::max(0.f,pageScroll.y+y-area.top-records::rowOffset);
            if (std::abs(offset-pageScroll.y)>.5f) {
                pageScroll.y=offset;
                redraw();
            }
        }
        const string label = r.kind + " · " + r.detail;
        const bool codex = r.session.codex(), floor = !r.session.id.empty(), idea = r.group == WaitGroup::Idea;
        const string where = codex ? "" : r.where;   // Codex questions answer through their button.
        const float whatH = measure(r.what, Body, ww).height + 4 + measure(label, Small, ww).height;
        const bool delivery = r.group == WaitGroup::Delivery;
        const float whereH = (where.empty() ? 0 : measure(where, Small, qw).height + 6) + (codex || idea || delivery ? 32 : 0) + (floor ? 32 : 0);
        const float appH = measure(r.app, Body, aw).height, sinceH = measure(r.since, Body, sw).height + measure(r.age, Small, sw).height;
        const float h = std::max({whatH, whereH, appH, sinceH, 36.f}) + 16;   // Every column can wrap.
        if (y + h >= area.top && y <= area.bottom) {
            fill(box(x, y, w, h), Panel);
            const float top = y + 8;
            text(label, wx, top + 4 + text(r.what, wx, top, ww, Body, Text, true), ww, Small, Muted, true);
            text(r.app, ax, top, aw, Body, 0xc8d2e2, true);
            text(r.age, sx, top + text(r.since, sx, top, sw, Body, r.start ? 0xc8d2e2 : Amber, true), sw, Small, Muted, true);
            float qy = top;
            if (codex) { button(r.where, qx, qy, [s = r.session] { respond(s); }, true, &area); qy += 32; }
            if (idea) { button("Open idea board", qx, qy, [] { showBoard = true; showOrg = false; boardTab = 1; pageScroll.y = 0; rebuild(); }, false, &area); qy += 32; }
            if (delivery) { button("Read the records ›", qx, qy, [r,offset=y-area.top] { records::open(r,offset); }, false, &area); qy += 32; }
            if (!where.empty()) qy += text(where, qx, qy, qw, Small, 0xc8d2e2, true) + 6;
            if (floor) button("Show on floor ›", qx, qy, [path = r.session.workspace, agent = r.agent] { showManagement = false; pickFloor(path, agent); }, false, &area);
            fill(box(x, y + h - 1, w, 1), Line);
        }
        y += h;
    }
    return y + 24;
}

static void drawManagement(D2D1_RECT_F r) {
    float x = r.left;
    for (int i = 0; i < 7; ++i) x += button(pages[i], x, r.top, [i] { showPage(i); }, page == i) + 6;
    string updated = "Updated " + localTime(snapshot.updated);
    float uw = measure(updated, Small).width + 4;
    if (x + uw < r.right) text(updated, r.right - uw, r.top + 5, uw, Small, Muted);
    if (page == 6) { drawStats(D2D1::RectF(r.left, r.top + 40, r.right, r.bottom)); return; }

    auto area = D2D1::RectF(r.left, r.top + 38, r.right, r.bottom);
    if (page == 0 && records::opened) { records::draw(area); return; }
    beginScroll(pageScroll, area);
    x = r.left;
    float w = r.right - r.left - 12, y = area.top + 4 - pageScroll.y;
    auto note = [&](const string& s, UINT c = Muted, float gap = 12) { if (!s.empty()) y += text(s, x, y, w, Body, c, true) + gap; };
    if (page == 0) {
        y = heading("Waiting on you", x, y, w);
        note(waitChecked(waits), Muted, 10);
        note(waitIncomplete(waits), Amber, 10);
        if (paused || !view.fresh)
            note(string(paused ? "Updates paused." : "Disconnected.") + " This list stops at " + (paused ? montrealClock(waits.checked) : waitAsOf(waits, nowMs())) + " and may have changed since.", Red, 10);
        for (auto& u : waits.unreadable) {
            const float h = measure(u, Body, w - 28).height + 20;
            fill(box(x, y, w, h), 0x3a1f24, 8);
            outline(box(x, y, w, h), Red, 8);
            text(u, x + 14, y + 10, w - 28, Body, Text, true);
            y += h + 10;
        }
        if (waits.rows.empty()) note(waitEmpty(waits), Muted, 22);
        else y = drawWaiting(x, y, w, area);
        y += text(manage.primary + " project numbers · other apps' records are not counted", x, y, w, Bold, Text, true) + 8;
        y = drawMetrics(x, y, w);
        y = heading("All workspaces", x, y, w);
        y = drawTable(manage.workspaces, x, y, w);
        y = heading("GitHub status", x, y, w);
        note("Checks local branches against their last fetched reference every minute.", Muted, 8);
        y = drawTable(manage.git, x, y, w);
    } else if (page == 1) {
        y = heading(manage.completion, x, y, w);
        fill(box(x, y, w, 8), 0x38465c, 4);
        if (manage.completed > 0) fill(box(x, y, std::max(8.f, w * manage.completed), 8), Accent, 4);
        y += 18;
        note(manage.ledgerNote, Muted, 20);
        y = heading("Completed assignments by agent", x, y, w);
        y = drawTable(manage.agents, x, y, w);
        y = heading("Assignments across workspaces", x, y, w);
        y = drawTable(manage.groups, x, y, w);
    } else if (page == 2) {
        float bx = x + button("Unmet must-haves", x, y, [] { allRequirements = false; pageScroll.y = 0; redraw(); }, !allRequirements, &area) + 6;
        button("All requirements", bx, y, [] { allRequirements = true; pageScroll.y = 0; redraw(); }, allRequirements, &area);
        y += 38;
        note(manage.scopeSummary);
        y = drawTable(allRequirements ? manage.requirements : manage.unmet, x, y, w);
    } else if (page == 3) {
        text("Total recorded AI tokens", x, y, w, Small, Muted);
        y += 18;
        y += text(manage.tokenTotal, x, y, w, Big) + 8;
        if (!ownSnapshot) {
            float bw = button(updatingUsage ? "Updating…" : "Update token usage", x, y, updateUsage, false, &area);
            text(usageStatus, x + bw + 12, y + 5, w - bw - 12, Small, Muted);
            y += 40;
        }
        note(manage.issues, Amber);
        y = drawTable(manage.usage, x, y, w);
        note(manage.tokenCoverage);
        note(manage.taskScope);
    } else if (page == 4) {
        y = heading("Agent directory", x, y, w);
        y = drawTable(manage.directory, x, y, w);
        y = heading("Agent task summaries", x, y, w);
        y = drawTable(manage.summaries, x, y, w);
    } else {
        y = heading("Deliveries", x, y, w);
        y = drawTable(manage.deliveries, x, y, w);
        y = heading("Recent activity", x, y, w);
        float bx = x;
        auto chip = [&](const string& id, const string& name) {
            if (bx + buttonWidth(name) > x + w && bx > x) { bx = x; y += 31; }
            bx += button(name, bx, y, [id] {
                if (id.empty()) feedRoles.clear(); else if (!feedRoles.erase(id)) feedRoles.insert(id);
                redraw();
            }, id.empty() ? feedRoles.empty() : feedRoles.count(id) > 0, &area) + 6;
        };
        chip("", "All agents");
        for (auto& [id, name] : manage.roles) chip(id, name);
        y += 36;
        y = drawTable(manage.activity, x, y, w, [](const Row& r) {
            return feedRoles.empty() || std::any_of(r.tags.begin(), r.tags.end(), [](auto& t) { return feedRoles.count(t) > 0; });
        }, 30);
    }
    endScroll(pageScroll, y + pageScroll.y - area.top);
}
