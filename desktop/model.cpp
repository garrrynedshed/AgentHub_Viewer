#include "model.hpp"
#include "lounge.hpp"
#include "json.hpp"
#include "run_stats.hpp"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <set>

using std::string;
using std::vector;

static const char* const noDetails = "Assignment details unavailable";

static string lower(string s) { for (char& c : s) c = char(std::tolower((unsigned char)c)); return s; }
static bool has(const string& s, const char* part) { return s.find(part) != string::npos; }
static bool starts(const string& s, const char* prefix) { return s.rfind(prefix, 0) == 0; }
static string capital(string s) { if (!s.empty()) s[0] = char(std::toupper((unsigned char)s[0])); return s; }

static string shortWorkSummary(const string& raw) {
    string text = plainText(raw);
    const string normalized = lower(text);
    if (normalized == "unknown" || normalized == "unknown task") return {};
    const auto sentence = text.find_first_of(".!?");
    if (sentence != string::npos && sentence >= 15 &&
        (sentence + 1 == text.size() || text[sentence + 1] == ' '))
        text.resize(sentence + 1);
    constexpr size_t limit = 112;
    if (text.size() > limit) {
        auto cut = text.rfind(' ', limit);
        if (cut == string::npos || cut < limit / 2) {
            cut = limit;
            while ((static_cast<unsigned char>(text[cut]) & 0xc0) == 0x80) --cut;
        }
        text = text.substr(0, cut) + "…";
    }
    return text;
}

int64_t parseTime(const string& t, bool strict) {
    int y, mo, d, h, mi, s, used = 0;
    if (std::sscanf(t.c_str(), "%4d-%2d-%2dT%2d:%2d:%2d%n", &y, &mo, &d, &h, &mi, &s, &used) != 6) return 0;
    size_t i = used;
    int ms = 0;
    if (i < t.size() && t[i] == '.') {
        int scale = 100;
        for (++i; i < t.size() && std::isdigit((unsigned char)t[i]); ++i, scale /= 10) ms += (t[i] - '0') * scale;
    }
    int oh = 0, om = 0, sign = 0;
    if (i < t.size() && (t[i] == '+' || t[i] == '-') && std::sscanf(t.c_str() + i + 1, "%2d:%2d", &oh, &om) == 2) sign = t[i] == '+' ? 1 : -1;
    if (strict) {
        using namespace std::chrono;
        if (used != 19 || !(year(y)/month(mo)/day(d)).ok() || h < 0 || h > 23 || mi < 0 || mi > 59 || s < 0 || s > 59 ||
            t[i-1] == '.' || (sign ? i+6 != t.size() || oh < 0 || oh > 14 || om < 0 || om > 59 : t.substr(i) != "Z")) return 0;
    }
    // Days since 1970 in the Gregorian calendar.
    int64_t yy = y - (mo <= 2), era = yy / 400, yoe = yy - era * 400;
    int64_t doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int64_t days = era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
    return ((days * 24 + h) * 60 + mi - sign * (oh * 60 + om)) * 60000 + s * 1000 + ms;
}

// Drops encrypted message bodies and Markdown marks, and joins everything on one line.
string plainText(const string& raw) {
    string out;
    for (size_t i = 0; i < raw.size();) {
        if (raw.compare(i, 5, "gAAAA") == 0) {
            while (i < raw.size() && (std::isalnum((unsigned char)raw[i]) || raw[i] == '_' || raw[i] == '=' || raw[i] == '-')) ++i;
            continue;
        }
        if (raw.compare(i, 2, "](") == 0) {  // [label](address) keeps the label.
            size_t open = out.rfind('[');
            if (open != string::npos) {
                out.erase(open, 1);
                size_t end = raw.find(')', i);
                i = end == string::npos ? raw.size() : end + 1;
                continue;
            }
        }
        if (raw.compare(i, 2, "**") == 0) { i += 2; continue; }
        if (raw[i] == '`') { ++i; continue; }
        if (std::isspace((unsigned char)raw[i])) { if (!out.empty() && out.back() != ' ') out += ' '; ++i; continue; }
        out += raw[i++];
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    string low = lower(out);
    if (starts(low, "awaiting a recorded assignment") || starts(low, "please implement the plan")) return "";
    if (starts(out, "<") && out.find('>') != string::npos && out.find('>') > 1) return "";
    if (starts(low, "please ")) out.erase(0, 7);
    return capital(out);
}

string workspaceName(const string& path) { return path.substr(path.find_last_of("\\/") + 1); }

string Session::label() const {
    bool claude = provider == "claude" || (provider.empty() && starts(id, "agent-"));
    return name + " · " + (claude ? "Claude Code" : "Codex") + " · " + id.substr(id.size() > 6 ? id.size() - 6 : 0);
}
bool Session::codex() const {
    return provider != "claude" && id.size() == 36 && std::all_of(id.begin(), id.end(), [](unsigned char c) { return std::isxdigit(c) || c == '-'; });
}

// Claude Code logs nothing while it thinks or runs a long command, so a quiet Claude agent gets longer.
// shortcut: a Claude chat that is closed mid-turn also counts for up to 15 minutes, until its log records the close.
bool workingNow(const Session& x, int64_t now) {
    return x.active && now - x.time < (x.provider == "claude" ? 15 : 2) * 60000;
}

string Session::replyText(int64_t updated) const {
    if (!updated || !active || !request.text.empty() || !request.kind.empty() || request.since ||
        state == "finished" || state == "stopped" || action == "Turn completed" || action == "Turn stopped") return {};
    if (replyLead) return "No time shown for leads because it would include waiting for helpers.";
    if (provider != "codex" || state != "working" || id.empty() || parent.empty() || replyStart <= 0 ||
        replyStart > time || time > updated || updated - time >= 15 * 60000) return "Start of this reply not recorded.";
    const auto minutes = (updated - replyStart) / 60000;
    return "On this reply for " + (minutes ? lengthText(minutes * 60000) : string("less than 1 min")) +
        (replyWaited ? ", including waiting for your answer." : ".");
}

string Session::statusText(bool fresh, bool working) const {
    if (!fresh) return "Activity feed disconnected";
    if (!request.text.empty()) return request.kind == "approval" ? "Waiting for your approval" : "Waiting for your answer";
    if (state == "finished" || action == "Turn completed") return "Finished the last turn";
    if (state == "stopped" || action == "Turn stopped") return "The last turn was stopped";
    if (working) return "Working on this assignment";
    if (active) return "No recent activity on this assignment";
    return "No active turn recorded";
}

// Splits on anything outside letters, digits, "_" and "-".
static vector<string> words(const string& s) {
    vector<string> out(1);
    for (char c : s)
        if (std::isalnum((unsigned char)c) || c == '_' || c == '-') out.back() += c;
        else if (!out.back().empty()) out.emplace_back();
    if (out.back().empty()) out.pop_back();
    return out;
}

// Scores arrive as numbers or as text, depending on which register was read.
static int64_t whole(const Json& v, int64_t none = -1) {
    return v.type == Json::Number ? int64_t(v.number) : v.str().empty() ? none : std::strtoll(v.str().c_str(), nullptr, 10);
}
static vector<string> strings(const Json& v) {
    vector<string> out;
    if (!v.str().empty()) out.push_back(v.str());
    for (auto& x : v.array) out.push_back(x.str());
    return out;
}
static vector<Requirement> readRequirements(const Json& list) {
    vector<Requirement> out;
    for (auto* r : list.items())
        out.push_back({(*r)["id"].str(), (*r)["title"].str(), (*r)["proven"].truthy(), (*r)["priority"].str(), (*r)["blocker"].str(), int(whole((*r)["score"], 0)), strings((*r)["remaining"])});
    return out;
}

Snapshot readSnapshot(const string& file) {
    size_t a = file.find('{'), b = file.rfind('}');
    if (a == string::npos || b == string::npos || b < a) throw std::runtime_error("Snapshot is empty");
    const Json root = Json::parse(file.substr(a, b - a + 1));
    Snapshot s;
    s.updated = parseTime(root["updated"].str());
    // Every folder gets one spelling, so everything below can compare them as they are. The watcher's own apps come first, so theirs is used.
    std::map<string, string> spellings;
    auto app = [&](string path) {
        while (path.size() > 1 && (path.back() == '/' || path.back() == '\\')) path.pop_back();
        return path.empty() ? path : spellings.try_emplace(appKey(path), path).first->second;
    };
    s.primary = app(root["primaryWorkspace"].str());
    s.requirements = readRequirements(root["requirements"]);
    s.confidence = int(whole(root["confidence"]));
    s.waitingVersion = int(whole(root["waitingVersion"], 0));
    for (auto* x : root["deliveries"].items()) s.deliveries.push_back({(*x)["date"].str(), (*x)["title"].str(), (*x)["status"].str()});
    const Json& board = root["dashboard"];
    s.dashboard = {board["scope"].str(), board["coverage"].str(), strings(board["issues"]), {}, parseTime(board["asOfUtc"].str()), int(whole(board["gate"]))};
    for (auto* x : board["tokens"].items()) s.dashboard.tokens.push_back({(*x)["owner"].str(), (*x)["owner"].type == Json::String, whole((*x)["total"])});
    for (auto* p : root["portfolio"].items()) {
        Project project;
        project.path = app((*p)["path"].str());
        // An older watcher lists a folder once for each way a session spelled it.
        if (std::any_of(s.projects.begin(), s.projects.end(), [&](auto& x) { return x.path == project.path; })) continue;
        project.requirements = readRequirements((*p)["requirements"]);
        project.hasLedger = (*p)["hasLedger"].truthy();
        for (auto* t : (*p)["tasks"].items())
            project.tasks.push_back({(*t)["id"].str(), (*t)["owner"].str(), (*t)["title"].str(), (*t)["status"].str(), (*t)["role"].str(), (*t)["sharedTask"].str(), whole((*t)["tokensUsed"]), (*t)["handoff"]["idea"].str(), (*t)["handoff"]["requirement"].str(), (*t)["evidence"].str()});
        const Json& g = (*p)["git"];
        if (g.type == Json::Object)
            project.git = {true, g["branch"].str(), g["status"].str(), g["changes"].type == Json::Number ? int(g["changes"].number) : -1, parseTime(g["checked"].str())};
        const Json& board = (*p)["board"];
        std::vector<BoardFile> files;
        for (auto* f : board["files"].items()) files.push_back({(*f)["name"].str(), (*f)["text"].str(), (*f)["pm"].truthy()});
        project.board = readBoard(files, strings(board["problems"]), board["present"].truthy());
        for (auto* r : (*p)["roster"].items()) project.roster.push_back({project.path, (*r)["tool"].str(), (*r)["role"].str(), (*r)["file"].str()});
        for (auto* x : (*p)["deliveries"].items()) {
            Delivery d{(*x)["date"].str(), (*x)["title"].str(), (*x)["status"].str(), int((*x)["line"].number)};
            for (auto* q : (*x)["parts"].items())
                d.parts.push_back({(*q)["kind"].str(), (*q)["id"].str(), (*q)["text"].str(), (*q)["file"].str(),
                    (*q)["state"].str(), (*q)["note"].str(), int((*q)["line"].number)});
            project.deliveries.push_back(std::move(d));
        }
        project.openQuestions = strings((*p)["openQuestions"]);
        project.unreadable = strings((*p)["unreadable"]);
        s.projects.push_back(project);
    }
    for (auto& p : s.projects) {
        for (auto& x : p.board.promotions) x.workspace = app(x.workspace);
        for (auto& x : p.board.offices) x.workspace = app(x.workspace);
        for (auto& x : p.board.ideas) { x.app = app(x.app); x.poster.workspace = app(x.poster.workspace); }
    }
    std::set<std::pair<string, string>> seen;   // It also read that folder's Claude sessions once for each.
    for (auto* e : root["events"].items())
        s.events.push_back({parseTime((*e)["time"].str()), (*e)["actor"].str(), (*e)["peer"].str(), plainText((*e)["sharedTask"].str()), (*e)["delegation"].truthy()});
    std::set<string> parents;
    for (auto* j : root["agents"].items()) {
        const Json& v = *j;
        Session x;
        x.id = v["id"].str(); x.role = v["role"].str(); x.name = v["name"].str();
        if (x.role.empty()) x.role = "Agent";
        // Codex picks nicknames at random, so one that matches a promoted agent's name is not that agent.
        if (personaFor(s, x.name) && lower(x.name) != lower(x.role)) x.name.clear();
        if (x.name.empty()) x.name = x.role;
        x.workspace = v["workspace"].str().empty() ? s.primary : app(v["workspace"].str());
        if (!x.id.empty() && !seen.insert({x.workspace, x.id}).second) continue;
        x.parent = v["parent"].str(); x.parentSession = v["parentSession"].str();
        x.provider = v["provider"].str(); x.state = v["state"].str();
        x.active = v["active"].truthy();
        x.time = parseTime(v["time"].str()); x.handoff = parseTime(v["handoff"].str());
        x.request = {v["request"]["kind"].str(), v["request"]["text"].str(), parseTime(v["request"]["since"].str())};
        const auto& parent = x.parent.empty() ? x.parentSession : x.parent;
        x.replyLead = parent.empty() || parent == x.id || v["replyTiming"].str() == "lead";
        if (!parent.empty() && parent != x.id) parents.insert(parent);
        if (x.provider == "codex" && v["replyTiming"].str() == "recorded" && v["replyWaited"].type == Json::Bool) {
            x.replyStart = parseTime(v["replyStart"].str(), true);
            x.replyWaited = v["replyWaited"].boolean;
        }

        const vector<Task>* tasks = nullptr;
        for (auto& p : s.projects) if (p.path == x.workspace) tasks = &p.tasks;
        // An assignment that names exactly one ledger task is shown by that task's title.
        auto title = [&](const string& raw) {
            string text = plainText(raw);
            if (lower(text) == "unknown" || lower(text) == "unknown task") return string{};
            const Task* match = nullptr;
            int count = 0;
            if (tasks) {
                auto w = words(text);
                for (auto& t : *tasks) if (!t.id.empty() && std::find(w.begin(), w.end(), t.id) != w.end()) { match = &t; ++count; }
            }
            return count == 1 ? match->title : text;
        };
        x.task = title(v["task"].str());
        x.action = plainText(v["action"].str());
        if (x.task.empty()) {
            string owner = x.name == "Project lead" ? "pm" : lower(x.name);
            if (tasks) for (auto& t : *tasks)
                if (lower(t.owner) == owner && (t.status == "active" || t.status == "in progress"))
                    x.task += (x.task.empty() ? "Assigned in project ledger: " : " · ") + t.title;
            if (x.task.empty()) {
                if (x.active) {
                    x.task = shortWorkSummary(v["progress"].str());
                    if (x.task.empty() && !x.request.text.empty()) x.task = "Waiting for your response";
                    if (x.task.empty()) x.task = shortWorkSummary(x.action);
                    if (x.task.empty()) x.task = "Working, task title not recorded";
                } else x.task = noDetails;
            }
        }
        x.firstTask = title(v["firstTask"].str());
        x.lastResult = plainText(v["lastResult"].str());
        x.references = strings(v["references"]);
        x.skills = strings(v["skills"]);
        x.skillFiles = strings(v["skillFiles"]);
        x.completed = int(whole(v["completed"]));
        x.stopped = int(whole(v["stopped"]));
        for (auto* h : v["history"].items()) {
            Turn t;
            t.task = title((*h)["task"].str());
            if (t.task.empty()) t.task = noDetails;
            t.summary = plainText((*h)["summary"].str());
            t.time = parseTime((*h)["time"].str());
            t.session = x.label();
            // The watcher's depth limit turns this list into one "R1 R2" string.
            t.requirements = words((*h)["requirements"].str());
            for (auto& r : (*h)["requirements"].array) t.requirements.push_back(r.str());
            x.history.push_back(t);
        }
        s.sessions.push_back(x);
    }
    for (auto& x : s.sessions) if (parents.count(x.id)) x.replyLead = true;
    return s;
}

static int roomFor(const string& role) {
    return has(role, "lead") || has(role, "manager") ? 0 : has(role, "design") ? 1 : has(role, "programm") ? 2 : has(role, "student") ? 3 : 5;
}

static string spaced(string role) { std::replace(role.begin(), role.end(), '-', ' '); return capital(role); }

static string titleOf(const Snapshot& s, const string& role, const string& workspace) {
    if (auto* p = personaFor(s, role)) {
        const string title = spaced(p->specialization);
        return lower(title) == lower(p->persona) ? p->persona : title;
    }
    auto* titled = titledPromotion(s, role, workspace);
    return titled ? titled->title : spaced(role);
}
static string nameOf(const Snapshot& s, const Session& x) {
    const auto* p = personaFor(s, x.role);
    if (p) return titleOf(s, x.role, x.workspace) == p->persona ? "" : p->persona;
    return lower(spaced(x.name)) == lower(spaced(x.role)) ? "" : x.name;
}
string titleAndName(const Snapshot& s, const Session& x) {
    const string name = nameOf(s, x);
    return titleOf(s, x.role, x.workspace) + (name.empty() ? "" : " " + name);
}

vector<Agent> groupAgents(const Snapshot& s, const string& workspace, bool fresh, int64_t now) {
    std::map<string, Agent> roles;
    for (auto& x : s.sessions) if (x.workspace == workspace) roles[lower(x.role)].members.push_back(&x);
    vector<Agent> out;
    for (auto& [role, a] : roles) {
        std::stable_sort(a.members.begin(), a.members.end(), [](auto* l, auto* r) { return l->time > r->time; });
        auto* persona = personaFor(s, role);
        a.id = role; a.title = titleOf(s, role, workspace); a.person = nameOf(s, *a.members[0]); a.number = employeeNumber(s, role);
        a.name = persona ? titleAndName(s, *a.members[0]) : titledPromotion(s, role, workspace) ? a.title : capital(role);
        a.badge = persona ? lower(persona->specialization) : role; a.room = roomFor(a.badge); a.time = a.members[0]->time;
        bool open = false, handoff = false;
        for (auto* m : a.members) {
            open |= m->active;
            if (fresh && workingNow(*m, now)) { a.working.push_back(m); handoff |= now - m->handoff < 30000; }
            if (!m->request.text.empty()) a.requests.push_back(m);
            for (auto& t : m->history) a.history.push_back(&t);
        }
        std::stable_sort(a.history.begin(), a.history.end(), [](auto* l, auto* r) { return l->time > r->time; });
        a.status = !fresh ? "Disconnected" : !a.requests.empty() ? "Awaiting response" : handoff ? "Collaborating" :
            !a.working.empty() ? "Working" : open ? "No recent activity" : "Idle";
        out.push_back(a);
    }
    std::stable_sort(out.begin(), out.end(), [](auto& l, auto& r) { return l.working.size() > r.working.size(); });
    return out;
}

vector<Record> activity(const Snapshot& s, const string& workspace) {
    std::map<string, const Session*> byId;
    for (auto& x : s.sessions) if (x.workspace == workspace) byId[x.id] = &x;
    auto find = [&](const string& id) { auto it = byId.find(id); return it == byId.end() ? nullptr : it->second; };
    vector<Record> out;
    for (auto& e : s.events) {
        const Session* actor = find(e.actor);
        if (!actor) continue;
        const Session* peer = find(e.peer);
        if (!peer && !e.peer.empty())
            for (auto& x : s.sessions) if (x.workspace == workspace && lower(x.name) == lower(e.peer)) { peer = &x; break; }
        if (e.peer == "/root" && !actor->parent.empty()) {
            peer = find(actor->parent);
            std::set<string> seen;
            while (peer && find(peer->parent) && seen.insert(peer->id).second) peer = find(peer->parent);
        }
        Record r;
        r.time = e.time;
        r.people.push_back(actor);
        if (peer) r.people.push_back(peer);
        r.shared = !e.sharedTask.empty() ? e.sharedTask : e.delegation ? actor->firstTask : "";
        r.note = e.delegation ? (peer ? peer->name : "Project lead") + " assigned work to " + actor->name
                              : actor->name + " sent an update" + (peer ? " to " + peer->name : "");
        if (!r.shared.empty()) r.note += " · " + r.shared;
        out.push_back(r);
    }
    for (auto& x : s.sessions) if (x.workspace == workspace)
        for (auto& t : x.history) out.push_back({t.time, x.name + " completed a turn · " + t.task, "", {&x}});
    std::stable_sort(out.begin(), out.end(), [](auto& l, auto& r) { return l.time > r.time; });
    return out;
}

View buildView(const Snapshot& s, const string& workspace, int64_t now) {
    View v;
    v.fresh = now - s.updated < 15000;
    std::set<string> paths;
    for (auto& x : s.sessions) paths.insert(x.workspace);
    paths.erase(s.primary);
    vector<string> ordered(paths.begin(), paths.end());
    if (!s.primary.empty()) ordered.insert(ordered.begin(), s.primary);
    if (ordered.empty()) return v;
    const auto selected = std::find_if(ordered.begin(), ordered.end(), [&](auto& path) { return appKey(path) == appKey(workspace); });
    const bool hasSelection = selected != ordered.end();
    v.workspace = hasSelection ? *selected : ordered[0];
    bool findActiveFloor = !hasSelection && v.fresh;

    for (auto& path : ordered) {
        auto agents = groupAgents(s, path, v.fresh, now);
        Floor f{path, workspaceName(path), {}};
        for (auto& a : agents) {
            if (!a.working.empty() || (v.fresh && !a.requests.empty())) f.active.push_back(a.name);
            if (!a.requests.empty()) v.waiting.push_back({path, a.id, a.name});
        }
        if (findActiveFloor && !f.active.empty()) {
            v.workspace = path;
            findActiveFloor = false;
        }
        v.floors.push_back(f);
        if (path == v.workspace) v.agents = std::move(agents);
    }
    if (v.fresh) {
        std::map<string, const Session*> sessions;
        for (const auto& session : s.sessions)
            if (!session.id.empty()) sessions.emplace(session.id, &session);

        std::map<string, Agent*> agents;
        for (auto& agent : v.agents) agents.emplace(agent.id, &agent);
        auto findRole = [&](const Session& session) -> Agent* {
            if (session.workspace != v.workspace) return nullptr;
            auto role = agents.find(lower(session.role));
            return role == agents.end() ? nullptr : role->second;
        };
        for (const auto& child : s.sessions) {
            if (child.parent.empty() || child.parent == child.id || !child.active) continue;
            if (child.request.text.empty() && !workingNow(child, now)) continue;
            auto parent = sessions.find(child.parent);
            if (parent == sessions.end()) continue;
            if (auto* a = findRole(child)) {
                auto& supervisors = a->supervisors;
                if (std::find(supervisors.begin(), supervisors.end(), parent->second) == supervisors.end())
                    supervisors.push_back(parent->second);
            }
            if (auto* a = findRole(*parent->second)) a->reports.push_back(&child);
        }
    }
    v.records = activity(s, v.workspace);
    for (auto& a : v.agents) {
        for (auto& r : v.records) {
            if (r.people.size() != 2) continue;
            bool first = lower(r.people[0]->role) == a.id, second = lower(r.people[1]->role) == a.id;
            if (!first && !second) continue;
            a.partner = titleAndName(s, *r.people[first ? 1 : 0]);
            a.shared = r.shared;
            if (v.fresh && now - r.time < 30000 && a.requests.empty()) a.status = "Collaborating";
            break;
        }
        if (a.status == "Collaborating" && office::inSession(a)) a.status = "Working";
        if (a.status == "Collaborating") a.room = 4;
    }
    for (auto& p : s.projects) {
        if (p.path != v.workspace) continue;
        v.tasks = p.tasks;
        std::stable_partition(v.tasks.begin(), v.tasks.end(), [](auto& t) { return t.status != "complete"; });
        if (!p.git.known) continue;
        Agent g;
        g.id = "github-status"; g.name = g.title = "GitHub status"; g.status = v.fresh ? "Monitoring" : "Disconnected";
        g.time = p.git.checked; g.git = &p.git;
        v.agents.push_back(g);
    }
    return v;
}
