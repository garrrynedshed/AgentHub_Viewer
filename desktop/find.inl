// R26: the Find box, the jump, and the mark on arrival. The box follows assignmentDialog in reviews.inl, the viewer's other text box.
static void step(int by);
namespace finder {
enum { Label = 301, Words, Results, Said, Stale, Unread, Hint, Keys };
struct Box {
    vector<Item> items;
    string app;         // The app on screen.
    Found found{};
    const Item* chosen = nullptr;
    HFONT title{}, input{}, bold{}, body{}, small{};
};
static wstring words;   // Kept for the next time, with the item last opened.
static string lastOpened;
static DWORD closed;  // When the box last closed.
static WNDPROC editProc, listProc;

static string keyOf(const Item& i) { return string(kindName[int(i.kind)]) + "|" + i.app + "|" + i.id; }
// AltGr, which types characters, counts as Ctrl with Alt.
static bool ctrlOnly() { return GetKeyState(VK_CONTROL) < 0 && GetKeyState(VK_MENU) >= 0; }
static int dots(float v) { return int(v * scale + .5f); }
static COLORREF gdi(UINT c) { return RGB(c >> 16, c >> 8 & 255, c & 255); }
static UINT statusColor(const string& s) {
    if (s == "In progress" || s == "Selected") return Accent;
    if (s == "Under review" || s == "Blocked") return Amber;
    if (s == "Posted") return Text;
    const UINT c = stateColor(s);
    return c == Quiet ? Muted : c;
}
static void rounded(HDC dc, RECT r, UINT inside, UINT edge, int radius) {
    const HGDIOBJ brush = SelectObject(dc, CreateSolidBrush(gdi(inside))), pen = SelectObject(dc, CreatePen(PS_SOLID, 1, gdi(edge)));
    RoundRect(dc, r.left, r.top, r.right, r.bottom, radius * 2, radius * 2);
    DeleteObject(SelectObject(dc, brush));
    DeleteObject(SelectObject(dc, pen));
}

// Up and Down choose a result while the typing stays in the text box.
static LRESULT CALLBACK typing(HWND edit, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_KEYDOWN && (w == VK_UP || w == VK_DOWN)) {
        const HWND list = GetDlgItem(GetParent(edit), Results);
        const int n = int(SendMessageW(list, LB_GETCOUNT, 0, 0));
        if (!n) return 0;
        const int to = (int(SendMessageW(list, LB_GETCURSEL, 0, 0)) + (w == VK_DOWN ? 1 : n - 1)) % n;
        SendMessageW(list, LB_SETCURSEL, to, 0);
        NotifyWinEvent(EVENT_OBJECT_FOCUS, list, OBJID_CLIENT, to + 1);  // So a screen reader can follow, though the list doesn't have the keyboard.
        return 0;
    }
    if (m == WM_KEYDOWN && w == 'F' && ctrlOnly()) return SendMessageW(edit, EM_SETSEL, 0, -1);
    if (m == WM_CHAR && (w == 6 || w == 127)) return 0;  // The same Ctrl+F, which would beep, and Ctrl+Backspace, which would add an unseen character.
    return CallWindowProcW(editProc, edit, m, w, l);
}

// A click on the result that is already chosen sends no LBN_SELCHANGE, so the click itself is used.
static LRESULT CALLBACK clicking(HWND list, UINT m, WPARAM w, LPARAM l) {
    const bool click = m == WM_LBUTTONUP && GetCapture() == list && !HIWORD(SendMessageW(list, LB_ITEMFROMPOINT, 0, l));
    const LRESULT result = CallWindowProcW(listProc, list, m, w, l);
    if (click) PostMessageW(GetParent(list), WM_COMMAND, IDOK, 0);
    else if (m == WM_LBUTTONUP) SetFocus(GetDlgItem(GetParent(list), Words));  // The mouse was moved away first, so typing goes on.
    return result;
}

// Stacks what there is to say, then the results, and fits the box to them.
static void arrange(HWND dlg, const Box& box) {
    RECT c;
    GetClientRect(window, &c);
    const int pad = dots(12), width = std::min(dots(640), int(c.right) - dots(28)), close = dots(56);
    const HDC dc = GetDC(dlg);
    auto place = [&](int id, int x, int y, int w, int h) { SetWindowPos(GetDlgItem(dlg, id), nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE | (h ? SWP_SHOWWINDOW : SWP_HIDEWINDOW)); };
    place(Label, pad, pad, dots(44), dots(34));
    place(Words, pad + dots(64), pad + dots(7), width - 2 * pad - dots(84) - close, dots(21));
    place(IDCANCEL, width - pad - close, pad + dots(4), close, dots(26));
    int y = pad + dots(34);
    for (int id : {Stale, Unread, Said, Hint}) {
        wchar_t said[2000]{};
        GetDlgItemTextW(dlg, id, said, 2000);
        RECT r{0, 0, width - 2 * pad - dots(20), 0};
        SelectObject(dc, HFONT(SendDlgItemMessageW(dlg, id, WM_GETFONT, 0, 0)));
        if (*said) { DrawTextW(dc, said, -1, &r, DT_CALCRECT | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX); y += dots(6); }
        place(id, pad + dots(10), y, width - 2 * pad - dots(20), r.bottom);
        y += r.bottom;
    }
    ReleaseDC(dlg, dc);
    y += dots(6);
    const int foot = dots(8 + 16) + pad, row = dots(42), most = std::max(row, int(c.bottom) - dots(60 + 14) - y - foot);
    const int list = std::min(int(box.found.shown.size()) * row, most);
    place(Results, pad, y, width - 2 * pad, list);
    place(Keys, pad + dots(10), y + list + dots(8), width - 2 * pad - dots(20), dots(16));
    POINT at{(c.right - width) / 2, dots(60)};
    ClientToScreen(window, &at);
    SetWindowPos(dlg, nullptr, at.x, at.y, width, y + list + foot, SWP_NOZORDER | SWP_NOACTIVATE);
    InvalidateRect(dlg, nullptr, TRUE);
}

static void refill(HWND dlg, Box& box) {
    wchar_t typed[101]{};
    GetDlgItemTextW(dlg, Words, typed, 101);
    words = typed;
    box.items = build(snapshot, view, nowMs());  // New records may have arrived since the last letter.
    SetDlgItemTextW(dlg, Stale, !snapshot.updated ? L"No records have been read yet."
        : paused || !view.fresh ? wide("What you see here is from " + waitAsOf(waits, nowMs()) + " and may have changed since.").c_str() : L"");
    SetDlgItemTextW(dlg, Unread, wide(unreadLines(snapshot)).c_str());
    box.found = search(box.items, words, box.app);
    const HWND list = GetDlgItem(dlg, Results);
    SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    for (auto* i : box.found.shown) SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(string(kindName[int(i->kind)]) + " · " + i->title + " · " + workspaceName(i->app) + " · " + utf8(i->names[0]) + " · " + i->status).c_str()));
    SendMessageW(list, LB_SETCURSEL, 0, 0);
    SendMessageW(list, WM_SETREDRAW, TRUE, 0);
    const bool none = box.found.typed && box.found.shown.empty();
    SendDlgItemMessageW(dlg, Said, WM_SETFONT, reinterpret_cast<WPARAM>(none ? box.body : box.small), 0);
    SetDlgItemTextW(dlg, Said, wide(summary(box.found, utf8(words))).c_str());
    SetDlgItemTextW(dlg, Hint, none ? L"Find does not look in chats or results. An agent is listed once it has worked in an app." : L"");
    SetDlgItemTextW(dlg, Keys, box.found.shown.empty() ? L"Esc close" : L"↑ ↓ choose · Enter open · Esc close");
    arrange(dlg, box);
}

static void drawResult(const DRAWITEMSTRUCT& d, const Box& box) {
    const Item& i = *box.found.shown[d.itemID];
    const bool on = d.itemState & ODS_SELECTED;
    rounded(d.hDC, d.rcItem, on ? 0x203332 : Panel, on ? Accent : Panel, dots(7));
    SetBkMode(d.hDC, TRANSPARENT);
    auto line = [&](const string& s, HFONT f, UINT c, RECT r, UINT how = DT_LEFT) {
        SelectObject(d.hDC, f);
        SetTextColor(d.hDC, gdi(c));
        DrawTextW(d.hDC, wide(s).c_str(), -1, &r, how | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        return r.right - r.left;
    };
    RECT r = d.rcItem;
    r.left += dots(11);
    r.right -= dots(11);
    line(kindName[int(i.kind)], box.small, Muted, r);
    const int status = int(std::min(line(i.status, box.small, Muted, r, DT_CALCRECT), (r.right - r.left) / 3));
    line(i.status, box.small, statusColor(i.status), {r.right - status, r.top, r.right, r.bottom});
    r.left += dots(96);
    r.right -= status + dots(12);
    line(i.title, box.bold, Text, {r.left, r.top + dots(3), r.right, r.top + dots(21)});
    line(workspaceName(i.app) + " · " + utf8(i.names[0]), box.small, Muted, {r.left, r.top + dots(21), r.right, r.top + dots(38)});
}

static INT_PTR CALLBACK dialog(HWND dlg, UINT m, WPARAM w, LPARAM l) {
    auto* box = reinterpret_cast<Box*>(GetWindowLongPtrW(dlg, DWLP_USER));
    static const HBRUSH panelBrush = CreateSolidBrush(gdi(Panel)), inputBrush = CreateSolidBrush(gdi(Bg));
    if (m == WM_INITDIALOG) {
        SetWindowLongPtrW(dlg, DWLP_USER, l);
        box = reinterpret_cast<Box*>(l);
        SetWindowTextW(dlg, L"Find");  // Its name for a screen reader: the box has no title bar.
        auto font = [](float size, int weight) { return CreateFontW(-dots(size), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI"); };
        box->title = font(18, FW_BOLD); box->input = font(15, FW_NORMAL); box->bold = font(13, FW_SEMIBOLD); box->body = font(13, FW_NORMAL); box->small = font(12, FW_NORMAL);
        for (auto [id, f] : {std::pair{int(Label), box->title}, {Words, box->input}, {Results, box->bold}, {Stale, box->small}, {Unread, box->small}, {Hint, box->small}, {Keys, box->small}})
            SendDlgItemMessageW(dlg, id, WM_SETFONT, reinterpret_cast<WPARAM>(f), 0);
        SendDlgItemMessageW(dlg, Results, LB_SETITEMHEIGHT, 0, dots(42));
        SendDlgItemMessageW(dlg, Words, EM_SETLIMITTEXT, 100, 0);
        editProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(GetDlgItem(dlg, Words), GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(typing)));
        listProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(GetDlgItem(dlg, Results), GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(clicking)));
        const DWORD round = 2;
        DwmSetWindowAttribute(dlg, 33, &round, sizeof round);  // Round corners, on Windows 11.
        SetDlgItemTextW(dlg, Words, wstring(words).c_str());  // A copy: refill() writes to words.
        refill(dlg, *box);
        for (size_t n = 0; n < box->found.shown.size(); ++n) if (keyOf(*box->found.shown[n]) == lastOpened) SendDlgItemMessageW(dlg, Results, LB_SETCURSEL, n, 0);
        return TRUE;  // Windows then puts the keyboard in the text box, with the words selected.
    }
    if (!box) return FALSE;
    if (m == WM_ERASEBKGND) {
        RECT r, words;
        GetClientRect(dlg, &r);
        FillRect(HDC(w), &r, panelBrush);
        rounded(HDC(w), r, Panel, 0x52677b, dots(8));
        GetWindowRect(GetDlgItem(dlg, Words), &words);
        MapWindowPoints(nullptr, dlg, reinterpret_cast<POINT*>(&words), 2);
        InflateRect(&words, dots(10), dots(6.5f));
        rounded(HDC(w), words, Bg, Accent, dots(6));
        SetWindowLongPtrW(dlg, DWLP_MSGRESULT, TRUE);
        return TRUE;
    }
    if (m == WM_CTLCOLORDLG || m == WM_CTLCOLORSTATIC || m == WM_CTLCOLOREDIT || m == WM_CTLCOLORLISTBOX) {
        const int id = GetDlgCtrlID(HWND(l));
        const bool none = box->found.typed && box->found.shown.empty();
        SetTextColor(HDC(w), gdi(id == Words || id == Label || (id == Said && none) ? Text : id == Stale ? Red : id == Unread ? Amber : Muted));
        SetBkColor(HDC(w), gdi(id == Words ? Bg : Panel));
        return reinterpret_cast<INT_PTR>(id == Words ? inputBrush : panelBrush);
    }
    if (m == WM_DRAWITEM && w == Results) {
        auto& d = *reinterpret_cast<DRAWITEMSTRUCT*>(l);
        if (d.itemID < box->found.shown.size()) drawResult(d, *box);
        return TRUE;
    }
    if (m == WM_DRAWITEM) {  // Close, like the viewer's own buttons.
        auto& d = *reinterpret_cast<DRAWITEMSTRUCT*>(l);
        FillRect(d.hDC, &d.rcItem, panelBrush);
        rounded(d.hDC, d.rcItem, d.itemState & ODS_SELECTED ? 0x263248 : 0x1a2130, d.itemState & ODS_FOCUS ? Text : Line, dots(6));
        SelectObject(d.hDC, box->small);
        SetBkMode(d.hDC, TRANSPARENT);
        SetTextColor(d.hDC, gdi(Text));
        DrawTextW(d.hDC, L"Close", -1, &d.rcItem, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        return TRUE;
    }
    if (m != WM_COMMAND) return FALSE;
    if (LOWORD(w) == Words && HIWORD(w) == EN_CHANGE) refill(dlg, *box);
    else if (LOWORD(w) == IDCANCEL || (LOWORD(w) == IDOK && GetFocus() == GetDlgItem(dlg, IDCANCEL))) EndDialog(dlg, IDCANCEL);
    else if (LOWORD(w) == IDOK) {
        const auto at = size_t(SendDlgItemMessageW(dlg, Results, LB_GETCURSEL, 0, 0));
        if (at >= box->found.shown.size()) return TRUE;
        box->chosen = box->found.shown[at];
        EndDialog(dlg, IDOK);
    } else return FALSE;
    return TRUE;
}

// What a page change changes. The mark goes when this does, or at a click.
static string where() {
    const bool office = !showManagement && !showBoard && !showOrg && !showStudio;
    string at;
    for (int n : {int(showManagement), int(showBoard), int(showOrg), int(showStudio), showBoard ? boardTab : page, int(allRequirements), int(records::opened), int(office && showLive)}) at += std::to_string(n) + "|";
    return office ? at + view.workspace + "|" + selectedAgent : at;
}
static void dropOldMark() { if (!landing.key.empty() && landing.where != where()) landing = {}; }

// False if the item has left the records since Find opened. Nothing changes then, or if the customer keeps editing a badge.
static bool go(const Item& i) {
    string key;
    bool unmet = false;
    auto there = [&] {
        if (i.kind == Kind::Agent) {
            const auto agents = groupAgents(snapshot, i.app, view.fresh, nowMs());
            key = std::any_of(agents.begin(), agents.end(), [&](auto& a) { return a.id == i.id; }) ? "agent/" + i.app + "/" + i.id : "";
        } else {
            const auto m = buildManagement(snapshot, nowMs(), [](int64_t t) { return localTime(t); });
            key = locate(snapshot, m, i);
            unmet = std::any_of(m.unmet.rows.begin(), m.unmet.rows.end(), [&](auto& r) { return r.key == key; });
        }
        return !key.empty();
    };
    if (!there()) return false;
    if (!finishStudioEdit()) return true;
    if (!there()) return false;  // New records can arrive while that question is open.
    computer::close();  // R29: Find opens its item on the page under the monitor.
    records::opened = showOrg = false;
    showBoard = i.kind == Kind::Idea;
    if (i.kind == Kind::Agent) {
        showLive = false;
        leaveStudio(false);
        pickFloor(i.app, i.id);
        step(0);  // Scrolls the Agents list to the one selected.
    } else {
        pageScroll.y = 0;  // The last page's scroll can be longer than this page, and land() scrolls from here.
        if (i.kind == Kind::Idea) { boardTab = 1; cards::resetColumns(); cards::expanded.insert(key); }
        else { page = i.kind == Kind::Task ? 1 : 2; openRows.insert(key); }
        if (i.kind == Kind::Requirement && !unmet) allRequirements = true;
        leaveStudio(i.kind != Kind::Idea);
    }
    landing = {key, i.kind == Kind::Task ? i.id : "", where(), i.kind != Kind::Agent, {}};
    return true;
}

static void open() {
    Box box{{}, view.workspace};
    showing = true;
    redraw();
    const auto result = DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(300), window, dialog, reinterpret_cast<LPARAM>(&box));
    showing = false;
    closed = GetTickCount();
    redraw();
    for (HFONT f : {box.title, box.input, box.bold, box.body, box.small}) DeleteObject(f);
    if (result == -1) MessageBoxW(window, L"Could not open the Find box.", L"Find", MB_OK);
    if (result != IDOK) return;
    lastOpened = keyOf(*box.chosen);
    if (!go(*box.chosen)) MessageBoxW(window, wide("“" + box.chosen->title + "” is no longer in the records, so Find can't open it.").c_str(), L"Find", MB_OK);
}

// Called for each table row, card and agent, after it is drawn. Marks the one Find opened, and scrolls the page to it the first time.
// r and body: an opened row, and where the text below it is. A task is one line of that text.
static void land(const string& key, D2D1_RECT_F row, const Row* r, D2D1_RECT_F body) {
    if (landing.key.empty() || key != landing.key) return;
    auto spot = row;
    string word = "Found";
    float top = key.starts_with("agent/") ? row.top + 22 : row.top - 9, right = row.right - 18;
    if (r) for (auto& t : r->tasks) if (t.id == landing.task) {
        auto* l = layout(r->extra, Body, body.right - body.left, true);
        if (!l) break;
        const auto from = UINT32(wide(r->extra.substr(0, t.at)).size()), length = UINT32(wide(r->extra.substr(t.at, t.size)).size());
        UINT32 lines = 0;
        l->HitTestTextRange(from, length, body.left, body.top, nullptr, 0, &lines);
        vector<DWRITE_HIT_TEST_METRICS> m(lines);
        if (lines && SUCCEEDED(l->HitTestTextRange(from, length, body.left, body.top, m.data(), lines, &lines))) {
            spot = D2D1::RectF(body.left - 8, m.front().top - 1, body.right + 20, m.back().top + m.back().height + 1);
            word += " · " + hideSecrets(t.id);  // The page shows no task IDs.
            right = spot.right - 8;
            const float room = right - m.back().left - m.back().width - 8;  // After the last word, or above the line if there is none.
            top = room > std::min(240.f, measure(word, Bold).width + 18) ? m.back().top - .5f : spot.top - 14;
        }
        l->Release();
        break;
    }
    if (landing.scroll) {
        const auto& area = pageScroll.area;
        const float room = area.bottom - area.top - 12, first = spot.bottom - row.top + 12 <= room ? row.top : spot.top;  // With the row's title, if both fit.
        pageScroll.y = std::max(0.f, pageScroll.y + first - area.top - std::clamp(room - (spot.bottom - first), 12.f, 80.f));  // A long idea card needs the space above it.
        landing.scroll = false;
        redraw();
    }
    landing.spot = spot;
    target->FillRoundedRectangle(D2D1::RoundedRect(spot, 6, 6), ink(Accent, .12f));
    target->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(spot.left + 1, spot.top + 1, spot.right - 1, spot.bottom - 1), 6, 6), ink(Accent), 2);
    const float w = std::min(240.f, measure(word, Bold).width + 18);
    fill(box(right - w, top, w, 18), Accent, 9);
    text(word, right - w + 9, top, w - 17, Bold, Bg);
}
} // namespace finder
