#include "board.hpp"
#include "json.hpp"
#include "model.hpp"
#include "waiting.hpp"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <tuple>
#include <windows.h>

using std::string;

string appKey(const string& path) {
    string key = path;
    std::replace(key.begin(), key.end(), '/', '\\');
    while (!key.empty() && key.back() == '\\') key.pop_back();
    if (std::all_of(key.begin(), key.end(), [](unsigned char c) { return c < 128; })) {
        for (auto& c : key) c = char(std::tolower((unsigned char)c));
        return key;
    }
    std::wstring w(key.size(), 0);   // An accented letter needs Windows' own table.
    w.resize(size_t(MultiByteToWideChar(CP_UTF8, 0, key.data(), int(key.size()), w.data(), int(w.size()))));
    std::wstring low(w.size(), 0);
    LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, w.data(), int(w.size()), low.data(), int(low.size()), nullptr, nullptr, 0);
    key.resize(low.size() * 3);
    key.resize(size_t(WideCharToMultiByte(CP_UTF8, 0, low.data(), int(low.size()), key.data(), int(key.size()), nullptr, nullptr)));
    return key;
}

// Board dates may be a whole timestamp or a plain day ("2026-12-09").
static int64_t boardTime(const Json& v) {
    const string t = v.str();
    int64_t ms = parseTime(t);
    return ms || t.size() != 10 ? ms : parseTime(t + "T00:00:00Z");
}

static std::vector<string> strings(const Json& v) {
    std::vector<string> out;
    if (v.type == Json::String) out.push_back(v.string);
    for (auto& x : v.array) if (x.type == Json::String) out.push_back(x.string);
    return out;
}

string posterStatus(const string& raw) { return raw == "parked" || raw == "withdrawn" ? raw : "posted"; }

string toolLabel(const string& provider) {
    if (provider == "claude") return "Claude Code";
    if (provider == "codex") return "Codex";
    return provider;
}

Board readBoard(const std::vector<BoardFile>& files, const std::vector<string>& watcherProblems, bool present) {
    Board b;
    b.present = present;
    b.problems = watcherProblems;
    for (const auto& f : files) {
        try {
            const Json root = Json::parse(f.text);
            if (root.type != Json::Object) throw std::runtime_error("not an object");
            if (f.pm) {
                for (auto* d : root["decisions"].items())
                    b.decisions.push_back({(*d)["idea"].str(), (*d)["status"].str(), (*d)["requirement"].str(), (*d)["customerWords"].str(), boardTime((*d)["date"])});
                for (auto* p : root["promotions"].items())
                    b.promotions.push_back({(*p)["persona"].str(), (*p)["role"].str(), (*p)["workspace"].str(), (*p)["from"].str(), (*p)["to"].str(),
                                            (*p)["specialization"].str(), (*p)["idea"].str(), strings((*p)["tools"]), (*p)["existingLead"].truthy(), boardTime((*p)["date"]), (*p)["title"].str()});
                for (auto* e : root["employees"].items())
                    b.employees.push_back({int((*e)["number"].number), strings((*e)["roles"])});
                const Json& offices = root["offices"];
                if (offices.type != Json::Null && offices.type != Json::Array && offices.type != Json::Object) b.problems.push_back("offices, which is not a list");
                int number = 0;
                for (auto* o : offices.items()) {
                    OfficeRecord r{(*o)["agent"].str(), (*o)["workspace"].str(), (*o)["beside"].str(), boardTime((*o)["date"])};
                    for (auto& c : r.agent) c = char(std::tolower((unsigned char)c));   // As in Agent::id.
                    ++number;
                    if (r.agent.empty() || r.workspace.empty() || r.beside.empty() || !r.date)
                        b.problems.push_back("office record " + std::to_string(number) + ", which needs an agent, a workspace, a room to go beside and a date");
                    else b.offices.push_back(r);
                }
                for (auto* l : root["leadAppointments"].items())
                    b.leads.push_back({(*l)["initiative"].str(), (*l)["lead"].str(), (*l)["department"].str(), (*l)["source"].str(),
                                       strings((*l)["tools"]), boardTime((*l)["start"]), boardTime((*l)["end"])});
                continue;
            }
            Idea idea;
            idea.id = root["id"].str();
            if (idea.id.empty()) idea.id = f.name.size() > 5 && f.name.ends_with(".json") ? f.name.substr(0, f.name.size() - 5) : f.name;
            idea.title = root["title"].str(); idea.description = root["description"].str(); idea.app = root["app"].str();
            idea.posterStatus = idea.status = posterStatus(root["status"].str());
            const Json& p = root["poster"];
            idea.poster = {p["persona"].str(), p["role"].str(), p["tool"].str(), p["workspace"].str()};
            idea.posted = boardTime(root["posted"]); idea.updated = boardTime(root["updated"]);
            idea.postedDay = root["posted"].str().size() == 10;
            for (auto* n : root["notes"].items()) idea.notes.push_back({boardTime((*n)["time"]), (*n)["status"].str(), (*n)["text"].str()});
            for (auto* c : root["contributors"].items())
                if (Poster who{(*c)["persona"].str(), (*c)["role"].str(), (*c)["tool"].str()}; !who.persona.empty() || !who.role.empty()) idea.contributors.push_back(who);
            b.ideas.push_back(std::move(idea));
        } catch (const std::exception&) {
            b.problems.push_back(f.name + " is not valid JSON (it may be mid-save)");
            b.unreadable.push_back((f.pm ? "board/" : "board/ideas/") + f.name + " (not valid JSON)");
        }
    }
    // The newest decision wins. Plain days have no time, so on one day it is the later entry.
    std::stable_sort(b.decisions.begin(), b.decisions.end(), [](auto& x, auto& y) { return x.date / 86400000 < y.date / 86400000; });
    for (const auto& d : b.decisions) {
        Idea* match = nullptr;
        for (auto& i : b.ideas) if (i.id == d.idea) match = &i;
        if (!match) { b.problems.push_back("decision for unknown idea " + d.idea); continue; }
        if (!d.status.empty()) { match->status = d.status; match->decided = d.date; }
        if (!d.requirement.empty()) match->requirement = d.requirement;
    }
    return b;
}

static string roleKey(string role) {   // lower case, with "-" and space treated alike
    for (auto& c : role) c = c == '-' ? ' ' : char(std::tolower((unsigned char)c));
    return role;
}
static bool contains(const string& s, const char* part) { return s.find(part) != string::npos; }
static bool workingNow(const Session& x, int64_t now) { return x.active && now - x.time < 120000; }

const char* teamName(Team t) {
    switch (t) {
        case Team::ProjectManagement: return "Project Management";
        case Team::MainSessions: return "Project Management \xC2\xB7 main sessions";
        case Team::DesignStudio: return "Design Studio";
        case Team::Engineering: return "Engineering";
        case Team::StudentOffice: return "Student Office";
        case Team::Operations: return "Operations";
        case Team::UnassignedHelpers: return "Unassigned helpers";
    }
    return "";
}
const char* rankName(Rank r) { return r == Rank::Student ? "Student" : r == Rank::Specialist ? "Specialist" : "Lead-eligible"; }

Team teamFor(const string& role, const std::vector<RosterEntry>& roster) {
    if (role == "Project lead") return Team::MainSessions;
    const string key = roleKey(role);
    if (contains(key, "lead") || contains(key, "manager")) return Team::ProjectManagement;
    if (contains(key, "design")) return Team::DesignStudio;
    if (contains(key, "programm")) return Team::Engineering;
    if (contains(key, "student")) return Team::StudentOffice;
    if (contains(key, "keeper")) return Team::Operations;   // A specialization, even if no file has that name.
    for (auto& r : roster) if (roleKey(r.role) == key) return Team::Operations;
    return Team::UnassignedHelpers;
}

static Rank rankFrom(const string& name) {
    const string k = roleKey(name);
    return contains(k, "lead") ? Rank::LeadEligible : contains(k, "special") ? Rank::Specialist : Rank::Student;
}

Rank promotedRank(const Promotion& p) { return p.existingLead ? Rank::LeadEligible : rankFrom(p.to); }

Rank rankOf(const string& who, const std::vector<Promotion>& promotions) {
    const string key = roleKey(who);
    bool matched = false;
    Rank best = Rank::Student;
    for (auto& p : promotions) {
        const bool match = p.persona.empty() ? roleKey(p.role) == key : p.persona == who;
        if (!match) continue;
        const Rank r = promotedRank(p);
        if (!matched || r > best) best = r;
        matched = true;
    }
    if (matched) return best;
    return contains(key, "student") ? Rank::Student : Rank::Specialist;
}

std::vector<AppCount> tvCounts(const Snapshot& s, int64_t now) {
    std::vector<AppCount> out;
    for (auto& p : s.projects) {
        AppCount c{p.path};
        c.board = p.board.present;
        for (auto& x : s.sessions) {
            if (x.workspace != p.path || !workingNow(x, now)) continue;
            if (x.provider == "codex") ++c.codex; else ++c.claude;
        }
        for (auto& i : p.board.ideas) { c.fresh += i.status == "posted"; c.review += i.status == "under review"; }
        out.push_back(c);
    }
    return out;
}

static string titleCase(const string& role) {
    string out = roleKey(role);
    for (size_t i = 0; i < out.size(); ++i) if (i == 0 || out[i - 1] == ' ') out[i] = char(std::toupper((unsigned char)out[i]));
    return out;
}

const Promotion* titledPromotion(const Snapshot& s, const string& role, const string& workspace) {
    const Promotion* found = nullptr;
    for (auto& project : s.projects)
        for (auto& p : project.board.promotions)
            if (!p.title.empty() && p.persona.empty() && roleKey(p.role) == roleKey(role) && (p.workspace.empty() || p.workspace == workspace) &&
                (!found || p.date >= found->date)) found = &p;
    return found;
}

const Promotion* personaFor(const Snapshot& s, const string& name) {
    const Promotion* found = nullptr;
    for (auto& project : s.projects)
        for (auto& p : project.board.promotions)
            if (!p.persona.empty() && roleKey(p.persona) == roleKey(name) && (!found || p.date >= found->date)) found = &p;
    return found;
}

int employeeNumber(const Snapshot& s, const string& role) {
    for (auto& project : s.projects)
        for (auto& e : project.board.employees)
            for (auto& r : e.roles) if (roleKey(r) == roleKey(role)) return e.number;
    return 0;
}

OrgChart buildOrgChart(const Snapshot& s, int64_t now) {
    OrgChart chart;
    std::vector<RosterEntry> roster;
    std::vector<Promotion> promotions;
    for (auto& p : s.projects) {
        roster.insert(roster.end(), p.roster.begin(), p.roster.end());
        promotions.insert(promotions.end(), p.board.promotions.begin(), p.board.promotions.end());
        for (auto& l : p.board.leads) if (l.end == 0) chart.leads.push_back(&l);
    }
    auto toolOf = [](const Session& x) { return x.provider == "codex" ? string("codex") : string("claude"); };
    for (auto& r : roster) {
        // A role's promotions count only in their own workspace when they name one.
        std::vector<Promotion> mine;
        for (auto& p : promotions) if (p.persona.empty() && (p.workspace.empty() || p.workspace == r.workspace)) mine.push_back(p);
        OrgPerson person{titleCase(r.role), r.role, r.tool, r.workspace, r.file, teamFor(r.role, roster), rankOf(r.role, mine)};
        if (auto* titled = titledPromotion(s, r.role, r.workspace)) { person.name = titled->title; person.history.push_back(titled); }
        // A promoted persona's own agent file (meitner.toml) is that persona, in their new department,
        // in every app it works in, wherever the promotion was recorded.
        for (auto& p : promotions)
            if (!p.persona.empty() && roleKey(p.persona) == roleKey(r.role)) {
                person.name = p.persona;
                person.team = teamFor(p.specialization, roster);
                person.rank = rankOf(p.persona, promotions);
            }
        for (auto& x : s.sessions)
            person.working += x.workspace == r.workspace && toolOf(x) == r.tool && roleKey(x.role) == roleKey(r.role) && workingNow(x, now);
        chart.people.push_back(person);
    }
    for (auto& p : s.projects)
        for (auto& promo : p.board.promotions) {
            if (promo.persona.empty()) continue;
            OrgPerson* person = nullptr;
            for (auto& o : chart.people)
                if (o.name == promo.persona && (o.file.empty() || roleKey(o.role) == roleKey(promo.persona))) {
                    o.history.push_back(&promo);
                    person = &o;
                }
            if (person) continue;
            chart.people.push_back({promo.persona, promo.specialization, promo.tools.empty() ? "" : promo.tools[0], promo.workspace, "",
                                    teamFor(promo.specialization, roster), rankOf(promo.persona, promotions)});
            person = &chart.people.back();
            for (auto& x : s.sessions) person->working += x.name == promo.persona && workingNow(x, now);
            person->history.push_back(&promo);
        }
    for (auto& x : s.sessions) {
        if (teamFor(x.role, roster) != Team::UnassignedHelpers) continue;
        OrgPerson* person = nullptr;
        for (auto& o : chart.people)
            if (o.team == Team::UnassignedHelpers && o.file.empty() && o.history.empty() && o.workspace == x.workspace && o.tool == toolOf(x) && roleKey(o.role) == roleKey(x.role)) person = &o;
        if (!person) {
            chart.people.push_back({titleCase(x.role), x.role, toolOf(x), x.workspace, "", Team::UnassignedHelpers, rankOf(x.role, {})});
            person = &chart.people.back();
        }
        person->working += workingNow(x, now);
    }
    return chart;
}

string boardDay(int64_t ms) {
    if (!ms) return "";
    // Civil date from days since 1970 (Howard Hinnant's algorithm), in UTC like the board's plain days.
    int64_t z = (ms >= 0 ? ms : ms - 86399999) / 86400000 + 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097, doe = z - era * 146097;
    const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const int64_t mp = (5 * doy + 2) / 153, d = doy - (153 * mp + 2) / 5 + 1, m = mp < 10 ? mp + 3 : mp - 9;
    char out[16];
    std::snprintf(out, sizeof out, "%04d-%02d-%02d", int(yoe + era * 400 + (m <= 2)), int(m), int(d));
    return out;
}

string tvTipText(const std::vector<AppCount>& counts, const Snapshot& s) {
    string tip = "Task board \xC2\xB7 click for the full board\n";
    std::vector<AppCount> sorted = counts;
    std::sort(sorted.begin(), sorted.end(), [](auto& a, auto& b) { return workspaceName(a.path) < workspaceName(b.path); });
    for (auto& c : sorted) {
        tip += workspaceName(c.path) + ": " + std::to_string(c.claude + c.codex) + " working now (" + std::to_string(c.claude) +
               " Claude Code \xC2\xB7 " + std::to_string(c.codex) + " Codex) \xC2\xB7 ";
        tip += c.board ? std::to_string(c.fresh) + (c.fresh == 1 ? " new idea \xC2\xB7 " : " new ideas \xC2\xB7 ") + std::to_string(c.review) + " under review"
                       : string("no board yet");
        tip += "\n";
    }
    const Idea* latest = nullptr;
    int64_t latestDate = -1;
    for (auto& p : s.projects)
        for (auto& d : p.board.decisions) {
            if (d.status != "selected" || d.date <= latestDate) continue;
            for (auto& i : p.board.ideas) if (i.id == d.idea && (i.status == "selected" || i.status == "completed")) { latest = &i; latestDate = d.date; }
        }
    if (latest) tip += "Latest selection: " + latest->title + " (" + (latest->requirement.empty() ? "no requirement yet" : latest->requirement) + ", " + boardDay(latestDate) + ")\n";
    for (auto& p : s.projects)
        for (auto& problem : p.board.problems) tip += "Could not show " + workspaceName(p.path) + ": " + problem + "\n";
    if (!tip.empty() && tip.back() == '\n') tip.pop_back();
    return tip;
}

string orgTipText(const OrgChart& chart) {
    string tip = "Org chart \xC2\xB7 click for the full chart\n";
    for (int t = 0; t <= int(Team::UnassignedHelpers); ++t) {
        int people = 0, working = 0;
        for (auto& p : chart.people) if (int(p.team) == t) { ++people; working += p.working; }
        if (people) tip += string(teamName(Team(t))) + ": " + std::to_string(people) + " (" + std::to_string(working) + " working)\n";
    }
    tip += "Project Leads: ";
    if (chart.leads.empty()) tip += "none";
    for (size_t i = 0; i < chart.leads.size(); ++i)
        tip += (i ? ", " : "") + titleCase(chart.leads[i]->lead) + " (" + chart.leads[i]->initiative + ")";
    return tip;
}

std::vector<BoardGroup> projectBoard(const Snapshot& s, int64_t now) {
    std::vector<RosterEntry> roster;
    for (auto& p : s.projects) roster.insert(roster.end(), p.roster.begin(), p.roster.end());
    std::vector<BoardGroup> out;
    auto group = [&](const string& app, Team team) -> BoardGroup& {
        for (auto& g : out) if (g.app == app && g.team == team) return g;
        out.push_back({app, team});
        return out.back();
    };
    for (auto& p : s.projects) {
        for (auto& x : s.sessions) if (x.workspace == p.path && workingNow(x, now)) group(p.path, teamFor(x.role, roster)).people.push_back(&x);
        for (auto& t : p.tasks)
            if (t.status != "complete") group(p.path, teamFor(t.role.empty() ? t.owner : t.role, roster)).openTasks.push_back(&t);
    }
    std::stable_sort(out.begin(), out.end(), [](auto& a, auto& b) {
        const string an = workspaceName(a.app), bn = workspaceName(b.app);
        return an != bn ? an < bn : a.team < b.team;
    });
    return out;
}

IdeaSection ideaSection(const Idea& i) {
    return i.status == "completed" ? IdeaSection::Completed : i.status == "not selected" || i.status == "withdrawn" ? IdeaSection::NotGoingAhead : IdeaSection::Open;
}

static int ideaOrder(const string& status) {
    return status == "selected" ? 0 : status == "under review" ? 1 : status == "posted" ? 2 : 3;
}

std::vector<const Idea*> ideaBoard(const Snapshot& s) {
    std::vector<const Idea*> out;
    for (auto& p : s.projects) for (auto& i : p.board.ideas) out.push_back(&i);
    auto key = [](const Idea* i) {
        const auto section = ideaSection(*i);
        return std::tuple{section, ideaOrder(i->status), section == IdeaSection::Completed ? -i->decided : 0, -i->updated};
    };
    std::stable_sort(out.begin(), out.end(), [&](auto* a, auto* b) { return key(a) < key(b); });
    return out;
}

std::vector<const Idea*> openTeamIdeas(const Snapshot& s) {
    auto out = ideaBoard(s);
    std::erase_if(out, [](auto* i) { return i->contributors.empty() || ideaSection(*i) != IdeaSection::Open; });
    return out;
}

string ideaProgress(const Idea& idea, const Project& project) {
    if (idea.status != "selected" || idea.requirement.empty()) return {};
    int total = 0, complete = 0;
    bool started = false;
    for (const auto& task : project.tasks) {
        const bool linked = !task.idea.empty() ? task.idea == idea.id :
                            !task.requirement.empty() ? task.requirement == idea.requirement :
                            task.title.starts_with(idea.requirement + " ");
        if (!linked) continue;
        ++total;
        complete += task.status == "complete";
        started |= task.status == "in progress";
    }
    const bool waiting = std::any_of(project.deliveries.begin(), project.deliveries.end(), [&](const auto& delivery) {
        return awaitsCustomer(delivery.status) &&
            std::any_of(delivery.parts.begin(), delivery.parts.end(), [&](const auto& part) {
                return part.kind == "requirement" && part.id == idea.requirement;
            });
    });
    string label = started ? "Work in progress" : waiting ? "Delivery awaiting your review" :
                  total && complete == total ? "Tracked work complete" : total ? "Work assigned" : "Progress not recorded";
    if (total) label += " · " + std::to_string(complete) + "/" + std::to_string(total) + " tracked tasks complete";
    return label;
}

string ideaByline(const Idea& i) {
    string role = i.poster.role + (i.poster.persona.empty() ? "" : " (" + i.poster.persona + ")");
    string line = workspaceName(i.app.empty() ? i.poster.workspace : i.app) + " \xC2\xB7 " +
                  (i.contributors.empty() ? role + " \xC2\xB7 " + toolLabel(i.poster.tool) : "team idea") + " \xC2\xB7 " + i.status;
    if (!i.requirement.empty()) line += " \xC2\xB7 " + i.requirement;
    if (i.posted) line += " \xC2\xB7 posted " + boardDay(i.posted);
    return line;
}

string contributorsText(const Idea& i) {
    string out;
    for (auto& c : i.contributors) {
        const string role = c.persona.empty() ? "" : c.role, tool = toolLabel(c.tool);
        const string detail = role + (role.empty() || tool.empty() ? "" : ", ") + tool;
        out += (out.empty() ? "Contributors: " : ", ") + (c.persona.empty() ? titleCase(c.role) : c.persona) + (detail.empty() ? "" : " (" + detail + ")");
    }
    return out;
}

std::vector<const Promotion*> ideaPromotions(const Snapshot& s, const Idea& idea) {
    std::vector<const Promotion*> out;
    for (auto& project : s.projects) {
        bool named = false, mine = false;
        for (auto& i : project.board.ideas) if (i.id == idea.id) { named = true; mine |= &i == &idea; }
        if (named && !mine) continue;   // That app has its own idea with this id.
        for (auto& p : project.board.promotions) if (!p.idea.empty() && p.idea == idea.id) out.push_back(&p);
    }
    return out;
}

static string promotedName(const Promotion& p) { return !p.persona.empty() ? p.persona : !p.title.empty() ? p.title : titleCase(p.role); }

string promotionText(const Promotion& p, int64_t now) {
    string line = "Promotion: " + promotedName(p) + ": " + (p.from.empty() ? "" : p.from + " to ") + p.to;
    if (!p.date) return line;
    static const char* const months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    int year = 0, month = 1, day = 0;
    std::sscanf(boardDay(p.date).c_str(), "%d-%d-%d", &year, &month, &day);
    line += string(", ") + months[month - 1] + " " + std::to_string(day);
    return year == std::atoi(boardDay(now).c_str()) ? line : line + ", " + std::to_string(year);
}

std::vector<OfficeRecord> promotedOffices(const Snapshot& s, const Board& b, const string& app, std::vector<string>& problems) {
    std::vector<OfficeRecord> out;
    for (auto o : b.offices) {
        // R13 rev 4: an office and its promotion belong to the app whose board records them.
        if (appKey(o.workspace) != appKey(app)) { problems.push_back("office for " + titleCase(o.agent) + ", because it is for " + o.workspace + ", another app"); continue; }
        o.workspace = app;
        std::vector<string> names{roleKey(o.agent)};   // Every name this agent's files use.
        for (auto& e : b.employees)
            if (std::any_of(e.roles.begin(), e.roles.end(), [&](auto& r) { return roleKey(r) == names[0]; }))
                for (auto& r : e.roles) names.push_back(roleKey(r));
        auto named = [&](const string& name) { return std::find(names.begin(), names.end(), roleKey(name)) != names.end(); };
        const Promotion* found = nullptr;
        bool elsewhere = false;   // promoted in this board, but for another app (or none named)
        for (auto& p : b.promotions) {
            if (!named(p.persona.empty() ? p.role : p.persona)) continue;
            if (appKey(p.workspace) != appKey(app)) { elsewhere = true; continue; }
            if (!found || p.date >= found->date) found = &p;
        }
        if (!found) { problems.push_back("office for " + titleCase(o.agent) + (elsewhere ? ", whose promotion is not for this app" : ", who has no promotion in this app's board")); continue; }
        o.name = promotedName(*found);
        auto lower = [](string t) { for (auto& c : t) c = char(std::tolower((unsigned char)c)); return t; };
        const bool known = std::any_of(s.projects.begin(), s.projects.end(), [&](auto& p) {
            return p.path == o.workspace && std::any_of(p.roster.begin(), p.roster.end(), [&](auto& r) { return lower(r.role) == o.agent; });
        });
        if (!known) { problems.push_back("office for " + o.name + ", because " + o.workspace + " has no agent file called " + o.agent); continue; }
        auto same = std::find_if(out.begin(), out.end(), [&](auto& x) { return x.agent == o.agent && x.workspace == o.workspace; });
        if (same == out.end()) out.push_back(o);
        else if (o.date >= same->date) *same = o;
    }
    return out;
}

std::vector<const OrgPerson*> filterOrg(const OrgChart& chart, const string& app, const string& tool) {
    std::vector<const OrgPerson*> out;
    for (auto& p : chart.people)
        if ((app.empty() || p.workspace == app) && (tool.empty() || p.tool == tool)) out.push_back(&p);
    return out;
}

// A decision selects one idea. All its authors share that decision.
static string authorName(const Poster& author) {
    return author.persona.empty() ? titleCase(author.role) : author.persona;
}

static std::vector<Poster> authors(const Idea& idea) {
    auto people = idea.contributors;
    if (people.empty()) people.push_back(idea.poster);
    std::vector<Poster> unique;
    for (auto& a : people) {
        const auto key = roleKey(authorName(a));
        if (!key.empty() && std::none_of(unique.begin(), unique.end(), [&](auto& b) {
            return key == roleKey(authorName(b));
        })) unique.push_back(a);
    }
    return unique;
}

std::vector<PromotionReview> promotionReviews(const Snapshot& s) {
    std::vector<PromotionReview> result;
    for (auto& p : s.projects) {
        std::vector<const Idea*> recent;
        for (auto& i : p.board.ideas) recent.push_back(&i);
        std::stable_sort(recent.begin(), recent.end(), [](auto a, auto b) { return a->updated > b->updated; });
        for (auto* i : recent) {
            if (i->status != "posted" && i->status != "under review") continue;
            PromotionReview review{p.path, i->id, i->title.empty() ? i->id : i->title, i->description, {}, {}, i->updated};
            for (auto& a : authors(*i)) {
                auto name = authorName(a), key = roleKey(name);
                auto rank = rankOf(a.role.empty() ? name : a.role, {});
                for (auto& promo : p.board.promotions) {
                    if (!promo.workspace.empty() && appKey(promo.workspace) != appKey(p.path)) continue;
                    if (roleKey(promo.persona.empty() ? promo.role : promo.persona) == key)
                        rank = std::max(rank, promotedRank(promo));
                }
                ReviewMember member{name, a.role, a.tool, rank};
                for (auto* other : recent) {
                    if (other == i || member.ideas.size() == 3) continue;
                    auto team = authors(*other);
                    if (std::none_of(team.begin(), team.end(), [&](auto& b) { return roleKey(authorName(b)) == key; })) continue;
                    string entry = (other->title.empty() ? other->id : other->title) + " (" + other->status + ")";
                    for (auto& b : team) if (roleKey(authorName(b)) != key) entry += " · " + authorName(b);
                    member.ideas.push_back(entry);
                }
                // The dashboard is in ledger order and has no per-task timestamps.
                for (auto t = p.tasks.rbegin(); t != p.tasks.rend() && member.tasks.size() < 3; ++t) {
                    if (roleKey(t->owner) != key) continue;
                    string entry = t->id + " · " + t->title + " (" + t->status + ")";
                    if (!t->sharedTask.empty()) entry += " · " + t->sharedTask;
                    member.tasks.push_back(entry);
                }
                review.team += (review.team.empty() ? "" : ", ") + name;
                review.members.push_back(std::move(member));
            }
            result.push_back(std::move(review));
        }
    }
    auto candidates = [](const auto& r) {
        return std::any_of(r.members.begin(), r.members.end(), [](auto& m) { return m.rank != Rank::LeadEligible; });
    };
    std::stable_sort(result.begin(), result.end(), [&](auto& a, auto& b) { return candidates(a) > candidates(b); });
    return result;
}
