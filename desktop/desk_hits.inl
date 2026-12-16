// R29. Include before drawMap, after desk_targets.hpp and the Viewer's hit helpers.
// firstMenu and firstBadge are hits.size() before room options and before badges.
// Call immediately after the last walking badge. Hover and clicks both search backwards.
// Returns the computer whose hit wins under the mouse, so the highlight, tip and click agree.
static const office::DeskTarget* registerDeskHits(const vector<office::DeskTarget>& desks, size_t firstMenu, size_t firstBadge,
                                                  const std::function<void(const string&)>& openComputer) {
    if (placingOffices || draggingRoom) return nullptr;
    const float k = floorScale;
    const auto area = floorScroll.area;
    auto frame = [&](const office::DeskTarget& d) {
        const auto& f = d.frame;
        return box(floorOrigin.x + f.x*k, floorOrigin.y + f.y*k, f.w*k, f.h*k);
    };
    vector<Hit> menus(hits.begin() + firstMenu, hits.begin() + firstBadge);
    vector<Hit> badges(hits.begin() + firstBadge, hits.end());
    hits.resize(firstMenu);
    std::map<size_t, const office::DeskTarget*> owners;  // Which computer each of its hits belongs to.

    // On a small grid even a *different* badge's invisible margin can reach a dark
    // screen. Cut it out, leaving the ordinary floor underneath (no link or tip).
    auto padded = [&](auto&& self, D2D1_RECT_F r, const Hit& h, const office::DeskTarget* owner) -> void {
        if (r.left >= r.right || r.top >= r.bottom) return;
        for (const auto& d : desks) if (d.owner.empty()) {
            const auto b = frame(d);
            if (r.left >= b.right || b.left >= r.right || r.top >= b.bottom || b.top >= r.bottom) continue;
            self(self, {r.left, r.top, r.right, b.top}, h, owner);
            self(self, {r.left, b.bottom, r.right, r.bottom}, h, owner);
            const float t = std::max(r.top, b.top), bottom = std::min(r.bottom, b.bottom);
            self(self, {r.left, t, b.left, bottom}, h, owner);
            self(self, {b.right, t, r.right, bottom}, h, owner);
            return;
        }
        if (owner) owners[hits.size()] = owner;
        hits.push_back({r, h.click, h.tip});
    };

    vector<Hit> screens;
    vector<const office::DeskTarget*> lit;
    for (const auto& d : desks) if (!d.owner.empty()) {
        const auto p = office::deskClick(d.frame, k);
        auto r = box(floorOrigin.x + p.x, floorOrigin.y + p.y, p.w, p.h);
        r = {std::max(r.left, area.left), std::max(r.top, area.top),
             std::min(r.right, area.right), std::min(r.bottom, area.bottom)};
        screens.push_back({frame(d), [openComputer, id = d.owner] { openComputer(id); },
                           d.name + "\xE2\x80\x99s computer\nClick to see its work"});
        lit.push_back(&d);
        padded(padded, r, screens.back(), &d);
    }
    for (const auto& b : badges) padded(padded, b.r, b, nullptr);
    for (size_t i = 0; i < screens.size(); ++i) owners[hits.size() + i] = lit[i];
    hits.insert(hits.end(), screens.begin(), screens.end());
    // A menu painted over a screen keeps the visible pixels. A badge's drawn
    // tile beats all invisible margins, including a later badge's 22 px box.
    hits.insert(hits.end(), menus.begin(), menus.end());
    const float inset = office::iconClickHalf(k) - office::iconHalf(k);
    for (const auto& b : badges) {
        const auto& r = b.r;
        hit({r.left + inset, r.top + inset, r.right - inset, r.bottom - inset}, b.click, b.tip);
    }

    for (size_t i = hits.size(); i-- > 0;) {
        if (!inside(hits[i].r, mouse.x / scale, mouse.y / scale)) continue;
        const auto found = owners.find(i);
        return found == owners.end() ? nullptr : found->second;
    }
    return nullptr;
}

// Design note 11: a white outline and a bright screen, above the name tags.
static void highlightComputer(const office::DeskTarget& d) {
    const float k = floorScale;
    const auto f = box(floorOrigin.x + d.frame.x*k, floorOrigin.y + d.frame.y*k, d.frame.w*k, d.frame.h*k);
    target->FillRectangle(f, ink(0x79e0c6, .7f));
    target->DrawRectangle({f.left - 1, f.top - 1, f.right + 1, f.bottom + 1}, ink(0xf4f7ff), 2);
}
