// R11: the wall TV (task board and idea board) and the Project Management org chart.
// Included into main.cpp before drawFurniture, so it can use the drawing helpers above it.
static bool showBoard = false, showOrg = false;
static int boardTab = 0;  // 0 Project board, 1 Idea board, 2 Promotions
#include "reviews.inl"

// Artwork from design/task-board/art/preview.html, section 5. Each is 64 x 42 (TV) or 58 x 44 (chart) in floor pixels.
static void wallTv(float x, float y) {
    px(x+4, y+6, 62, 36, 0x17212d);
    px(x+27, y+0, 10, 4, 0x232c38);
    px(x+0, y+3, 64, 37, 0x182331);
    px(x+0, y+3, 64, 2, 0x3a4a5e);
    px(x+3, y+6, 58, 29, 0x2b465b);
    px(x+6, y+8, 16, 2, 0xdce6f2);
    px(x+24, y+8, 16, 2, 0xdce6f2);
    px(x+42, y+8, 16, 2, 0xdce6f2);
    px(x+6, y+12, 16, 3, 0xf5a25d);
    px(x+6, y+17, 16, 3, 0x89c9f0);
    px(x+6, y+22, 16, 3, 0xa8dc8a);
    px(x+24, y+12, 16, 3, 0x89c9f0);
    px(x+24, y+17, 16, 3, 0xf5a25d);
    px(x+42, y+12, 16, 3, 0x89c9f0);
    px(x+42, y+17, 16, 3, 0x98a5bb);
    px(x+6, y+27, 52, 1, 0x3d5a70);
    px(x+6, y+29, 6, 4, 0xf2d16b);
    px(x+14, y+29, 6, 4, 0xf2d16b);
    px(x+22, y+29, 6, 4, 0xd2c0ae);
    px(x+57, y+37, 2, 1, 0x79e0c6);
}

static void orgChart(float x, float y) {
    px(x+2, y+7, 58, 37, 0x17212d);
    px(x+27, y+0, 4, 3, 0x232c38);
    px(x+0, y+2, 58, 40, 0x6e5961);
    px(x+0, y+2, 58, 2, 0x8a7076);
    px(x+3, y+5, 52, 34, 0xd2c0ae);
    px(x+25, y+8, 8, 4, 0x344258);
    px(x+28, y+12, 2, 2, 0x6d554f);
    px(x+23, y+14, 12, 4, 0xc7a6fa);
    px(x+28, y+18, 2, 2, 0x6d554f);
    px(x+14, y+20, 30, 1, 0x6d554f);
    px(x+14, y+21, 2, 1, 0x6d554f);
    px(x+42, y+21, 2, 1, 0x6d554f);
    px(x+9, y+22, 12, 4, 0xf2d16b);
    px(x+37, y+22, 12, 4, 0xf2d16b);
    px(x+14, y+26, 2, 3, 0x6d554f);
    px(x+42, y+26, 2, 3, 0x6d554f);
    px(x+9, y+29, 38, 1, 0x6d554f);
    px(x+9, y+30, 2, 1, 0x6d554f);
    px(x+21, y+30, 2, 1, 0x6d554f);
    px(x+33, y+30, 2, 1, 0x6d554f);
    px(x+45, y+30, 2, 1, 0x6d554f);
    px(x+5, y+31, 10, 4, 0xf5a25d);
    px(x+17, y+31, 10, 4, 0x89c9f0);
    px(x+29, y+31, 10, 4, 0xa8dc8a);
    px(x+41, y+31, 10, 4, 0x98a5bb);
    px(x+7, y+36, 2, 1, 0x6d554f);
    px(x+10, y+36, 2, 1, 0x6d554f);
    px(x+19, y+36, 2, 1, 0x6d554f);
    px(x+22, y+36, 2, 1, 0x6d554f);
    px(x+31, y+36, 2, 1, 0x6d554f);
    px(x+43, y+36, 2, 1, 0x6d554f);
    px(x+46, y+36, 2, 1, 0x6d554f);
    px(x+4, y+6, 2, 2, 0xa36247);
    px(x+52, y+6, 2, 2, 0xa36247);
}

static string lowerRole(string s) { for (auto& c : s) c = char(std::tolower((unsigned char)c)); return s; }

static void rankMark(Rank r, float x, float y) {   // one, two or three pips, as in the rank artwork
    const UINT ink = r == Rank::LeadEligible ? 0xf2d16b : r == Rank::Specialist ? 0x89c9f0 : 0xa8dc8a;
    for (int i = 0; i <= int(r); ++i) fill(box(x + i * 7, y, 5, 5), ink, 1);
}

#include "cards.inl"

// The TV's full view, with the Project board and Idea board tabs.
static void drawBoard(D2D1_RECT_F area) {
    panel(area);
    float x = area.left + 16, w = area.right - area.left - 32;
    text("Task board", x, area.top + 14, 200, Title);
    float tx = x + 150;
    tx += button("Project board", tx, area.top + 14, [] { cards::resetColumns(); boardTab = 0; pageScroll.y = 0; redraw(); }, boardTab == 0) + 6;
    tx += button("Idea board", tx, area.top + 14, [] { cards::resetColumns(); boardTab = 1; pageScroll.y = 0; redraw(); }, boardTab == 1) + 6;
    button("Promotions", tx, area.top + 14, [] { cards::resetColumns(); boardTab = 2; pageScroll.y = 0; redraw(); }, boardTab == 2);
    button("Close", area.right - 16 - buttonWidth("Close"), area.top + 14, [] { showBoard = false; redraw(); });
    const auto scrollArea = D2D1::RectF(area.left + 8, area.top + 54, area.right - 8, area.bottom - 8);
    beginScroll(pageScroll, scrollArea);
    float y = scrollArea.top - pageScroll.y + 4;
    y = cards::draw(x, y, w);
    endScroll(pageScroll, y + pageScroll.y - scrollArea.top);
}

// The org chart's full view: levels from the customer down, with app and tool filters and a person card.
static string orgApp, orgTool, orgCard;

static string orgKey(const OrgPerson& p) { return p.workspace + "|" + p.tool + "|" + p.name; }

static void drawOrg(D2D1_RECT_F area) {
    panel(area);
    const float x0 = area.left + 16, w = area.right - area.left - 32;
    text("Org chart", x0, area.top + 14, 200, Title);
    button("Close", area.right - 16 - buttonWidth("Close"), area.top + 14, [] { showOrg = false; orgCard.clear(); redraw(); });
    float fx = x0 + 130;
    fx += button("All apps", fx, area.top + 14, [] { orgApp.clear(); redraw(); }, orgApp.empty()) + 4;
    for (auto& p : snapshot.projects)
        fx += button(workspaceName(p.path), fx, area.top + 14, [path = p.path] { orgApp = path; redraw(); }, orgApp == p.path) + 4;
    fx += 12;
    fx += button("All tools", fx, area.top + 14, [] { orgTool.clear(); redraw(); }, orgTool.empty()) + 4;
    fx += button("Claude Code", fx, area.top + 14, [] { orgTool = "claude"; redraw(); }, orgTool == "claude") + 4;
    button("Codex", fx, area.top + 14, [] { orgTool = "codex"; redraw(); }, orgTool == "codex");

    const OrgChart chart = buildOrgChart(snapshot, nowMs());
    const auto people = filterOrg(chart, orgApp, orgTool);
    const OrgPerson* card = nullptr;
    for (auto* p : people) if (orgKey(*p) == orgCard) card = p;
    const float cardW = card ? std::min(340.f, w * .35f) : 0;
    const auto scrollArea = D2D1::RectF(area.left + 8, area.top + 54, area.right - 8 - (card ? cardW + 12 : 0), area.bottom - 8);
    const float cw = scrollArea.right - scrollArea.left - 16;
    beginScroll(pageScroll, scrollArea);
    float y = scrollArea.top - pageScroll.y + 6;
    auto level = [&](const string& title, const string& detail) {
        const float bw = std::min(cw, std::max(measure(title, Bold).width, measure(detail, Small).width) + 32);
        const auto r = box(x0 + (cw - bw) / 2, y, bw, 46);
        fill(r, Raised, 8); outline(r, Line, 8);
        text(title, r.left, y + 5, bw, Bold, Text, false, true);
        text(detail, r.left, y + 25, bw, Small, Muted, false, true);
        y += 46;
        target->DrawLine({x0 + cw / 2, y}, {x0 + cw / 2, y + 12}, ink(Line));
        y += 12;
    };
    level("Customer", "Owns final acceptance");
    int pm = 0, pmWorking = 0, main = 0;
    for (auto* p : people) if (p->team == Team::ProjectManagement) { ++pm; pmWorking += p->working; }
    const auto at = nowMs();
    for (auto& s : snapshot.sessions)
        if (s.role == "Project lead" && (orgApp.empty() || s.workspace == orgApp) && (orgTool.empty() || (s.provider == "codex" ? "codex" : "claude") == orgTool))
            main += s.active && at - s.time < 120000;
    level("Project Manager and " + string(teamName(Team::MainSessions)),
          std::to_string(pm) + " Project Management role file(s), " + std::to_string(pmWorking) + " working \xC2\xB7 " + std::to_string(main) + " main session(s) working");
    if (chart.leads.empty()) y += text("No open Project Lead appointment.", x0, y, cw, Small, Muted, false, true) + 10;
    for (auto* l : chart.leads) {
        const string dept = l->department.empty() ? teamName(teamFor(l->lead, {})) : l->department;
        y += text("Project Lead \xC2\xB7 " + l->lead + " \xC2\xB7 " + l->initiative + "  \xE2\x86\x92  " + dept, x0, y, cw, Body, Accent, false, true) + 4;
    }
    y += 10;
    const Team departments[] = {Team::DesignStudio, Team::Engineering, Team::StudentOffice, Team::Operations, Team::UnassignedHelpers};
    const int columns = cw > 1000 ? 5 : cw > 600 ? 3 : 1;
    const float colW = (cw - (columns - 1) * 10) / columns;
    float rowTop = y, rowBottom = y;
    for (int d = 0; d < 5; ++d) {
        if (d % columns == 0 && d) { rowTop = rowBottom + 14; }
        const float cx = x0 + (d % columns) * (colW + 10);
        float cy = rowTop;
        int heads = 0, working = 0;
        for (auto* p : people) if (p->team == departments[d]) { ++heads; working += p->working; }
        fill(box(cx, cy, colW, 30), Raised, 6);
        text(string(teamName(departments[d])) + " \xC2\xB7 " + std::to_string(heads) + " (" + std::to_string(working) + " working)", cx + 8, cy + 7, colW - 16, Bold);
        cy += 36;
        for (auto* p : people) {
            if (p->team != departments[d]) continue;
            const auto r = box(cx, cy, colW, 40);
            const bool on = orgKey(*p) == orgCard;
            fill(r, on ? 0x203332 : hovered(r) ? 0x263248 : Panel, 6); outline(r, on ? Accent : Line, 6);
            text(p->name + " \xC2\xB7 " + toolLabel(p->tool), cx + 8, cy + 3, colW - 16, Body);
            rankMark(p->rank, cx + 8, cy + 26);
            text(string(rankName(p->rank)) + " \xC2\xB7 " + std::to_string(p->working) + " working \xC2\xB7 " + workspaceName(p->workspace), cx + 32, cy + 21, colW - 40, Small, Muted);
            hit(r, [person = *p, key = orgKey(*p)] {
                if (person.working > 0) {
                    const string agent = lowerRole(person.file.empty() && !person.history.empty() ? person.name : person.role);   // A promoted agent with no file.
                    showOrg = false; orgCard.clear();
                    pickFloor(person.workspace, agent);
                } else { orgCard = key; redraw(); }
            }, p->working > 0 ? "Open on its floor" : "Show details", &scrollArea);
            cy += 46;
        }
        if (!heads) cy += text("Nobody here.", cx + 8, cy, colW - 16, Small, Muted) + 6;
        rowBottom = std::max(rowBottom, cy);
    }
    y = rowBottom + 10;
    endScroll(pageScroll, y + pageScroll.y - scrollArea.top);

    if (card) {
        const auto r = D2D1::RectF(area.right - 8 - cardW, area.top + 54, area.right - 8, area.bottom - 8);
        fill(r, Raised, 8); outline(r, Line, 8);
        float cy = r.top + 12, cx = r.left + 14, ww = cardW - 28;
        cy += text(card->name, cx, cy, ww, Title) + 6;
        auto row = [&](const string& label, const string& value) { if (!value.empty()) cy += text(label + ": " + value, cx, cy, ww, Small, Text, true) + 4; };
        row("Role", card->role);
        row("Tool", toolLabel(card->tool));
        row("Rank", rankName(card->rank));
        row("Team", teamName(card->team));
        row("App", workspaceName(card->workspace));
        row("Agent file", card->file);
        row("Working now", std::to_string(card->working));
        cy += 6;
        cy += text("Promotion history", cx, cy, ww, Bold) + 4;
        if (card->history.empty()) cy += text("No promotions recorded.", cx, cy, ww, Small, Muted) + 4;
        for (auto* h : card->history)
            cy += text(boardDay(h->date) + " \xC2\xB7 " + h->from + " \xE2\x86\x92 " + h->to + (h->idea.empty() ? "" : " \xC2\xB7 idea " + h->idea), cx, cy, ww, Small, Text, true) + 4;
        button("Close details", cx, r.bottom - 38, [] { orgCard.clear(); redraw(); });
    }
}
