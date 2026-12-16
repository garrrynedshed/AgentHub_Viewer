// R29: an agent's computer, over the whole page under the banner. Included by main.cpp after drawLive.
// What to show: demo_selection.hpp. Its picture: demo_picture.hpp. Its words: demo_monitor.hpp.
namespace computer {
static string agent, app;           // Whose monitor, bound by app and agent ID across rebuilds.
static demo::Selection shown;       // Chosen at open and at each new snapshot, never per frame.
static demo::PictureReader reader;  // One for the viewer's lifetime, as demo_picture.hpp asks.
static std::optional<demo::DecodedPicture> picture;
static ID2D1Bitmap* bitmap = nullptr;
struct Asked {
    string task, page;
    int64_t pageTime = -1, pictureTime = -1;
    UINT w = 0, h = 0;
    bool operator==(const Asked&) const = default;
};
static Asked asked;                 // The picture last asked for.
static UINT wantW = 0, wantH = 0;   // The picture area at the last paint, in pixels.
static bool retry = false;          // The reader was still draining. Ask again on the next poll.
static string refused;
static Scroll scroll, details;      // The screen's words and steps, and the text beside or below it.
static string followed, question;   // The session shown and what it asks. A new one starts at the top.
static float stepsFrom = 0, stepsWere = 0;  // Where the steps began in the scrolled screen at the last paint, and their height.
static DWORD launched = 0;          // When Open demo last launched, so a double-click launches once.
static D2D1_RECT_F openAt{};        // Where Open demo was drawn, for the tick tests.

static void dropBitmap() { if (bitmap) bitmap->Release(); bitmap = nullptr; }
static void dropPicture() { reader.clear(); picture.reset(); dropBitmap(); asked = {}; retry = false; }
static void pollSoon() { if (window) SetTimer(window, 3, 50, nullptr); }

static const Agent* owner() {
    if (!showing || view.workspace != app) return nullptr;
    for (auto& a : view.agents) if (a.id == agent) return &a;
    return nullptr;
}

// Asks for the picture when the page, its picture or the size changed. Never on every paint.
static void askPicture() {
    if (shown.kind != demo::Kind::Page || !wantW || !wantH) {
        if (asked != Asked{}) dropPicture();
        return;
    }
    const auto checked = demo::pictureAtUse(view, shown);
    const Asked next{shown.taskId, shown.pageRecord, demo::unixMs(checked.pageChanged),
                     checked.source ? demo::unixMs(checked.source.changed) : -1, wantW, wantH};
    if (!retry && next == asked) return;
    if (Asked was = asked; was.w = next.w, was.h = next.h, was != next) {  // Only resized: the picture shown stays until the new one is ready.
        picture.reset();
        dropBitmap();
    }
    asked = next;
    retry = false;
    if (checked.state == demo::PictureState::PageUnavailable) { reader.clear(); return; }  // The next snapshot finds it gone.
    if (!checked.source) { reader.clear(); picture.emplace().state = demo::PictureStatus::Missing; return; }
    retry = !reader.start(checked.source.get(), checked.pageChanged, wantW, wantH);
    pollSoon();
}

static void poll() {
    if (retry && showing && !reader.pending()) askPicture();
    if (auto got = reader.poll()) {
        if (showing) { picture = std::move(got); dropBitmap(); redraw(); }
    }
    if (!reader.pending() && !retry && window) KillTimer(window, 3);
}

static void close() {
    if (!showing) return;
    showing = false;
    dropPicture();
    if (reader.pending()) pollSoon();  // Polled until the old worker drains.
    shown = {};
    refused.clear();
    scroll = details = {};
    followLive();  // Back to the session Live work shows.
    redraw();
}

// The session whose work, latest step and steps are shown: one waiting for the customer first.
static const Session* session() {
    const Agent* a = owner();
    return !a ? nullptr : !a->requests.empty() ? a->requests[0] : liveSession();
}

// At open and with each new snapshot. The monitor follows its agent's records.
static void refresh() {
    if (!showing) return;
    const Agent* a = owner();
    if (!a || !demo::hasComputer(*a)) { close(); return; }
    auto next = demo::selectDemo(view, agent, snapshot.updated, paused, !problem.empty());
    if (next.taskId != shown.taskId || next.pageRecord != shown.pageRecord || (!refused.empty() && demo::pageAtUse(view, next))) refused.clear();
    shown = std::move(next);
    const Session* s = session();
    const string id = s ? s->id : "", asks = s ? s->request.text : "";
    if (id != followed) scroll.y = 0;
    if (id != followed || asks != question) details.y = 0;
    followed = id;
    question = asks;
    askPicture();
}

static void open(const string& id) {
    const auto found = std::find_if(view.agents.begin(), view.agents.end(), [&](const Agent& a) { return a.id == id; });
    if (found == view.agents.end() || !demo::hasComputer(*found) || showManagement || showStudio || showBoard || showOrg ||
        placingOffices || draggingRoom || draggedSlot >= 0 || boxStart >= 0) return;
    pickAgent(id);  // After closing, the same agent is still selected.
    if (showing && agent == id && app == view.workspace) return;
    dropPicture();
    shown = {};
    refused.clear();
    scroll = details = {};
    agent = id;
    app = view.workspace;
    showing = true;
    tipScroll.area = {};
    followLive();
    refresh();
    redraw();
}

// One click or one Enter press: recheck the page now, and launch it at most once.
static void openDemo() {
    if (!showing || shown.kind != demo::Kind::Page) return;  // Enter does nothing without a page.
    const DWORD now = DWORD(GetMessageTime());  // When it was clicked, not handled: a slow shell can hold up the second click.
    if (launched && now - launched < GetDoubleClickTime()) return;  // The second half of a double-click.
    const auto file = selectedAgent == shown.agentId ? demo::pageAtUse(view, shown) : demo::LocalFile{};
    if (!file) { refused = demo::notOpened; redraw(); return; }
    refused.clear();
    launched = now ? now : 1;
    // Only the resolved, rechecked path, while its checked handle is still open. Never the label.
    ShellExecuteW(window, L"open", file.path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    redraw();
}

// The keys move the screen and the details together. Each stops at its own end.
static void scrollBy(WPARAM key) {
    for (Scroll* s : {&scroll, &details}) {
        if (s->area.bottom <= s->area.top) continue;  // A picture does not scroll.
        const float page = std::max(20.f, s->area.bottom - s->area.top - 24);
        const float by = key == VK_DOWN ? 60 : key == VK_UP ? -60 : key == VK_NEXT ? page : key == VK_PRIOR ? -page : 0;
        s->y = std::clamp(s->y + by, 0.f, s->max);
    }
    redraw();
}

static string titled(string s) {
    bool start = true;
    for (auto& c : s) {
        const auto u = (unsigned char)c;
        if (std::isalpha(u)) { c = char(start ? std::toupper(u) : std::tolower(u)); start = false; }
        else start = c == ' ';
    }
    return s;
}

// Empty at its own desk, else where it is instead ("standing in Engineering"). On its way, where it is going:
// agents walk only while the floor is drawn, so "walking" would stay until the monitor closes.
static string whereNow(const Agent& a) {
    const auto& seat = seatOf(a);
    const auto desks = office::deskTargets(officeLayout(), view.agents, seats[view.workspace], markers);
    if (std::any_of(desks.begin(), desks.end(), [&](auto& d) { return d.seat.room == seat.room && d.seat.index == seat.index; })) return "";
    const auto type = officeLayout().roomType(seat.room);
    if (type == office::RoomType::Lounge) return "in the lounge";
    if (seat.room == office::meetingRoom || type == office::RoomType::MeetingRoom) return "at the meeting table";
    if (type == office::RoomType::Workshop) return "in the workshop";
    return "standing in " + titled(roomName(seat.room));
}

// In place of steps: the log has none, or Live work's reason that it could not be read.
static string stepsNote() { return live.problem.empty() ? demo::noSteps : live.problem; }

// Working on and Latest step. Draws only when `draw`. Returns the height.
static float workSection(float x, float y, float w, bool draw) {
    const float top = y;
    auto put = [&](const string& s, Font f, UINT c, float gap) {
        if (s.empty()) return;
        y += (draw ? text(s, x, y, w, f, c, true) : measure(s, f, w).height) + gap;
    };
    const Session* s = session();
    put(shown.busy ? "Working on" : "Last worked on", Bold, Text, 3);
    put(s ? s->task : "", Body, Text, 0);
    y += 12;
    const bool asking = s && !s->request.text.empty();
    put(asking ? "Waiting for your answer" : "Latest step", Bold, asking ? Amber : Text, 3);
    put(asking ? s->request.text : s && !s->action.empty() ? s->action : stepsNote(), Body, Text, 2);
    put(s ? localTime(s->time) : "", Small, Muted, 0);
    return y - top;
}

// The same, scrolling inside the space it is given, so a long question is never cut off.
static void drawWork(float x, float y, float w, float bottom) {
    beginScroll(details, D2D1::RectF(x - 2, y, x + w + 14, bottom));
    endScroll(details, workSection(x, y - details.y, w, true));
}

// The task the demo was made for, its kind and date, and Open demo.
static float demoSection(float x, float y, float w, bool draw) {
    if (shown.kind != demo::Kind::Page && shown.kind != demo::Kind::TestProgram) return 0;
    const float top = y;
    auto put = [&](const string& s, Font f, UINT c, float gap) {
        y += (draw ? text(s, x, y, w, f, c, true) : measure(s, f, w).height) + gap;
    };
    put("Demo made for", Bold, Text, 3);
    string title = shown.title.empty() ? shown.taskId : shown.title;
    if (size_t n = 300; title.size() > n) {  // So no title can push Open demo off the page.
        while ((title[n] & 0xC0) == 0x80) --n;
        title = title.substr(0, n) + "\xE2\x80\xA6";
    }
    put(title, Body, Text, 3);
    put(demo::kindName(shown.kind) + " \xC2\xB7 changed " + localTime(demo::unixMs(shown.changed)), Small, Muted, 0);
    if (shown.kind != demo::Kind::Page) return y - top;
    y += 12;
    if (draw) {
        const float bw = button("Open demo", x, y, openDemo, true);
        openAt = box(x, y, bw, 26);
        text("Opens in your web browser", x + bw + 10, y + 5, w - bw - 10, Small, Muted);
    }
    y += 32;
    if (!refused.empty()) put(refused, Small, Amber, 0);
    return y - top;
}

// "Current demo" or "Latest demo", and why, on the screen's frame.
static void labelRow(float x, float y, float w, demo::Feed feed, const string& asOf, bool caption) {
    const string pill = demo::frameLabel(shown, feed, asOf);
    const bool live = demo::labelLive(shown, feed);
    const float pw = std::ceil(measure(pill, Bold).width) + 20;
    const auto r = box(x + 4, y + 2, pw, 21);
    if (live) fill(r, 0x203332, 10);
    outline(r, live ? Accent : Quiet, 10);
    text(pill, r.left + 10, y + 3, pw - 20, Bold, live ? Accent : Text);
    const float cw = caption ? std::ceil(measure(demo::pictureCaption, Small).width) : 0;
    text(demo::frameReason(shown), r.right + 10, y + 5, std::max(1.f, w - pw - 24 - cw), Small, Text);
    if (caption) text(demo::pictureCaption, x + w - cw - 4, y + 5, cw + 2, Small, Muted);
}

static void draw(D2D1_RECT_F r, float W) {
    const Agent* a = owner();
    openAt = {};
    const bool grew = std::exchange(liveGrew, false);
    if (!a) return;
    panel(r);
    const auto feed = demo::feedNow(paused, view.fresh, !problem.empty(), snapshot.updated);
    const string asOf = localTime(snapshot.updated);
    const float left = r.left + 16, right = r.right - 16, bottom = r.bottom - 14;
    float y = r.top + 12;

    // Whose computer, and where it is if not at its desk.
    if (const int type = badgeType(*a); type >= 0) drawBadgeTile(type, badgeSettings.saved(type), box(left, y, 33, 33), a->status);
    const float closeW = buttonWidth("Close"), tx = left + 49;
    button("Close", right - closeW, y + 4, close);
    text(a->name + "\xE2\x80\x99s computer", tx, y - 3, right - closeW - 16 - tx, Title);
    const string away = whereNow(*a);
    text(a->status + " \xC2\xB7 " + localTime(a->time) + (away.empty() ? "" : " \xC2\xB7 Not at a desk: " + away), tx, y + 22, right - closeW - 16 - tx, Small, Muted);
    y += 46;
    if (const string band = demo::feedBand(feed, asOf); !band.empty()) {
        const auto b = box(left, y, right - left, 30);
        fill(b, 0x3a1f24, 8);
        outline(b, 0x7a3844, 8);
        text(band, left + 14, y + 6, right - left - 28, Bold, Red);
        y += 42;
    }

    // The screen beside its details, or above them when narrow. The demo part is always whole: the text above or beside it scrolls.
    D2D1_RECT_F screen;
    if (W >= 900) {
        screen = D2D1::RectF(left, y, right - 300, bottom);
        const float demoH = demoSection(0, 0, 280, false), gap = demoH ? 20 : 0;
        const float demoY = std::min(y + workSection(0, 0, 280, false) + gap, bottom - demoH);
        drawWork(right - 280, y, 280, demoY - gap + 2);
        demoSection(right - 280, demoY, 280, true);
    } else {
        const float w = right - left - 20, w1 = w / 2.3f, w2 = w - w1;
        const float demoH = demoSection(0, 0, w2, false);
        const float info = std::max(demoH, std::min((bottom - y) * .45f, workSection(0, 0, w1, false)));
        screen = D2D1::RectF(left, y, right, bottom - info - 12);
        drawWork(left, bottom - info, w1, bottom + 2);
        demoSection(left + w1 + 20, bottom - info, w2, true);
    }
    if (screen.bottom - screen.top < 60) return;

    fill(screen, 0x182331, 8);  // The frame: 8 px, a little more below.
    auto inner = D2D1::RectF(screen.left + 8, screen.top + 8, screen.right - 8, screen.bottom - 14);
    const bool labelled = shown.kind == demo::Kind::Page || shown.kind == demo::Kind::TestProgram;
    const float labelH = labelled ? 28 : 0;
    const auto area = D2D1::RectF(inner.left, inner.top + labelH, inner.right, inner.bottom);
    if (shown.kind == demo::Kind::Page) {
        const UINT w = UINT(std::max(0.f, (area.right - area.left) * scale)), h = UINT(std::max(0.f, (area.bottom - area.top) * scale));
        if (w != wantW || h != wantH) { wantW = w; wantH = h; askPicture(); }
    }
    if (!bitmap && picture && picture->width && !picture->pixels.empty()) {
        const auto props = D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        if (FAILED(target->CreateBitmap(D2D1::SizeU(picture->width, picture->height), picture->pixels.data(), picture->stride(), props, &bitmap))) bitmap = nullptr;
    }
    using PV = demo::PictureView;
    const PV pic = shown.kind != demo::Kind::Page || !picture ? PV::Waiting : picture->state == demo::PictureStatus::Missing ? PV::Missing :
        (picture->state == demo::PictureStatus::Ready || picture->state == demo::PictureStatus::Older) && bitmap ? PV::Shown : PV::Unreadable;
    if (labelled) labelRow(inner.left, inner.top, inner.right - inner.left, feed, asOf, pic == PV::Shown);
    fill(area, 0x0b101a);

    if (pic == PV::Shown) {
        float top = area.top;
        if (picture->state == demo::PictureStatus::Older) {
            const string note = demo::olderNote(localTime(demo::unixMs(picture->written)));
            const float h = measure(note, Bold, area.right - area.left - 24).height + 10;
            fill(box(area.left, top, area.right - area.left, h), 0x33291c);
            text(note, area.left + 12, top + 5, area.right - area.left - 24, Bold, Amber, true);
            top += h;
        }
        const float pw = picture->width / scale, ph = picture->height / scale;
        const float fit = std::min({1.f, (area.right - area.left) / pw, std::max(1.f, area.bottom - top) / ph});
        const float x = area.left + (area.right - area.left - pw * fit) / 2;
        target->DrawBitmap(bitmap, box(x, top, pw * fit, ph * fit), 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        return;
    }

    // Words, then the agent's steps, newest first, as Live work shows them. Scrolls by wheel and keys.
    const float x = area.left + 22, w = area.right - area.left - 44, steps = stepsHeight(w - 92);
    // Keep the reader's place when new steps arrive above it, as Live work does. Not while reading the words above the steps.
    if (grew && scroll.y > stepsFrom) scroll.y = std::max(0.f, scroll.y + steps - stepsWere);
    stepsWere = steps;
    beginScroll(scroll, area);
    float yy = area.top + 18 - scroll.y;
    auto put = [&](const string& s, Font f, UINT c, float gap) { yy += text(s, x, yy, w, f, c, true) + gap; };
    if (const string heading = demo::screenHeading(shown, feed, pic); !heading.empty()) put(heading, Bold, Text, 14);
    if (shown.kind == demo::Kind::TestProgram) {
        put(shown.question.empty() ? "What it is for" : "Question", Small, Muted, 2);
        put(shown.question.empty() ? shown.title : shown.question, Body, Text, 16);
        put("Result", Small, Muted, 2);
        put(shown.result.empty() ? demo::noResult : shown.result, Body, Text, 16);
    }
    if (shown.kind == demo::Kind::Page || shown.kind == demo::Kind::TestProgram) put("Its " + demo::stepsName(shown, feed), Small, Muted, 8);
    stepsFrom = yy + scroll.y - area.top;
    if (live.steps.empty()) put(stepsNote(), Body, Muted, 0);
    else { drawSteps(x, yy, w - 92, area); yy += steps; }
    endScroll(scroll, yy + scroll.y - area.top + 18);
}
} // namespace computer
