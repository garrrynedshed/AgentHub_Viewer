#include "waiting.hpp"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <initializer_list>
#include <tuple>

using std::string;
using std::to_string;
using std::vector;

static string lower(string s) { for (char& c : s) c = char(std::tolower((unsigned char)c)); return s; }
static string join(const vector<string>& v, const char* gap) { string out; for (auto& s : v) out += (out.empty() ? "" : gap) + s; return out; }

// ---------- Montreal time ----------
// Calendar days since 1970-01-01 (proleptic Gregorian), and back.
static int64_t daysFrom(int64_t y, int m, int d) {
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400, yoe = y - era * 400;
    const int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}
struct Day { int64_t y; int m, d; };
static Day civil(int64_t z) {
    z += 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097, doe = z - era * 146097;
    const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const int64_t mp = (5 * doy + 2) / 153;
    const int d = int(doy - (153 * mp + 2) / 5 + 1), m = int(mp < 10 ? mp + 3 : mp - 9);
    return {yoe + era * 400 + (m <= 2), m, d};
}
static int64_t floorDiv(int64_t a, int64_t b) { return a / b - (a % b != 0 && (a < 0) != (b < 0)); }
static const int64_t dayMs = 86400000, hourMs = 3600000;
// Canada and the US since 2007: daylight time from 2 AM on the second Sunday of March to 2 AM on the first Sunday of November.
static int64_t sunday(int64_t y, int m, int nth) {
    const int64_t first = daysFrom(y, m, 1), weekday = ((first + 4) % 7 + 7) % 7;   // 1970-01-01 was a Thursday.
    return first + (7 - weekday) % 7 + 7 * (nth - 1);
}
static int64_t montreal(int64_t utc) {   // Montreal wall-clock time, as ms since 1970 on that clock.
    const int64_t y = civil(floorDiv(utc, dayMs)).y;
    const bool summer = utc >= sunday(y, 3, 2) * dayMs + 7 * hourMs && utc < sunday(y, 11, 1) * dayMs + 6 * hourMs;
    return utc - (summer ? 4 : 5) * hourMs;
}
static const char* const months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
static string dayText(const Day& d) { return string(months[d.m - 1]) + " " + to_string(d.d); }
static string clockOf(int64_t local) {
    const int64_t minutes = floorDiv(local, 60000) - floorDiv(local, dayMs) * 1440;
    const int h = int(minutes / 60), m = int(minutes % 60);
    return to_string(h % 12 ? h % 12 : 12) + (m < 10 ? ":0" : ":") + to_string(m) + (h < 12 ? " AM" : " PM");
}
string montrealClock(int64_t ms) { return clockOf(montreal(ms)); }
static string plural(int64_t n, const char* one, const char* many) { return to_string(n) + " " + (n == 1 ? one : many); }

// ---------- Status ----------
static bool endsWithWord(const string& s, const char* word) {
    const size_t n = std::char_traits<char>::length(word);
    return s.size() >= n && s.compare(s.size() - n, n, word) == 0 && (s.size() == n || !std::isalpha((unsigned char)s[s.size() - n - 1]));
}
// The text before position `at`, without trailing spaces and marks, ends with one of these words.
static bool negated(const string& s, size_t at, std::initializer_list<const char*> words) {
    string before = s.substr(0, at);
    while (!before.empty() && !std::isalpha((unsigned char)before.back()) && before.back() != '\'') before.pop_back();
    for (const char* w : words) if (endsWithWord(before, w)) return true;
    return false;
}
// Customer's rule (2026-12-11): any status that waits on, awaits or is pending the customer counts.
bool awaitsCustomer(const string& status) {
    const string s = lower(status);
    // A record that says it was accepted is not waiting, unless it says it was not: "Not yet accepted; awaiting customer review" counts.
    for (size_t at = s.find("accepted"); at != string::npos; at = s.find("accepted", at + 1))
        if ((at == 0 || !std::isalpha((unsigned char)s[at - 1])) && !negated(s, at, {"not", "not yet", "never", "isn't", "wasn't", "not been", "yet to be"})) return false;
    for (const char* wait : {"awaiting", "awaits", "waiting for", "waiting on", "waits for", "waits on", "pending"})
        for (size_t at = s.find(wait); at != string::npos; at = s.find(wait, at + 1)) {
            if (at && std::isalpha((unsigned char)s[at - 1])) continue;   // "waiting" inside "awaiting"
            if (negated(s, at, {"no longer", "not", "no", "never"})) continue;
            size_t after = at + std::char_traits<char>::length(wait);
            while (after < s.size() && s[after] == ' ') ++after;
            if (s.compare(after, 4, "the ") == 0) after += 4;
            if (s.compare(after, 8, "customer") == 0) return true;
        }
    return s == "ready for customer review";
}

// ---------- The list ----------
WaitList buildWaitList(const Snapshot& s) {
    WaitList l;
    l.checked = s.updated;
    if (!s.updated) return l;
    l.incomplete = s.waitingVersion < 1;   // An older watcher wrote no deliveries by app, log questions or unreadable files.
    const int64_t today = floorDiv(montreal(s.updated), dayMs);
    auto timed = [&](WaitRow& r, int64_t start) {
        r.start = start;
        if (!start) return;
        const int64_t local = montreal(start), day = floorDiv(local, dayMs), minutes = std::max<int64_t>(0, (s.updated - start) / 60000);
        r.since = (day == today ? string("Today") : dayText(civil(day))) + ", " + clockOf(local);
        r.age = minutes < 60 ? to_string(minutes) + " min" : minutes < 1440 ? to_string(minutes / 60) + " h" : plural(minutes / 1440, "day", "days");
    };
    auto dated = [&](WaitRow& r, const string& date) {   // A day with no time: "2026-12-06".
        int y, m, d;
        if (std::sscanf(date.c_str(), "%4d-%2d-%2d", &y, &m, &d) != 3 || m < 1 || m > 12 || d < 1 || d > 31) return;
        const int64_t day = daysFrom(y, m, d);
        r.start = day * dayMs;
        r.since = dayText({y, m, d});
        r.age = day >= today ? "today" : plural(today - day, "day", "days");
    };
    auto add = [&](WaitRow r) {
        if (!r.start) { r.since = "Not recorded"; r.age = "Listed after dated items"; }
        ++l.count[int(r.group)];
        l.rows.push_back(std::move(r));
    };
    for (auto& x : s.sessions) {
        // Customer's decision (2026-12-11): input questions only; approval requests are not counted.
        if (x.request.text.empty() || x.request.kind != "question") continue;
        const bool claude = x.provider == "claude" || (x.provider.empty() && x.id.rfind("agent-", 0) == 0);
        WaitRow r{WaitGroup::Question, "Question", x.name + " asks: " + x.request.text, "Input requested · " + string(claude ? "Claude Code" : "Codex"),
                  workspaceName(x.workspace), x.codex() ? "Respond in Codex" : "In the Claude session " + x.parentSession};
        r.session = x;
        r.agent = lower(x.role);
        timed(r, x.request.since);
        add(std::move(r));
    }
    for (auto& p : s.projects) {
        const string app = workspaceName(p.path), pm = "Tell the " + app + " Project Manager";
        vector<string> bad = p.unreadable;
        bad.insert(bad.end(), p.board.unreadable.begin(), p.board.unreadable.end());
        if (!bad.empty()) {
            l.unreadableApps.push_back(app);
            l.unreadable.push_back("Could not read " + app + ": " + join(bad, "; ") + (bad.size() == 1 ? ". What this file records" : ". What these files record") + " is not counted. " + pm + ".");
        }
        for (auto& q : p.openQuestions) add({WaitGroup::Question, "Question", q, "Open question in the project log", app, pm});
        for (auto& d : p.deliveries) {
            if (!awaitsCustomer(d.status)) continue;
            WaitRow r{WaitGroup::Delivery, "Delivery", d.title, "Delivery record: " + d.status, app, pm + ": accepted, or what to change"};
            r.delivery = d;
            r.workspace = p.path;
            dated(r, d.date);
            add(std::move(r));
        }
        for (auto& t : p.tasks)
            if (awaitsCustomer(t.status))
                add({WaitGroup::Assignment, "Assignment", t.title, "Owner: " + t.owner + " · status: " + t.status, app, pm});
        for (auto& i : p.board.ideas) {
            if (i.status != "posted" && i.status != "under review") continue;
            const string by = !i.contributors.empty() ? "Team idea" : i.poster.persona.empty() ? "Posted by " + i.poster.role
                : "Posted by " + i.poster.persona + " (" + i.poster.role + ", " + toolLabel(i.poster.tool) + ")";
            WaitRow r{WaitGroup::Idea, "Idea", i.title, by + (i.status == "under review" ? " · under review" : ""), app, "Select it by telling the " + app + " Project Manager"};
            if (i.postedDay) dated(r, boardDay(i.posted)); else timed(r, i.posted);   // A plain day has no clock time to show.
            add(std::move(r));
        }
    }
    // Oldest first within a group. A row with no start time goes last: its age is unknown, not small. Then app, then text.
    std::stable_sort(l.rows.begin(), l.rows.end(), [](const WaitRow& a, const WaitRow& b) {
        return std::tuple{int(a.group), !a.start, a.start, a.app, a.what} < std::tuple{int(b.group), !b.start, b.start, b.app, b.what};
    });
    return l;
}

string waitHeading(WaitGroup g, int n) {
    const string count = " · " + to_string(n);
    switch (g) {
        case WaitGroup::Question: return "Questions for you" + count;
        case WaitGroup::Delivery: return "Deliveries awaiting your acceptance" + count + " · from the delivery records; some may already be accepted in chat, and the Project Manager clears those";
        case WaitGroup::Assignment: return "Assignments waiting on you" + count;
        default: return "Ideas to review" + count;
    }
}

string waitAsOf(const WaitList& l, int64_t now) {
    const Day then = civil(floorDiv(montreal(l.checked), dayMs)), today = civil(floorDiv(montreal(now), dayMs));
    if (then.y == today.y && then.m == today.m && then.d == today.d) return montrealClock(l.checked);
    return dayText(then) + (then.y == today.y ? "" : ", " + to_string(then.y)) + ", " + montrealClock(l.checked);
}

string waitBanner(const WaitList& l, const string& state, int64_t now, int64_t startingFor) {
    const bool starting = startingFor >= 0 && startingFor < 60000;
    const bool nothing = l.rows.empty() && l.unreadableApps.empty() && !l.incomplete;
    if (!l.checked || (nothing && (state != "Disconnected" || starting))) return "";
    string s;
    if (l.rows.empty()) s = l.incomplete ? "Requests could not all be checked" : "No recorded requests";
    else {
        static const char* const names[4][2] = {{"question", "questions"}, {"delivery", "deliveries"}, {"assignment", "assignments"}, {"idea", "ideas"}};
        vector<string> parts;
        for (int g = 0; g < 4; ++g) if (l.count[g]) parts.push_back(to_string(l.count[g]) + " " + names[g][l.count[g] != 1]);
        s = l.rows.size() == 1 ? "1 recorded item needs your answer: " : to_string(l.rows.size()) + " recorded items need your answer: ";
        s += join(parts, ", ");
    }
    if (!l.unreadableApps.empty()) s += " · Could not read " + join(l.unreadableApps, ", ");
    if (l.incomplete) s += " · List may be incomplete: older watcher";
    if (state.empty()) return s;
    if (s[0] == 'N' || s[0] == 'R') s[0] = char(std::tolower((unsigned char)s[0]));
    return state + ". As of " + (state == "Disconnected" ? waitAsOf(l, now) : montrealClock(l.checked)) + ", " + s;
}

string waitChecked(const WaitList& l) {
    return "Checked " + montrealClock(l.checked) + ", Montreal time · Only what agents and the Project Managers recorded. "
           "Questions asked in plain chat and Claude permission prompts are not listed.";
}
string waitIncomplete(const WaitList& l) {
    return l.incomplete ? "This list may be incomplete. The snapshot was written by an older watcher, which does not record each app's deliveries, "
                          "the logs' open questions or files it could not read. They appear once the watcher is restarted." : "";
}
string waitEmpty(const WaitList& l) {
    return (l.incomplete ? "No requests found, checked " : "No recorded requests, checked ") + montrealClock(l.checked) + ", Montreal time";
}
