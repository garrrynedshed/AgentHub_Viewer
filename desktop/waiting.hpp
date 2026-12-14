// R15 "Waiting on you": everything recorded as needing the customer's answer, worked out from one snapshot.
// The banner and the Overview list both read the same WaitList, so their counts and times cannot disagree.
#pragma once
#include "model.hpp"

enum class WaitGroup { Question, Delivery, Assignment, Idea };   // The list's order.
struct WaitRow {
    WaitGroup group = WaitGroup::Question;
    std::string kind;       // "Question", "Delivery", "Assignment", "Idea": a row read alone still says what it is.
    std::string what, detail, app, where;
    std::string since, age; // "Today, 1:58 PM" / "32 min", "Dec 6" / "5 days", or "Not recorded" / "Listed after dated items".
    int64_t start = 0;      // Unix ms; 0: not recorded.
    Session session;        // An agent's question only (empty id otherwise), for Respond in Codex and Show on floor.
    std::string agent;      // Its floor agent id.
    Delivery delivery;
    std::string workspace;
};
struct WaitList {
    int64_t checked = 0;                // The snapshot's own time; 0: no snapshot yet.
    std::vector<WaitRow> rows;          // Group order, then oldest first; rows with no start time last in their group.
    std::vector<std::string> unreadableApps, unreadable;   // App names, and one full line per app.
    int count[4] = {};
    bool incomplete = false;            // The snapshot comes from a watcher older than R15, so some records were never read.
};

bool awaitsCustomer(const std::string& status);   // Includes "Ready for customer review" and "Awaiting customer review".
WaitList buildWaitList(const Snapshot& s);
std::string montrealClock(int64_t ms);            // "2:30 PM", Montreal time whatever this PC's zone.
std::string waitAsOf(const WaitList& l, int64_t now);   // "2:30 PM", with the date if the snapshot isn't from today, and the year if it isn't this one. Montreal time.
// state: "", "Disconnected" or "Updates paused". "" when the banner hides: nothing is recorded and every app was read, unless the
// viewer has lost its connection. startingFor: how long the viewer has been open, if it says it is starting updates, or -1. For the first
// minute that isn't a lost connection. After that it is, or a watcher that keeps failing would hide the banner for good.
std::string waitBanner(const WaitList& l, const std::string& state, int64_t now, int64_t startingFor = -1);
std::string waitChecked(const WaitList& l);       // The line under the heading.
std::string waitEmpty(const WaitList& l);         // "No recorded requests, checked 2:30 PM, Montreal time"
std::string waitIncomplete(const WaitList& l);    // Why the list may be incomplete, or "".
std::string waitHeading(WaitGroup g, int n);
