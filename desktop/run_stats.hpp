// R12: the Agent stats page's numbers and words, worked out from the snapshot and the watcher's activity log.
// The page only draws what this returns. Rebuild it when the snapshot, the log or the window changes, not per frame:
//   log  = readLog(text of activity-log.local.txt, in the snapshot's folder);   // "" if there is no file
//   page = statsPage(snapshot, log, StatsWindow::Today, now, paused);           // with --snapshot, now = snapshot.updated
#pragma once
#include "model.hpp"
#include <array>

struct _TIME_ZONE_INFORMATION;   // Windows' own type. nullptr, the default below, is this computer's time zone.

// One line of the log. agent is "<workspace>|<role key>"; "" is the watcher itself.
//   session set: busy, blocked (a question or approval is pending), done (turn finished), idle (stopped or gone quiet);
//                turn is an event: that session's own finished turn
//   session "":  tasks (the open task ids), noledger; closed is an event: the ids that just completed
//   agent "":    on, off (whether the watcher was recording)
struct LogLine { int64_t time = 0; std::string agent, session, state; std::vector<std::string> tasks; };
std::vector<LogLine> readLog(const std::string& text);   // Skips lines it cannot read.

enum class StatsWindow { Today, Previous };

struct StatsCell { std::string share, time; };   // "37.9%" and "5 h 30 min", or "—" and "" if it can't be known.
struct StatsRow {
    std::string workspace;                       // The app's full path.
    std::string agent, app, tool;                // The Agent column: name, then "app · tool".
    int64_t from = 0, to = 0;                    // The window, Unix milliseconds. Draw the bar only if to > from.
    std::array<int64_t, 4> spent{};              // Busy, waiting, blocked, unknown, in milliseconds. Adds up to the window.
    std::array<StatsCell, 4> cells;              // The same four as text, in the same order.
    std::string when;                            // Below the bar, or in its place when there is no bar. Empty for Today.
    std::string handled;                         // "3 tasks", "1 turn", "Not counted" or "—".
};
struct StatsPage {
    std::string caption;                         // Next to the window switch. May be empty.
    std::vector<std::string> notices;            // Amber, one per line.
    std::vector<StatsRow> rows;                  // Sorted. Draw `empty` instead when there are none.
    std::string empty;
    std::string footnote;                        // Below the table. Empty unless a row shows turns.
};
// now is the clock, for local midnight and whether updates have stopped; the figures end at s.updated's minute.
// starting: the watcher has just been started, so late updates are not a disconnection yet.
StatsPage statsPage(const Snapshot& s, const std::vector<LogLine>& log, StatsWindow window, int64_t now, bool paused,
                    const _TIME_ZONE_INFORMATION* zone = nullptr, bool starting = false);

inline const char* const statsDefinitions =
    "Busy: working on a task, or a lead waiting on its own helpers. Waiting: no open tasks, waiting for an assignment. "
    "Blocked: has open tasks but is not working on them, for example while waiting for your reply. Unknown: not recorded.";

// The formats the page uses, separate so they can be tested.
std::string shareText(int64_t part, int64_t whole);      // One decimal, halves up; "0%" and "100%" only when exact.
std::string lengthText(int64_t ms);                      // To the minute, or to the second under 10 minutes.
int64_t localMidnight(int64_t ms, const _TIME_ZONE_INFORMATION* zone = nullptr);   // The start of that local day.
