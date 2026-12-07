// The Management tab. Included by main.cpp after the drawing helpers.
static const char* const pages[] = {"Overview", "Assignments", "Requirements", "AI usage", "Agents", "Activity"};
static int page = 0;
static bool allRequirements = false, updatingUsage = false;
static string usageStatus;
static std::set<string> openRows, feedRoles;

static void showPage(int p) { page = p; pageScroll.y = 0; redraw(); }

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

static void drawManagement(D2D1_RECT_F r) {
    float x = r.left;
    for (int i = 0; i < 6; ++i) x += button(pages[i], x, r.top, [i] { showPage(i); }, page == i) + 6;
    string updated = "Updated " + localTime(snapshot.updated);
    float uw = measure(updated, Small).width + 4;
    if (x + uw < r.right) text(updated, r.right - uw, r.top + 5, uw, Small, Muted);

    auto area = D2D1::RectF(r.left, r.top + 38, r.right, r.bottom);
    beginScroll(pageScroll, area);
    x = r.left;
    float w = r.right - r.left - 12, y = area.top + 4 - pageScroll.y;
    auto note = [&](const string& s, UINT c = Muted, float gap = 12) { if (!s.empty()) y += text(s, x, y, w, Body, c, true) + gap; };
    if (page == 0) {
        y = heading("Pending requests", x, y, w);
        if (manage.requests.empty()) note("No pending requests recorded across workspaces.", Muted, 22);
        for (auto& p : manage.requests) {
            const Session& s = p.session;
            float h = measure(s.request.text, Body, w - 28).height;
            auto card = box(x, y, w, h + 76);
            fill(card, 0x33291c, 8);
            outline(card, 0x7a6038, 8);
            text(p.workspace + " · " + s.name + (s.request.kind == "approval" ? " · Approval requested" : " · Input requested"), x + 14, y + 10, w - 28, Bold, Amber);
            text(s.request.text, x + 14, y + 31, w - 28, Body, Text, true);
            if (s.codex()) button(s.request.kind == "approval" ? "Review in Codex" : "Respond in Codex", x + 14, y + h + 40, [s] { respond(s); }, true, &area);
            else text("Respond in the Claude session " + s.parentSession, x + 14, y + h + 44, w - 28, Small, Muted);
            y += h + 88;
        }
        y = heading(manage.primary + " project KPIs", x, y, w);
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
