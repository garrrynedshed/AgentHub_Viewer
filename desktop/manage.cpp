#include "manage.hpp"
#include "waiting.hpp"
#include <algorithm>
#include <cctype>
#include <regex>
#include <set>

using std::string;
using std::to_string;
using std::vector;

static string lower(string s) { for (char& c : s) c = char(std::tolower((unsigned char)c)); return s; }
static bool isMust(const Requirement& r) { return lower(r.priority) == "must"; }
static bool isOpen(const Requirement& r) { return !r.proven || !r.remaining.empty(); }
static bool isDone(const Task& t) { return t.status == "complete"; }
static string percentage(int n, int of) {
    const int whole = int((100LL * n + of / 2) / of);
    if (n == 0 || n == of || (whole > 0 && whole < 100)) return to_string(whole) + "%";
    // Show tenths only where whole-number rounding would imply none or all.
    if (1000LL * n < of) return "<0.1%";
    if (1000LL * (of - n) < of) return ">99.9%";
    const int tenths = int((1000LL * n + of / 2) / of);
    return to_string(tenths / 10) + "." + to_string(tenths % 10) + "%";
}
static string join(const vector<string>& v, const char* gap, const string& none = "") {
    string out;
    for (auto& s : v) out += (out.empty() ? "" : gap) + s;
    return out.empty() ? none : out;
}
static string statusName(const string& s) {
    if (s == "active" || s == "in progress") return "In progress";
    string out = s;
    if (!out.empty()) out[0] = char(std::toupper((unsigned char)out[0]));
    return out;
}
string grouped(int64_t n) {
    string s = to_string(n);
    for (int i = int(s.size()) - 3; i > 0; i -= 3) s.insert(i, ",");
    return s;
}

// Named deliverables in the SimulationDev ledger, as in office.js. Other assignments keep their own titles.
static string deliverable(const Task& t) {
    static const vector<std::pair<const char*, std::regex>> known = {
        {"Build and verify the management dashboard", std::regex("^dashboard-")},
        {"Fit distributions and apply them to the simulation", std::regex("^fit-")},
        {"Review the simulation against the classroom example", std::regex("^roundtable-")},
        {"Design and build the animation placement tools", std::regex("^picker-")},
        {"Show how individual entities move during playback", std::regex("^(travel|trace|motion|scene|publish-animation)$")},
        {"Design and build the animation floor-plan editor", std::regex("^r8-floor-plan-(design|native)$")},
        {"Compare alternative emergency department layouts", std::regex("^r8-(layout-alternatives-design|native-layout-alternatives|saved-ed-alternatives|indu421-layout-optimization|ed-layout-optimization-test)$")},
        {"Model and test emergency department capacity and shifts", std::regex("^r8-ed-(patient-paths|capacity-shifts|five-year-test)$")},
        {"Compare hourly staffing and patient wait times", std::regex("^r5-hourly-")}};
    for (auto& [title, pattern] : known) if (std::regex_search(t.id, pattern)) return title;
    return t.title;
}

static string requirementWork(const Requirement& r, const Snapshot& s, const string& workspace, const std::function<string(int64_t)>& when) {
    string out = "Remaining milestones: " + join(r.remaining, " · ", "All scored milestones recorded.") + "\n\nAgent contributions";
    const std::regex mention("\\b" + r.id + "\\b", std::regex::icase);
    bool found = false;
    for (auto& a : s.sessions) {
        if (a.workspace != workspace) continue;
        vector<const Turn*> turns;
        for (auto& t : a.history) if (std::find(t.requirements.begin(), t.requirements.end(), r.id) != t.requirements.end()) turns.push_back(&t);
        bool current = a.active && (std::find(a.references.begin(), a.references.end(), r.id) != a.references.end() || std::regex_search(a.task, mention));
        if (turns.empty() && !current) continue;
        found = true;
        out += "\n\n" + a.label() + " · " + a.role;
        if (current) out += "\nLatest open assignment: " + a.task;
        for (auto t = turns.rbegin(); t != turns.rend(); ++t)
            out += "\n" + when((*t)->time) + " · " + (*t)->task + "\n    " + ((*t)->summary.empty() ? "Completed turn; no outcome recorded." : (*t)->summary);
    }
    return found ? out : out + "\nNo recorded agent work explicitly references this requirement.";
}

Management buildManagement(const Snapshot& s, int64_t now, const std::function<string(int64_t)>& when) {
    Management m;
    const bool fresh = now - s.updated < 15000;
    const Dashboard& d = s.dashboard;
    m.primary = workspaceName(s.primary);
    m.workspaces = {{"Workspace", "Working now", "Open must-haves", "Agent questions"}, {2, 3, 3, 2}};
    m.git = {{"Workspace", "Branch", "Push status", "Changed files", "Last check"}, {2, 1.5f, 3, 1.2f, 1.5f}};
    m.groups = {{"Assignment", "Workspace", "Agents", "Complete"}, {4, 1.6f, 2, 1}, "No assignments recorded."};
    m.agents = {{"Agent", "Workspace", "Completed / assigned"}, {1.5f, 1.8f, 4}, "No task ledger available.", 2};
    m.requirements = {{"ID", "Workspace", "Requirement", "Priority", "Acceptance test", "Remaining work"}, {.8f, 1.6f, 3.2f, 1, 1.1f, 3}, "Requirements register unavailable."};
    m.unmet = m.requirements;
    m.usage = {{"Agent", "Role", "Completed / assigned", "Recorded AI tokens"}, {1.5f, 2, 3, 1.5f}, "Task ledger unavailable.", 2};
    m.directory = {{"Workspace", "Agent", "Status", "Current work", "Completed turns"}, {1.7f, 1.5f, 1.5f, 4, 1.2f}};
    m.summaries = {{"Workspace", "Agent / session", "Latest assignment", "Turns", "Stopped", "Latest completed turn"}, {1.5f, 1.6f, 3, .6f, .7f, 4}};
    m.deliveries = {{"Date", "Delivery", "Customer review"}, {1, 4, 2}};
    m.activity = {{"Time", "Workspace", "Activity"}, {1.2f, 1.6f, 6}, "No recorded activity for this selection."};

    struct Owner { string path, name; vector<Task> tasks; int done = 0; };
    vector<Owner> owners;
    vector<string> noLedger;
    std::set<std::pair<string, string>> roles;
    vector<std::pair<int64_t, Row>> feed;
    int total = 0, done = 0, mustCount = 0, mustOpen = 0, mustUnproven = 0;
    for (auto& p : s.projects) {
        const string name = workspaceName(p.path);
        vector<string> working, waiting, open;
        for (auto& a : groupAgents(s, p.path, fresh, now)) {
            vector<string> tasks;
            for (auto* x : a.working) tasks.push_back(x->task);
            if (!tasks.empty()) working.push_back(a.name);
            for (auto* x : a.requests) waiting.push_back(x->name + (x->request.kind == "approval" ? " · approval" : " · input"));
            roles.insert({a.id, a.name});
            m.directory.rows.push_back({{name, a.name, a.status, join(tasks, " · ", "—"), to_string(a.history.size())}});
        }
        for (auto& r : p.requirements) {
            Row row{{r.id, name, r.title, r.priority, r.proven ? "Passed" : "Pending", join(r.remaining, " · ", "No open milestones recorded")}, "req/" + p.path + "/" + r.id, requirementWork(r, s, p.path, when)};
            m.requirements.rows.push_back(row);
            if (!isMust(r)) continue;
            ++mustCount;
            mustUnproven += !r.proven;
            if (isOpen(r)) { ++mustOpen; m.unmet.rows.push_back(row); open.push_back(r.id); }
        }
        m.workspaces.rows.push_back({{name, join(working, ", ", fresh ? "No recent activity" : "Disconnected"),
            p.requirements.empty() ? "No requirements register" : join(open, ", ", "None"), join(waiting, ", ", "None recorded")}});
        m.git.rows.push_back({{name, p.git.branch.empty() ? "—" : p.git.branch, p.git.known ? p.git.status : "Waiting for check",
            p.git.changes < 0 ? "—" : to_string(p.git.changes), p.git.known ? when(p.git.checked) : "—"}});

        struct Group { string title; vector<Task> tasks; };
        vector<Group> groups;
        for (auto& t : p.tasks) {
            string title = !t.sharedTask.empty() ? t.sharedTask : p.path == s.primary ? deliverable(t) : t.title;
            auto g = std::find_if(groups.begin(), groups.end(), [&](auto& x) { return x.title == title; });
            if (g == groups.end()) g = groups.insert(g, {title, {}});
            g->tasks.push_back(t);
            auto o = std::find_if(owners.begin(), owners.end(), [&](auto& x) { return x.path == p.path && x.name == t.owner; });
            if (o == owners.end()) o = owners.insert(o, {p.path, t.owner, {}});
            o->tasks.push_back(t);
            o->done += isDone(t);
            ++total;
            done += isDone(t);
        }
        if (!p.hasLedger) noLedger.push_back(name);
        // Without a ledger, show what each open session was last asked to do.
        if (p.tasks.empty()) for (auto& a : s.sessions)
            if (a.workspace == p.path && a.active && a.task != "Assignment details unavailable") {
                Task t;
                t.owner = a.name; t.title = a.task; t.status = "Last recorded assignment";
                groups.push_back({a.task, {t}});
            }
        for (auto& g : groups) {
            vector<string> people, lines;
            vector<Row::Line> places;
            for (auto& t : g.tasks) {
                if (std::find(people.begin(), people.end(), t.owner) == people.end()) people.push_back(t.owner);
                lines.push_back(t.owner + " · " + t.title + " · " + statusName(t.status));
                places.push_back({t.id, places.empty() ? 0 : places.back().at + places.back().size + 1, lines.back().size()});
            }
            auto finished = std::count_if(g.tasks.begin(), g.tasks.end(), isDone);
            Row row{{g.title, name, join(people, ", "), to_string(finished) + " / " + to_string(g.tasks.size())}, "group/" + p.path + "/" + g.title, join(lines, "\n")};
            row.part = finished == (long long)g.tasks.size();
            row.tasks = places;
            m.groups.rows.push_back(row);
        }
        for (auto& e : activity(s, p.path)) {
            Row row{{when(e.time), name, e.note}};
            for (auto* x : e.people) row.tags.push_back(lower(x->role));
            feed.push_back({e.time, row});
        }
    }
    std::stable_sort(m.groups.rows.begin(), m.groups.rows.end(), [](auto& l, auto& r) { return l.part < r.part; });
    std::stable_sort(feed.begin(), feed.end(), [](auto& l, auto& r) { return l.first > r.first; });
    for (auto& f : feed) m.activity.rows.push_back(std::move(f.second));
    m.roles.assign(roles.begin(), roles.end());

    size_t most = 1;
    for (auto& o : owners) most = std::max(most, o.tasks.size());
    std::stable_sort(owners.begin(), owners.end(), [](auto& l, auto& r) { return l.done > r.done; });
    auto tokensFor = [&](const string& owner) -> int64_t { for (auto& t : d.tokens) if (t.named && t.owner == owner) return t.total; return -1; };
    for (auto& o : owners) {
        vector<string> lines;
        if (o.path == s.primary && tokensFor(o.name) >= 0) lines.push_back("Agent total: " + grouped(tokensFor(o.name)) + " tokens");
        for (auto& a : s.sessions)
            if (fresh && a.active && now - a.time < 120000 && a.workspace == o.path && lower(a.name) == lower(o.name)) lines.push_back("Working now: " + a.task);
        for (auto& t : o.tasks) lines.push_back(statusName(t.status) + " · " + t.title + (t.tokens >= 0 ? " · " + grouped(t.tokens) + " task tokens" : ""));
        Row row{{o.name, workspaceName(o.path), to_string(o.done) + " / " + to_string(o.tasks.size())}, "owner/" + o.path + "/" + o.name, join(lines, "\n")};
        row.part = float(o.done) / most;
        row.whole = float(o.tasks.size()) / most;
        m.agents.rows.push_back(row);
    }
    m.completed = total ? float(done) / total : 0;
    m.completion = total ? percentage(done, total) + " of assignments complete · " + to_string(done) + " complete, " + to_string(total - done) + " open" : "No assignments recorded";
    m.ledgerNote = "Counts use recorded task ledgers." + (noLedger.empty() ? "" : " No ledger available for " + join(noLedger, ", ") + ".");
    m.scopeSummary = m.requirements.rows.empty() ? "Requirements register unavailable." : to_string(mustOpen) + " of " + to_string(mustCount) +
        " must-have requirements have open milestones. " + to_string(mustUnproven) + " await acceptance-test evidence.";
    if (!m.requirements.rows.empty()) m.unmet.empty = "No unmet must-have requirements.";

    // Overview uses only the primary app, even when another floor is selected.
    int must = 0, atGate = 0, proven = 0, review = 0;
    vector<string> lowest;
    for (auto& r : s.requirements) if (isMust(r)) {
        ++must;
        if (r.score == s.confidence) lowest.push_back(r.id);
        proven += r.proven;
        atGate += d.gate >= 0 && r.score >= d.gate && lower(r.blocker) == "none";
    }
    for (auto& x : s.deliveries) {
        review += awaitsCustomer(x.status);   // R15: the same rule as the Waiting on you list, so the two agree.
        m.deliveries.rows.push_back({{x.date, x.title, x.status}});
    }
    const Project* primary = nullptr;
    for (auto& p : s.projects) if (p.path == s.primary) primary = &p;
    const vector<Task> noTasks;
    const auto& tasks = primary ? primary->tasks : noTasks;
    const int finished = int(std::count_if(tasks.begin(), tasks.end(), isDone));
    auto unreadable = [&](const string& file) {
        return primary && std::any_of(primary->unreadable.begin(), primary->unreadable.end(),
            [&](const string& issue) { return issue.starts_with(file); });
    };
    auto listProblem = [&](const string& name, const string& path) {
        const string file = workspaceName(path) + ": ";
        for (auto& issue : d.issues) if (issue.starts_with(file)) {
            if (issue == file + "Empty requirements table.") return name + " is empty.";
            if (issue.starts_with(file + "Cannot find path")) return name + " is missing.";
            return name + " could not be read.";
        }
        if (unreadable(path)) return name + " could not be read.";
        return name + " is missing, empty or could not be read.";
    };
    const string noMust = s.requirements.empty() ? listProblem("The requirements list", "project/requirements.md")
                                                : "No requirement is marked Must.";
    if (!must || s.confidence < 0 || lowest.empty()) {
        m.metrics.push_back({"Project confidence", "—", !must ? noMust : "The lowest must-have score is unavailable."});
    } else {
        const auto count = lowest.size();
        if (count > 3) lowest.resize(3);
        string ids = join(lowest, ", ");
        if (count > 3) ids += " and " + to_string(count - 3) + " more";
        m.metrics.push_back({"Project confidence", to_string(s.confidence) + " / 100",
            string("Points for the lowest-scoring ") + (count == 1 ? "must-have, " : "must-haves, ") + ids +
            ". This score does not predict success.", s.confidence / 100.f});
    }
    auto ratio = [&](const string& title, int n, int of, const string& detail) {
        if (!of || n < 0) {
            m.metrics.push_back({title, "—", detail});
            return;
        }
        m.metrics.push_back({title, percentage(n, of), to_string(n) + " of " + to_string(of) + detail, float(n) / of});
    };
    ratio("Must-haves ready to build", d.gate < 0 ? -1 : atGate, must,
        !must ? noMust : d.gate < 0 ? "The points needed to start building are unavailable." :
        string(atGate == 1 ? " has " : " have ") + to_string(d.gate) + " points or more and no blocker." +
        (atGate ? " Some may already be built." : ""));
    ratio("Must-haves with a passed test", proven, must, !must ? noMust : " recorded as passed. Your acceptance is separate.");
    ratio("Assignments complete", finished, int(tasks.size()), !tasks.empty() ? " marked complete. Big and small count the same." :
        primary && primary->hasLedger ? "No assignments are listed yet." : listProblem("The assignment list", "dashboard/tasks.json"));
    string deliveries = s.deliveries.empty() ? (unreadable("project/log.md") ? "The delivery records could not be read." : "No delivery records found.") :
        to_string(review) + " of " + to_string(s.deliveries.size()) + (s.deliveries.size() == 1 ? " delivery" : " deliveries") +
        " awaiting your review.";
    m.metrics.push_back({"Deliveries waiting for you", s.deliveries.empty() ? "—" : to_string(review),
        deliveries + " For questions, ideas and other apps, see Waiting on you above."});

    // AI usage.
    std::set<string> names;
    for (auto& t : tasks) if (!t.owner.empty()) names.insert(t.owner);
    int64_t sum = 0, loose = -1;
    bool measured = false, hasLoose = false;
    for (auto& t : d.tokens) {
        if (t.named) names.insert(t.owner); else { hasLoose = true; loose = t.total; }
        if (t.total >= 0) { sum += t.total; measured = true; }
    }
    int unknown = 0;
    size_t widest = 1;
    for (auto& n : names) widest = std::max<size_t>(widest, std::count_if(tasks.begin(), tasks.end(), [&](auto& t) { return t.owner == n; }));
    for (auto& n : names) {
        int assigned = 0, complete = 0;
        string role = "—";
        for (auto& t : tasks) if (t.owner == n) { if (!assigned++ && !t.role.empty()) role = t.role; complete += isDone(t); }
        int64_t used = tokensFor(n);
        unknown += used < 0;
        Row row{{n, role, tasks.empty() ? "Unknown" : to_string(complete) + " / " + to_string(assigned), used < 0 ? "Unknown" : grouped(used)}};
        row.part = float(complete) / widest;
        row.whole = float(assigned) / widest;
        m.usage.rows.push_back(row);
    }
    if (hasLoose) m.usage.rows.push_back({{"Unattributed", "—", "—", loose < 0 ? "Unknown" : grouped(loose)}});
    m.taskScope = d.scope.empty() ? "Task ledger unavailable." : d.scope;
    m.tokenTotal = measured ? grouped(sum) : "Unknown";
    m.tokenCoverage = "Snapshot " + (d.asOf ? when(d.asOf) : "unavailable") + " · " + to_string(unknown) + " of " + to_string(names.size()) + " named agents have unknown usage. " + d.coverage;
    m.issues = join(d.issues, " ");

    for (auto& a : s.sessions)
        m.summaries.rows.push_back({{workspaceName(a.workspace), a.label(), a.task, a.completed < 0 ? "—" : to_string(a.completed), a.stopped < 0 ? "—" : to_string(a.stopped), a.lastResult.empty() ? "No summary recorded" : a.lastResult}});
    return m;
}
