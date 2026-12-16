// R29. Select from the active floor only. Requires Task::evidence from the
// snapshot (see check.ps1 for the two model changes). No drawing or launching.
#pragma once
#include "demo_files.hpp"
#include "model.hpp"
#include "lounge.hpp"  // office::roleKey
#include "secrets.hpp"

namespace demo {

enum class Kind { NoRecord, NotFound, Page, TestProgram };
enum class Timing { None, Current, CurrentAsOf, LatestTaskNotInProgress, LatestAgentIdle };
enum class Feed { Live, Paused, Disconnected };

struct Selection {
    Kind kind = Kind::NoRecord;
    Timing timing = Timing::None;
    Feed feed = Feed::Disconnected;
    bool liveSteps = false;
    bool busy = false;                  // Working or waiting for the customer, at the last snapshot.
    int64_t asOfMs = 0;
    std::string workspace, agentId, taskId, title;
    FILETIME changed{};                 // The demo's last write, independent of the picture.
    std::string question, result;       // Empty means use title or "No result recorded yet."
    std::string pageRecord;             // Relative label for rechecking only. Never a script.
};

namespace detail {
inline size_t labelAt(std::string_view text, std::string_view label) {
    for (auto at = text.find(label); at != text.npos; at = text.find(label, at + 1)) {
        const char c = at ? text[at-1] : 0;
        if (!(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z') && !(c >= '0' && c <= '9')) return at;
    }
    return text.npos;
}
constexpr std::string_view demoLabel = "Demo: ";
constexpr std::string_view stops = " ,;\r\n\t";
constexpr std::string_view space = " \t\r\n";

inline void scriptText(Selection& out, std::string text) {
    // The result is the evidence, minus the record labels. Never read the script.
    for (auto label : {demoLabel, std::string_view("Brief: ")}) {
        size_t at;
        while ((at = labelAt(text, label)) != text.npos) {
            auto end = text.find_first_of(stops, at + label.size());
            if (end != text.npos && (text[end] == ',' || text[end] == ';')) ++end;
            if (end != text.npos) end = text.find_first_not_of(space, end);
            text.erase(at, end - at);
        }
    }
    constexpr std::string_view label = "Question: ";
    const auto at = labelAt(text, label);
    if (at != text.npos) {
        const auto start = at + label.size();
        const auto end = text.find_first_of("?\r\n", start);
        if (end != text.npos && text[end] == '?') out.question = hideSecrets(text.substr(start, end + 1 - start));
        // A question missing its terminator is not a test result.
        if (end == text.npos) text.erase(at);
        else text.erase(at, text.find_first_not_of(space, end + 1) - at);
    }
    const auto start = text.find_first_not_of(space);
    if (start != text.npos) out.result = hideSecrets(text.substr(start, text.find_last_not_of(space) + 1 - start));
}
} // namespace detail

// Same first explicit label per task as feasibility/demo_page.hpp and the mockup.
// A null view means no label. An empty token after a label is a broken record.
inline std::string_view recordedDemo(std::string_view text) {
    const auto at = detail::labelAt(text, detail::demoLabel);
    if (at == text.npos) return {};
    text.remove_prefix(at + detail::demoLabel.size());
    text = text.substr(0, text.find_first_of(detail::stops));
    while (text.ends_with('.')) text.remove_suffix(1);
    return text;
}

inline Selection selectDemo(const View& view, std::string_view agentId, int64_t updatedMs,
                            bool paused, bool feedProblem = false) {
    Selection out;
    out.workspace = view.workspace;
    out.agentId = agentId;
    out.asOfMs = updatedMs;
    if (paused) out.feed = Feed::Paused;
    else if (view.fresh && !feedProblem && updatedMs > 0) out.feed = Feed::Live;
    const auto agent = std::find_if(view.agents.begin(), view.agents.end(), [&](const Agent& a) { return a.id == agentId; });
    if (agent == view.agents.end() || agent->git || agent->members.empty() || agentId.empty()) return out;
    bool busy = !agent->requests.empty() || !agent->working.empty();
    // groupAgents clears working on disconnect. Reconstruct only the status
    // at the last snapshot, with the same rule groupAgents uses (15 quiet minutes for Claude).
    if (!view.fresh && updatedMs > 0) {
        for (const auto* s : agent->members)
            if (s->time > 0 && s->time <= updatedMs && workingNow(*s, updatedMs)) busy = true;
    }
    if (updatedMs <= 0) busy = false;
    out.busy = busy;
    out.liveSteps = busy && out.feed == Feed::Live;

    const auto owner = office::roleKey(agent->id);
    const Task* winner = nullptr;
    bool current = false, inProgress = false;
    std::wstring app;
    for (const auto& t : view.tasks) {
        if (office::roleKey(t.owner) != owner) continue;
        const auto record = recordedDemo(t.evidence);
        if (!record.data()) continue;
        if (!winner) out.kind = Kind::NotFound;
        // Once a current demo exists, only another current demo can win.
        // The primary dashboard translates "in progress" to "active".
        const bool open = t.status == "in progress" || t.status == "active";
        const bool now = open && busy;
        if (current && !now) continue;
        const auto path = detail::relativeName(record);
        const auto type = detail::format(path);
        if (type != detail::Format::Html && type != detail::Format::Script) continue;
        if (app.empty()) app = detail::appFolder(view.workspace);
        auto file = detail::openLocal(app, path, type);
        if (!file) continue;
        // Equal dates keep the first row in the current View.
        if (winner && now == current && CompareFileTime(&file.changed, &out.changed) <= 0) continue;
        winner = &t;
        inProgress = open;
        current = now;
        out.changed = file.changed;
        out.kind = type == detail::Format::Html ? Kind::Page : Kind::TestProgram;
    }
    if (!winner) return out;
    out.taskId = winner->id;
    out.title = hideSecrets(winner->title);
    if (current) out.timing = out.feed == Feed::Live ? Timing::Current : Timing::CurrentAsOf;
    else out.timing = inProgress ? Timing::LatestAgentIdle : Timing::LatestTaskNotInProgress;
    if (out.kind == Kind::Page) out.pageRecord = recordedDemo(winner->evidence);
    else detail::scriptText(out, winner->evidence);
    return out;
}

// Recheck the same displayed page at each click. A stale button cannot fall
// through to another demo, another task owner or another app.
inline LocalFile pageAtUse(const View& view, const Selection& shown) {
    if (shown.kind != Kind::Page || shown.workspace != view.workspace || shown.pageRecord.empty()) return {};
    for (const auto& t : view.tasks) {
        if (t.id == shown.taskId && office::roleKey(t.owner) == office::roleKey(shown.agentId) &&
            recordedDemo(t.evidence) == shown.pageRecord)
            return detail::openLocal(detail::appFolder(view.workspace), detail::relativeName(shown.pageRecord), detail::Format::Html);
    }
    return {};
}

enum class PictureState { PageUnavailable, Missing, Older, Ready };
struct Picture {
    PictureState state = PictureState::PageUnavailable;
    FILETIME pageChanged{};
    LocalFile source;
};

// A missing or refused PNG never disables an otherwise valid page.
inline Picture pictureAtUse(const View& view, const Selection& shown) {
    const auto page = pageAtUse(view, shown);
    if (!page) return {};
    const auto png = shown.pageRecord.substr(0, shown.pageRecord.rfind('.')) + ".png";
    Picture pic;
    pic.pageChanged = page.changed;
    pic.source = detail::openLocal(detail::appFolder(view.workspace), detail::relativeName(png), detail::Format::Png);
    if (!pic.source) pic.state = PictureState::Missing;
    else pic.state = CompareFileTime(&pic.source.changed, &page.changed) < 0 ? PictureState::Older : PictureState::Ready;
    return pic;
}

} // namespace demo
