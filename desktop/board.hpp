// R11: each app's idea board and Project Manager record, read from the snapshot.
// The poster's own status is posted, parked or withdrawn; the Project Manager's decision wins.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

// One app is one folder, however it is spelled: letter case, slash direction and slashes at the end don't count. For comparing only.
std::string appKey(const std::string& path);

struct RosterEntry { std::string workspace, tool, role, file; };   // one agent file; role = file stem, e.g. "programmer-two"
struct BoardFile { std::string name, text; bool pm = false; };
struct Poster { std::string persona, role, tool, workspace; };          // tool: "claude" | "codex"
struct IdeaNote { int64_t time = 0; std::string status, text; };
struct Idea { std::string id, title, description, app, status, posterStatus, requirement;
              Poster poster; int64_t posted = 0, updated = 0; std::vector<IdeaNote> notes;
              std::vector<Poster> contributors; int64_t decided = 0; bool postedDay = false; };   // contributors: only on a team idea. decided: when the manager set the status. postedDay: "posted" was a plain day.
struct Decision { std::string idea, status, requirement, customerWords; int64_t date = 0; };
struct Promotion { std::string persona, role, workspace, from, to, specialization, idea;
                   std::vector<std::string> tools; bool existingLead = false; int64_t date = 0;
                   std::string title; };                        // A promoted role's new name. The role's files and badge keep the old one.
struct Employee { int number = 0; std::vector<std::string> roles; };   // One agent's number, and every role name its files use.
struct OfficeRecord { std::string agent, workspace, beside; int64_t date = 0; std::string name; };   // beside: a room's name. name: for the sign.
struct LeadAppointment { std::string initiative, lead, department, source;
                         std::vector<std::string> tools; int64_t start = 0, end = 0; };
struct Board { bool present = false; std::vector<Idea> ideas; std::vector<Decision> decisions;
               std::vector<Promotion> promotions; std::vector<LeadAppointment> leads;
               std::vector<Employee> employees; std::vector<OfficeRecord> offices;
               std::vector<std::string> problems;
               std::vector<std::string> unreadable; };   // R15: board files that are not valid JSON, e.g. "board/ideas/x.json (not valid JSON)".

std::string posterStatus(const std::string& raw);   // "parked" | "withdrawn" kept, anything else -> "posted"
Board readBoard(const std::vector<BoardFile>& files, const std::vector<std::string>& watcherProblems, bool present);
std::string toolLabel(const std::string& provider); // "claude" -> "Claude Code", "codex" -> "Codex", else provider

// Teams, ranks, the TV's counts and the org chart, worked out from the whole snapshot.
struct Snapshot;
const Promotion* titledPromotion(const Snapshot& s, const std::string& role, const std::string& workspace);   // The newest, or null.
const Promotion* personaFor(const Snapshot& s, const std::string& name);   // The promoted agent with this name, or null.
int employeeNumber(const Snapshot& s, const std::string& role);             // 0: none yet.
enum class Team { ProjectManagement, MainSessions, DesignStudio, Engineering, StudentOffice, Operations, UnassignedHelpers };
enum class Rank { Student, Specialist, LeadEligible };
const char* teamName(Team);   // exact names from the R11 design
const char* rankName(Rank);   // "Student" | "Specialist" | "Lead-eligible"
Team teamFor(const std::string& role, const std::vector<RosterEntry>& rosterAllApps);
Rank rankOf(const std::string& personaOrRole, const std::vector<Promotion>& allPromotions);
struct AppCount { std::string path; int claude = 0, codex = 0, fresh = 0, review = 0; bool board = false; };  // fresh: ideas still "posted"
std::vector<AppCount> tvCounts(const Snapshot& s, int64_t now);
struct OrgPerson { std::string name, role, tool, workspace, file; Team team; Rank rank; int working = 0;
                   std::vector<const Promotion*> history; };
struct OrgChart { std::vector<const LeadAppointment*> leads; std::vector<OrgPerson> people; };
OrgChart buildOrgChart(const Snapshot& s, int64_t now);   // Points into s.
std::string tvTipText(const std::vector<AppCount>& counts, const Snapshot& s);   // the wall TV's hover text
std::string orgTipText(const OrgChart& chart);                                    // the org chart's hover text
std::string boardDay(int64_t ms);                                                 // "2026-12-09", or "" for 0

// The TV's full view: working sessions by app and team, and every idea in board order.
struct Session;
struct Task;
struct BoardGroup { std::string app; Team team; std::vector<const Session*> people; std::vector<const Task*> openTasks; };
std::vector<BoardGroup> projectBoard(const Snapshot& s, int64_t now);   // by app name, then team order
std::vector<const Idea*> ideaBoard(const Snapshot& s);                 // by section, then selected, under review, posted, then the rest; newest first
struct Project;
std::string ideaProgress(const Idea& idea, const Project& project);
std::string ideaByline(const Idea& i);                              // "App · role (persona) · tool · status · requirement · posted day", or "App · team idea · status..."
enum class IdeaSection { Open, Completed, NotGoingAhead };
IdeaSection ideaSection(const Idea& i);
std::vector<const Promotion*> ideaPromotions(const Snapshot& s, const Idea& i);   // i points into s
std::string promotionText(const Promotion& p, int64_t now);         // "Promotion: Ada: Student to Specialist, Dec 1"
Rank promotedRank(const Promotion& p);
std::string contributorsText(const Idea& i);                        // "Contributors: Ada (programmer, Claude Code), Ben (designer, Codex)"
std::vector<const Idea*> openTeamIdeas(const Snapshot& s);          // every app's, in board order
// The newest office record for each agent with a promotion in this same board and an agent file in the record's app,
// where the record and the promotion both name app, the board's own app. Adds a problem for each of the others. Every office gets app's spelling.
std::vector<OfficeRecord> promotedOffices(const Snapshot& s, const Board& b, const std::string& app, std::vector<std::string>& problems);
std::vector<const OrgPerson*> filterOrg(const OrgChart& chart, const std::string& app /*"" = all*/, const std::string& tool /*"" | "claude" | "codex"*/);

struct ReviewMember {
    std::string name, role, tool;
    Rank rank;
    std::vector<std::string> ideas, tasks;
};
struct PromotionReview {
    std::string workspace, id, title, description, team;
    std::vector<ReviewMember> members;
    int64_t updated;
};
std::vector<PromotionReview> promotionReviews(const Snapshot& s);
