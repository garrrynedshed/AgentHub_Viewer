#include "run_stats.hpp"
#include "json.hpp"
#include <windows.h>
#include <algorithm>
#include <cctype>
#include <set>
#include <sstream>
#include <tuple>

using std::string;
using std::vector;

// ---------- Formats ----------
string shareText(int64_t part, int64_t whole) {
    if (whole <= 0) return "—";
    if (part == 0) return "0%";
    if (part == whole) return "100%";
    const int64_t tenths = (part * 2000 + whole) / (whole * 2);
    return std::to_string(tenths / 10) + "." + std::to_string(tenths % 10) + "%";
}

string lengthText(int64_t ms) {
    int64_t s = (ms + 500) / 1000;
    if (s == 0) return "0 min";
    if (s < 60) return std::to_string(s) + " s";
    if (s >= 600) s = (s + 30) / 60 * 60;
    const int64_t h = s / 3600, m = s % 3600 / 60, r = s % 60;
    if (h) return std::to_string(h) + " h" + (m ? " " + std::to_string(m) + " min" : "");
    return std::to_string(m) + " min" + (r ? " " + std::to_string(r) + " s" : "");
}

static const int64_t epochGap = 116444736000000000LL;  // 1601 to 1970 in 100 ns units.
static SYSTEMTIME localTime(int64_t ms, const TIME_ZONE_INFORMATION* zone) {
    const int64_t ticks = ms * 10000 + epochGap;
    const FILETIME f{DWORD(ticks), DWORD(ticks >> 32)};
    SYSTEMTIME utc, local;
    FileTimeToSystemTime(&f, &utc);
    SystemTimeToTzSpecificLocalTime(zone, &utc, &local);
    return local;
}
int64_t localMidnight(int64_t ms, const TIME_ZONE_INFORMATION* zone) {
    SYSTEMTIME day = localTime(ms, zone), utc;
    day.wHour = day.wMinute = day.wSecond = day.wMilliseconds = 0;
    TzSpecificLocalTimeToSystemTime(zone, &day, &utc);
    FILETIME f;
    SystemTimeToFileTime(&utc, &f);
    return ((int64_t(f.dwHighDateTime) << 32 | f.dwLowDateTime) - epochGap) / 10000;
}
static string clockText(const SYSTEMTIME& t) {
    const int h = t.wHour % 12 ? t.wHour % 12 : 12;
    return std::to_string(h) + (t.wMinute < 10 ? ":0" : ":") + std::to_string(t.wMinute) + (t.wHour < 12 ? " AM" : " PM");
}
static string dayText(const SYSTEMTIME& t) {
    static const char* const months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    return string(months[t.wMonth - 1]) + " " + std::to_string(t.wDay);
}
static string momentText(int64_t ms, const TIME_ZONE_INFORMATION* zone) {
    const SYSTEMTIME t = localTime(ms, zone);
    return dayText(t) + ", " + clockText(t);
}
static string rangeText(int64_t from, int64_t to, const TIME_ZONE_INFORMATION* zone) {
    const SYSTEMTIME a = localTime(from, zone), b = localTime(to, zone);
    const string start = momentText(from, zone), end = momentText(to, zone);
    return start == end ? start : start + " – " + (a.wYear == b.wYear && dayText(a) == dayText(b) ? clockText(b) : end);
}

// ---------- The log ----------
vector<LogLine> readLog(const string& text) {
    vector<LogLine> out;
    std::istringstream in(text);
    for (string line; std::getline(in, line);) {
        try {
            const Json j = Json::parse(line);
            LogLine l{parseTime(j["time"].str()), j["agent"].str(), j["session"].str(), j["state"].str(), {}};
            for (auto& id : j["tasks"].array) if (!id.str().empty()) l.tasks.push_back(id.str());
            if (l.time && !l.state.empty()) out.push_back(std::move(l));
        } catch (const std::exception&) {}   // A line can be half written.
    }
    return out;
}

struct Span { int64_t from = 0, to = 0; };
static void extend(vector<Span>& spans, int64_t from, int64_t to) {
    if (!spans.empty() && spans.back().to == from) spans.back().to = to;
    else spans.push_back({from, to});
}
static int64_t inside(const vector<Span>& spans, Span w) {   // The spans of one list never overlap.
    int64_t total = 0;
    for (auto& s : spans) total += std::max<int64_t>(0, std::min(s.to, w.to) - std::max(s.from, w.from));
    return total;
}
static int during(const vector<int64_t>& times, Span w) {
    return int(std::count_if(times.begin(), times.end(), [&](int64_t t) { return t >= w.from && t <= w.to; }));
}

struct Visit {                          // One session, from its first to its last line.
    int64_t from = 0, to = 0, began = 0, turn = 0;   // began: its latest stretch of work. turn: its latest finished turn.
    bool running = false;
};
struct Timeline {                       // One row of the page.
    vector<Span> busy, waiting, blocked, listed;     // listed: the app had a task list.
    std::map<string, Visit> sessions;
    vector<int64_t> turns, closed, silent;           // silent: work that ended without a recorded turn.
};
struct History {
    int64_t start = 0;                               // When the log began, or 0.
    vector<Span> on;                                 // When the watcher was recording.
    std::map<string, Timeline> rows;
    std::map<string, vector<std::pair<int64_t, bool>>> lists;   // By app: when its task list came or went.
};

static History replay(vector<LogLine> log, const std::map<string, string>& rowOf, int64_t now) {
    struct Live { std::set<string> busy, pending; std::map<string, bool> open; };   // open: by log agent, if it has open tasks.
    History h;
    std::map<string, Live> live;
    bool on = false;
    int64_t since = 0;
    // Busy wins over blocked, blocked over waiting. Time in none of the three is unknown, and so is any time not recorded.
    auto record = [&](int64_t until) {
        if (on && until > since) {
            extend(h.on, since, until);
            for (auto& [row, l] : live) {
                Timeline& t = h.rows[row];
                const bool open = std::any_of(l.open.begin(), l.open.end(), [](auto& o) { return o.second; });
                if (!l.busy.empty()) extend(t.busy, since, until);
                else if (!l.pending.empty() || open) extend(t.blocked, since, until);
                else if (!l.open.empty()) extend(t.waiting, since, until);
                if (!l.open.empty()) extend(t.listed, since, until);
            }
        }
        since = until;
    };
    std::stable_sort(log.begin(), log.end(), [](auto& a, auto& b) { return a.time < b.time; });
    for (auto& x : log) {
        if (x.time > now) break;
        record(x.time);
        if (x.agent.empty()) {
            on = x.state == "on";
            if (on && !h.start) h.start = x.time;
            continue;
        }
        if (x.session.empty() && x.state != "closed") {
            auto& list = h.lists[x.agent.substr(0, x.agent.find('|'))];
            const bool has = x.state == "tasks";
            if (list.empty() || list.back().second != has) list.push_back({x.time, has});
        }
        const auto row = rowOf.find(x.agent);
        if (row == rowOf.end()) continue;
        Live& l = live[row->second];
        Timeline& t = h.rows[row->second];
        if (x.session.empty()) {
            if (x.state == "closed") t.closed.insert(t.closed.end(), x.tasks.size(), x.time);
            else if (x.state == "tasks") l.open[x.agent] = !x.tasks.empty();
            else l.open.erase(x.agent);
            continue;
        }
        Visit& v = t.sessions.try_emplace(x.session, Visit{x.time, x.time}).first->second;
        v.to = x.time;
        if (x.state == "turn") { t.turns.push_back(v.turn = x.time); continue; }
        const bool running = x.state == "busy" || x.state == "blocked";
        if (running && !v.running) v.began = x.time;
        if (!running && v.running && v.turn < v.began) t.silent.push_back(x.time);
        v.running = running;
        l.busy.erase(x.session); l.pending.erase(x.session);
        if (running) (x.state == "busy" ? l.busy : l.pending).insert(x.session);
    }
    record(now);
    for (auto& [row, t] : h.rows) for (auto& [id, v] : t.sessions) if (v.running) v.to = now;
    return h;
}

// The last session that ended before the agent's current one. With no activity today, its last finished one.
static const Visit* previousSession(const Timeline& t, int64_t midnight) {
    const Visit *current = nullptr, *best = nullptr;
    for (auto& [id, v] : t.sessions) if (v.to >= midnight && (!current || v.from > current->from)) current = &v;
    for (auto& [id, v] : t.sessions)
        if (&v != current && !v.running && (!current || v.to <= current->from) && (!best || v.to > best->to)) best = &v;
    return best;
}

// ---------- The page ----------
static string lower(string s) { for (char& c : s) c = char(std::tolower((unsigned char)c)); return s; }
static string roleKey(string role) {   // As the watcher writes it.
    for (char& c : role) c = c == '-' ? ' ' : char(std::tolower((unsigned char)c));
    const size_t a = role.find_first_not_of(' ');
    return a == string::npos ? "" : role.substr(a, role.find_last_not_of(' ') - a + 1);
}

static const char* const helpers = "Unassigned helpers";
struct Who { StatsRow row; string id; bool claude = false, codex = false; };   // id: the row's key in History.

// One row per agent the floor knows, plus each persona's own. Fills rowOf: from the log's agent to the row's id.
static vector<Who> everyone(const Snapshot& s, std::map<string, string>& rowOf) {
    vector<RosterEntry> roster;
    std::map<string, string> personas;
    std::set<string> apps;
    for (auto& p : s.projects) {
        roster.insert(roster.end(), p.roster.begin(), p.roster.end());
        for (auto& x : p.board.promotions) if (!x.persona.empty()) personas[roleKey(x.persona)] = x.persona;
    }
    for (auto& x : s.sessions) apps.insert(x.workspace);
    std::map<string, Who> found;
    for (auto& app : apps)
        for (auto& a : groupAgents(s, app, false, 0))
            for (auto* m : a.members) {
                auto persona = personas.find(roleKey(m->name));
                if (persona == personas.end()) persona = personas.find(roleKey(m->role));
                const bool named = persona != personas.end(), helper = !named && teamFor(m->role, roster) == Team::UnassignedHelpers;
                const string key = app + "|" + (named ? persona->first : roleKey(m->role)), id = helper ? app + "|" : key;
                rowOf[key] = id;
                Who& w = found[id];
                if (w.id.empty()) { w.id = id; w.row.workspace = app; w.row.app = workspaceName(app); w.row.agent = named ? persona->second : helper ? helpers : a.name; }
                (m->provider == "codex" ? w.codex : w.claude) = true;
            }
    vector<Who> out;
    for (auto& [id, w] : found) {
        w.row.tool = !w.codex ? "Claude Code" : !w.claude ? "Codex" : "Claude Code and Codex";
        out.push_back(w);
    }
    auto order = [](const Who& w) { return std::tuple(w.row.app, w.row.workspace, w.row.agent == helpers, lower(w.row.agent)); };
    std::sort(out.begin(), out.end(), [&](auto& a, auto& b) { return order(a) < order(b); });
    return out;
}

StatsPage statsPage(const Snapshot& s, const vector<LogLine>& log, StatsWindow window, int64_t now, bool paused, const TIME_ZONE_INFORMATION* zone, bool starting) {
    StatsPage page;
    if (!s.updated) { page.empty = "Waiting for the first agent snapshot"; return page; }
    const bool today = window == StatsWindow::Today;
    const int64_t end = s.updated, midnight = localMidnight(now, zone);
    const string stopped = paused ? "Updates paused." : now - end >= 15000 && !starting ? "Disconnected." : "";   // 15 s, as in buildView.
    if (today && end < midnight) {
        page.notices.push_back((stopped.empty() ? "" : stopped + " ") + "The last update was " + momentText(end, zone) + ", so there are no figures for today yet.");
        page.empty = "No figures for today yet.";
        return page;
    }
    const int64_t shown = end / 60000 * 60000;   // Today ends at the minute shown, so the caption and the rows agree.
    page.caption = today ? "Midnight to " + clockText(localTime(end, zone)) + ", Montreal time (" + lengthText(shown - midnight) + ")"
                         : "Each agent's last session that ended before its current one";
    page.empty = "No agent activity recorded yet.";

    std::map<string, string> rowOf;
    vector<Who> agents = everyone(s, rowOf);
    // The log keeps each line as it was written, so one app can be spelled several ways in it.
    std::map<string, string> spellings, known;
    for (auto& x : s.sessions) spellings.emplace(appKey(x.workspace), x.workspace);
    vector<LogLine> lines = log;
    for (auto& line : lines) if (const size_t bar = line.agent.find('|'); bar != string::npos) {
        const auto [found, first] = known.try_emplace(line.agent.substr(0, bar));
        if (first) {
            const auto spelling = spellings.find(appKey(found->first));
            found->second = spelling == spellings.end() ? found->first : spelling->second;
        }
        line.agent.replace(0, bar, found->second);
    }
    History history = replay(std::move(lines), rowOf, end);
    std::set<string> listed;   // Apps with a known waiting time here.
    bool early = history.start > midnight;
    for (auto& who : agents) {
        StatsRow& r = who.row;
        const Timeline& t = history.rows[who.id];
        const Visit* session = today ? nullptr : previousSession(t, midnight);
        Span w = today ? Span{midnight, shown} : session ? Span{session->from, session->to} : Span{};
        r.from = w.from; r.to = w.to;
        if (w.to <= w.from) {
            for (auto& c : r.cells) c.share = "—";
            r.handled = "—";
            r.when = today ? "" : session ? "Session too short to measure" : "No previous session recorded";
            page.rows.push_back(r);
            continue;
        }
        if (!today) r.when = rangeText(w.from, w.to, zone) + " · " + lengthText(w.to - w.from);

        // Time-persistent, like an Arena resource's utilization: time in each state divided by the window.
        const int64_t whole = w.to - w.from, recorded = inside(history.on, w);
        r.spent = {inside(t.busy, w), inside(t.waiting, w), inside(t.blocked, w), 0};
        r.spent[3] = whole - r.spent[0] - r.spent[1] - r.spent[2];
        const bool list = inside(t.listed, w) > 0;
        if (list) listed.insert(r.workspace);
        const bool known[] = {recorded > 0, list, list || r.spent[2] > 0, true};
        for (int i = 0; i < 4; ++i) r.cells[i] = known[i] ? StatsCell{shareText(r.spent[i], whole), lengthText(r.spent[i])} : StatsCell{"—", ""};

        // A tally, like Arena's Number Out.
        const bool before = !history.start || w.from < history.start;
        early |= before && history.start;
        bool tasks = false;
        if (r.agent != helpers) for (auto& [time, has] : history.lists[r.workspace]) if (time <= w.from) tasks = has;
        int count = during(tasks ? t.closed : t.turns, w);
        if (tasks && session) {
            // A lead usually closes a task after the session ends: it counts until the agent's next session starts.
            int64_t next = INT64_MAX;
            for (auto& [id, v] : t.sessions) if (&v != session && v.from >= w.to) next = std::min(next, v.from);
            count += int(std::count_if(t.closed.begin(), t.closed.end(), [&](int64_t time) { return time > w.to && time < next; }));
        }
        // A zero is only known if something was recorded. For turns it must be the whole window, with no work ended unseen.
        const bool unsure = !count && (!recorded || (!tasks && (recorded < whole || during(t.silent, w))));
        r.handled = before || unsure ? "Not counted" : std::to_string(count) + (tasks ? " task" : " turn") + (count == 1 ? "" : "s");
        if (!before && !unsure && !tasks)
            page.footnote = "A turn is one finished agent reply, not a task. Unassigned helpers always count turns, because they own no tasks.";
        page.rows.push_back(r);
    }

    if (!history.start && !agents.empty()) page.notices.push_back("Recording has not started yet, so all time is unknown.");
    else if (history.start && early) page.notices.push_back("Recording started " + momentText(history.start, zone) + ". Time before that is unknown.");
    string last;
    for (auto& who : agents) {
        auto& list = history.lists[who.row.workspace];
        if (who.row.workspace == last || list.empty() || list.back().second || listed.count(who.row.workspace)) continue;
        last = who.row.workspace;
        page.notices.push_back("No task list for " + who.row.app + ", so its waiting and blocked time is unknown and it counts turns.");
    }
    if (!stopped.empty()) page.notices.push_back(stopped + " These figures stop at " + momentText(end, zone) + ".");
    return page;
}
