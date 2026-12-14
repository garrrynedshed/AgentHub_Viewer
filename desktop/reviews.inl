#include <iomanip>
#include <sstream>

struct ReviewChoice {
    string workspace, idea, team, action, assignment;
    int64_t updated = 0, time = 0;
    bool hasText = false;       // Decisions saved before 2026-12-12 don't have the next two.
    string title, description;  // As the customer saw them.
};
static vector<ReviewChoice> choices;
static bool reviewLoaded = false;
#include "candidates.inl"
static std::pair<std::filesystem::file_time_type, uintmax_t> reviewStamp;  // Two quick saves can have one time, but not one size.
static auto reviewFile() { return std::filesystem::path(root) / "promotion-reviews.local.txt"; }

static bool loadChoices() {
    choices.clear();
    std::error_code ec;
    if (!std::filesystem::exists(reviewFile(), ec)) return !ec;
    vector<ReviewChoice> read;  // Kept only if the whole file can be read, so a damaged one shows no old decision.
    std::ifstream in(reviewFile(), std::ios::binary);  // In text mode, Ctrl+Z in an idea would end the file.
    if (!in) return false;
    while (in >> std::ws && !in.eof()) {
        ReviewChoice c;
        if (!(in >> c.time >> std::quoted(c.workspace) >> std::quoted(c.idea) >> c.updated
                 >> std::quoted(c.team) >> std::quoted(c.action) >> std::quoted(c.assignment))) return false;
        for (size_t at; (at = c.assignment.find("\r\r\n")) != string::npos;) c.assignment.erase(at, 1);  // Saved in text mode.
        while (in.peek() == ' ') in.get();
        c.hasText = in.peek() == '"';
        if (c.hasText && !(in >> std::quoted(c.title) >> std::quoted(c.description))) return false;
        for (string* text : {&c.assignment, &c.title, &c.description}) *text = hideSecrets(*text);
        read.push_back(c);
    }
    if (!in.eof() || in.bad()) return false;
    choices = std::move(read);
    return true;
}

// Another open viewer may have saved a decision.
static void refreshChoices() {
    std::error_code ec;
    const std::pair stamp{std::filesystem::last_write_time(reviewFile(), ec), std::filesystem::file_size(reviewFile(), ec)};
    if (reviewLoaded && stamp == reviewStamp) return;
    reviewLoaded = loadChoices();
    reviewStamp = stamp;
}

static const ReviewChoice* latestChoice(const PromotionReview& r) {
    for (auto c = choices.rbegin(); c != choices.rend(); ++c)
        if (appKey(c->workspace) == appKey(r.workspace) && c->idea == r.id) return &*c;
    return nullptr;
}

// False if the idea is no longer what the customer decided on.
static bool stillFits(const ReviewChoice& c, const PromotionReview& r) {
    return c.updated == r.updated && c.team == r.team && (!c.hasText || (c.title == r.title && c.description == r.description));
}

static const Project* projectAt(const string& workspace) {
    for (auto& p : snapshot.projects) if (appKey(p.path) == appKey(workspace)) return &p;
    return nullptr;
}
// True if the watcher or the viewer could not read this file or folder of the app's board.
static bool unread(const Project* p, const char* file) {
    if (!p || !p->board.present) return true;
    for (auto* list : {&p->unreadable, &p->board.unreadable})
        if (std::any_of(list->begin(), list->end(), [&](auto& u) { return u.starts_with(file); })) return true;
    return false;
}

// R24: approved, and the manager's record was read without it. r is still on the Promotions page, so it isn't recorded.
static bool notRecorded(const ReviewChoice* c, const PromotionReview& r) {
    return c && c->action == "Approved" && stillFits(*c, r) && !unread(projectAt(c->workspace), "board/pm-record.json");
}

[[maybe_unused]] static string decisionLine(const ReviewChoice* c, const PromotionReview& r) {
    return !c ? "Awaiting decision" : notRecorded(c, r) ? "Approved, not recorded yet" : stillFits(*c, r) ? c->action + " locally"
        : "Changed since your decision (" + c->action + ", " + localTime(c->time) + "). Please decide again.";
}

// The ideas the Promotions page asks the customer about. One with no contributor has nobody to select, so it has no buttons.
static int awaitingDecisions(const vector<PromotionReview>& reviews = allReviews()) {
    return int(std::count_if(reviews.begin(), reviews.end(), [](auto& r) { auto c = latestChoice(r); return !r.members.empty() && (!c || !stillFits(*c, r)); }));
}

// R24: the approvals the manager's records don't have. It starts from what the customer approved, so none can vanish unnoticed.
struct Unrecorded {
    vector<const ReviewChoice*> waiting, gone, unchecked;  // gone: the idea left the board with no decision. All point into choices.
    size_t count() const { return waiting.size() + gone.size(); }
};
static Unrecorded unrecorded(const vector<PromotionReview>& reviews = allReviews()) {
    Unrecorded out;
    std::set<std::pair<string, string>> seen;
    for (auto c = choices.rbegin(); c != choices.rend(); ++c) {  // Newest first: only the latest choice for each counts.
        if (!seen.insert({appKey(c->workspace), c->idea}).second || c->action != "Approved") continue;
        const bool candidate = c->idea.starts_with(candidatePrefix);
        const auto* p = projectAt(c->workspace);
        if (unread(p, "board/pm-record.json") || (candidate && !candidatesRead)) { out.unchecked.push_back(&*c); continue; }
        auto r = std::find_if(reviews.begin(), reviews.end(), [&](auto& x) { return appKey(x.workspace) == appKey(c->workspace) && x.id == c->idea; });
        if (r != reviews.end()) {
            if (notRecorded(&*c, *r)) out.waiting.push_back(&*c);
            continue;
        }
        // A candidate leaves the page when the rank is recorded or the manager takes it off the list, so nothing more can be said.
        if (candidate || std::any_of(p->board.decisions.begin(), p->board.decisions.end(), [&](auto& d) { return d.idea == c->idea && !d.status.empty() && d.status != "under review"; })) continue;
        (unread(p, "board/ideas/") ? out.unchecked : out.gone).push_back(&*c);
    }
    return out;
}
static string promotionsDetail(int waiting, size_t approved, bool unchecked = false) {
    if (!approved) return std::to_string(waiting) + (unchecked ? " to decide · approvals not checked" : " awaiting your decision");
    return (waiting ? std::to_string(waiting) + " to decide · " : "") + std::to_string(approved) + " approved, not recorded yet";
}
static string approvedLine(const ReviewChoice& c) {
    return "You approved this " + localTime(c.time) + ". Not in the official record yet. Tell the " + workspaceName(c.workspace) + " Project Manager.";
}
static string goneLine(const ReviewChoice& c) {
    const string app = workspaceName(c.workspace);
    return "You approved \"" + (c.title.empty() ? c.idea : c.title) + "\" " + localTime(c.time) + ", but it is no longer open on the " + app +
        " idea board and no decision is recorded. Tell the " + app + " Project Manager.";
}
static std::set<string> uncheckedLines(const Unrecorded& u) {
    std::set<string> out;
    for (auto* c : u.unchecked) {
        const string app = workspaceName(c->workspace);
        if (unread(projectAt(c->workspace), "board/pm-record.json")) out.insert("Could not read " + app + "'s official record, so your approvals there could not be checked.");
        else if (!c->idea.starts_with(candidatePrefix)) out.insert("Could not read every idea file in " + app + ", so your approval of \"" + (c->title.empty() ? c->idea : c->title) + "\" could not be checked.");
    }  // An unreadable candidate list has its own message on the page.
    return out;
}

static bool saveChoice(const PromotionReview& r, const string& assignment, bool declined = false) {
    if (!loadChoices()) return false;
    auto file = reviewFile(), temp = file;
    temp += L".tmp";
    std::ofstream out(temp, std::ios::trunc | std::ios::binary);
    if (!out) return false;
    choices.push_back({r.workspace, r.id, r.team, declined ? "Declined" : assignment.empty() ? "Approved" : "Postponed", hideSecrets(assignment), r.updated, nowMs(), true, r.title, r.description});
    for (auto& c : choices) {
        out << c.time << ' ' << std::quoted(c.workspace) << ' ' << std::quoted(c.idea) << ' ' << c.updated << ' '
            << std::quoted(c.team) << ' ' << std::quoted(c.action) << ' ' << std::quoted(c.assignment);
        if (c.hasText) out << ' ' << std::quoted(c.title) << ' ' << std::quoted(c.description);
        out << '\n';
    }
    out.close();
    if (out && MoveFileExW(temp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
    choices.pop_back();
    DeleteFileW(temp.c_str());
    return false;
}

struct AssignmentInput { wstring heading, value; vector<string> suggested = {}; };
static INT_PTR CALLBACK assignmentDialog(HWND dlg, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_INITDIALOG) {
        SetWindowLongPtrW(dlg, DWLP_USER, l);
        auto& input = *reinterpret_cast<AssignmentInput*>(l);
        SetDlgItemTextW(dlg, 201, input.heading.c_str());
        SendDlgItemMessageW(dlg, 202, EM_SETLIMITTEXT, 1000, 0);
        SetDlgItemTextW(dlg, 202, input.value.c_str());
        for (auto& s : input.suggested) SendDlgItemMessageW(dlg, 203, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(s).c_str()));
        return TRUE;
    }
    if (msg != WM_COMMAND) return FALSE;
    if (LOWORD(w) == IDCANCEL) { EndDialog(dlg, IDCANCEL); return TRUE; }
    if (LOWORD(w) == 203 && HIWORD(w) == LBN_SELCHANGE) {
        auto& input = *reinterpret_cast<AssignmentInput*>(GetWindowLongPtrW(dlg, DWLP_USER));
        const auto at = size_t(SendDlgItemMessageW(dlg, 203, LB_GETCURSEL, 0, 0));
        if (at < input.suggested.size()) SetDlgItemTextW(dlg, 202, wide(input.suggested[at]).c_str());
        return TRUE;
    }
    if (LOWORD(w) != IDOK) return FALSE;
    wchar_t buf[1001]{};
    GetDlgItemTextW(dlg, 202, buf, 1001);
    wstring value(buf);
    auto first = value.find_first_not_of(L" \r\n\t");
    if (first == wstring::npos) {
        MessageBoxW(dlg, L"Enter a follow-up assignment before postponing.", L"Assignment required", MB_OK);
        SetFocus(GetDlgItem(dlg, 202));
        return TRUE;
    }
    auto& input = *reinterpret_cast<AssignmentInput*>(GetWindowLongPtrW(dlg, DWLP_USER));
    input.value = value.substr(first, value.find_last_not_of(L" \r\n\t") - first + 1);
    EndDialog(dlg, IDOK);
    return TRUE;
}

// action: 1 approves, 2 postpones, 3 declines an idea.
static void decideReview(PromotionReview r, int action) {
    AssignmentInput input{wide(isCandidate(r) ? r.title : r.team + "\n" + r.title)};
    if (action == 1) {
        auto prompt = wide("Select this idea for " + r.team + "?\n\n" + r.title +
            "\n\nThis saves your selection locally for the Project Manager. Everyone named shares the selection. Ranks change when the manager records them.");
        if (isCandidate(r)) prompt = wide("Promote " + r.title + "?\n\nThis saves your approval locally. The rank changes when the Project Manager records it.");
        if (MessageBoxW(window, prompt.c_str(), isCandidate(r) ? L"Approve promotion" : L"Approve idea selection", MB_YESNO | MB_DEFBUTTON2) != IDYES) return;
    } else if (action == 3) {
        const auto prompt = wide("Decline this idea from " + r.team + "?\n\n" + r.title +
            "\n\nThis saves your decision locally. The idea moves to Not going ahead when the Project Manager records it. Nobody is promoted.");
        if (MessageBoxW(window, prompt.c_str(), L"Decline idea", MB_YESNO | MB_DEFBUTTON2) != IDYES) return;
    } else {
        if (auto c = latestChoice(r); c && stillFits(*c, r)) input.value = wide(c->assignment);
        if (auto s = suggestedProjects.find(r.id); s != suggestedProjects.end()) input.suggested = s->second;
        auto result = DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(input.suggested.empty() ? 200 : 210), window, assignmentDialog, reinterpret_cast<LPARAM>(&input));
        if (result == -1) MessageBoxW(window, L"Could not open the assignment form.", L"Review", MB_OK);
        if (result != IDOK) return;
    }
    do {
        auto current = allReviews();
        if (std::none_of(current.begin(), current.end(), [&](auto& a) {
            return a.workspace == r.workspace && a.id == r.id && a.team == r.team && a.updated == r.updated && a.title == r.title && a.description == r.description;
        })) {
            MessageBoxW(window, isCandidate(r) ? L"This candidate changed. Review the current list before deciding." : L"This idea changed. Review the current list before deciding.", L"Review", MB_OK);
            break;
        }
        if (saveChoice(r, utf8(input.value), action == 3)) break;
    } while (MessageBoxW(window, L"Could not save promotion-reviews.local.txt. Check the file and try again.", L"Decision not saved", MB_RETRYCANCEL) == IDRETRY);
    reviewLoaded = false;
    redraw();
}
