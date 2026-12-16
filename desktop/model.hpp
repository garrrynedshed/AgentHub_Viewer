// What the window shows, worked out from the watcher's snapshot.
// The rules follow office.js so both views agree.
#pragma once
#include "board.hpp"
#include <cstdint>
#include <map>
#include <string>
#include <vector>

struct Turn { std::string task, summary, session; std::vector<std::string> requirements; int64_t time = 0; };
struct Request { std::string kind, text; int64_t since = 0; };  // since: when it was asked, 0 if not recorded.
struct Session {
    std::string id, name, role, workspace, task, firstTask, action, lastResult, parent, parentSession;
    std::string provider, state;
    bool active = false;
    int64_t time = 0, handoff = 0;
    Request request;               // Empty text means nothing is pending.
    std::vector<Turn> history;
    std::vector<std::string> references;
    std::vector<std::string> skills, skillFiles;
    int completed = -1, stopped = -1;
    int64_t replyStart = 0;        // Only confirmed starts with known wait history.
    bool replyWaited = false, replyLead = false;
    std::string replyText(int64_t updated) const;  // 0 while paused or disconnected.
    std::string label() const;     // "Gauss · Codex · 3519f"
    bool codex() const;            // Has a thread id that Codex can open.
    std::string statusText(bool fresh, bool working) const;
};
bool workingNow(const Session& x, int64_t now);  // In a turn that is not too quiet to trust.
struct Event { int64_t time = 0; std::string actor, peer, sharedTask; bool delegation = false; };
struct Task { std::string id, owner, title, status, role, sharedTask; int64_t tokens = -1; std::string idea, requirement, evidence; };
struct Requirement { std::string id, title; bool proven = false; std::string priority, blocker; int score = 0; std::vector<std::string> remaining; };
struct RecordPart {
    std::string kind, id, text, file, state, note;
    int line = 0;
    bool operator==(const RecordPart&) const = default;
};
struct Delivery {
    std::string date, title, status;
    int line = 0;
    std::vector<RecordPart> parts;
};
struct Tokens { std::string owner; bool named = false; int64_t total = -1; };  // -1: not measured
struct Dashboard { std::string scope, coverage; std::vector<std::string> issues; std::vector<Tokens> tokens; int64_t asOf = 0; int gate = -1; };
struct Git { bool known = false; std::string branch, status; int changes = -1; int64_t checked = 0; };
struct Project { std::string path; std::vector<Task> tasks; Git git; std::vector<Requirement> requirements; bool hasLedger = false;
                 Board board; std::vector<RosterEntry> roster;
                 std::vector<Delivery> deliveries;          // This app's own Deliveries table.
                 std::vector<std::string> openQuestions;    // Its log's "Open questions for the customer".
                 std::vector<std::string> unreadable; };    // Record files that exist but could not be read, with the reason.
struct Snapshot {
    int64_t updated = 0;
    std::string primary;
    std::vector<Session> sessions;
    std::vector<Event> events;
    std::vector<Project> projects;
    std::vector<Requirement> requirements;  // Of the primary workspace, like the next three.
    std::vector<Delivery> deliveries;
    Dashboard dashboard;
    int confidence = -1;
    int waitingVersion = 0;                 // R15: 1 from a watcher that records what Waiting on you needs; 0 from an older one.
};

struct Agent {                     // One role on a floor, with all its sessions.
    std::string id, name, status, partner, shared;
    std::string title, person, badge;   // person: its own name, or its latest session's nickname, if any. badge: the role whose badge and room it uses.
    int number = 0;                     // Employee number. 0: none yet.
    std::vector<const Session*> members, working, requests;
    std::vector<const Session*> supervisors, reports;  // Direct live Codex links.
    std::vector<const Turn*> history;
    int64_t time = 0;
    int room = 5;
    const Git* git = nullptr;
};
struct Record { int64_t time = 0; std::string note, shared; std::vector<const Session*> people; };
struct Floor { std::string path, name; std::vector<std::string> active; };
struct Waiting { std::string workspace, agent, name; };
struct View {                      // Points into the Snapshot it was built from.
    bool fresh = false;
    std::string workspace;
    std::vector<Floor> floors;
    std::vector<Agent> agents;
    std::vector<Record> records;
    std::vector<Task> tasks;
    std::vector<Waiting> waiting;  // Across every workspace.
};

int64_t parseTime(const std::string& iso, bool strict = false);  // Unix milliseconds, 0 if unreadable.
std::string plainText(const std::string& raw);
std::string workspaceName(const std::string& path);
Snapshot readSnapshot(const std::string& file); // Throws on malformed input.
std::string titleAndName(const Snapshot& s, const Session& x);   // "Programmer Peirce", or just the title.
std::vector<Agent> groupAgents(const Snapshot& s, const std::string& workspace, bool fresh, int64_t now);
std::vector<Record> activity(const Snapshot& s, const std::string& workspace);  // Newest first.
View buildView(const Snapshot& s, const std::string& workspace, int64_t now);
