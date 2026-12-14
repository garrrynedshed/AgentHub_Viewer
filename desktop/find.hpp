// R26 Find: what it searches, in what order, what it says, and where each item is. No window needed.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "manage.hpp"
#include "secrets.hpp"
#include <algorithm>
#include <cctype>
#include <sstream>

namespace finder {
enum class Kind { Agent, Task, Requirement, Idea };
inline const char* const kindName[] = {"Agent", "Task", "Requirement", "Idea"};
// Copies, because the snapshot is replaced every 2 seconds while Find is open. The first two names are the shown ID and title.
struct Item { Kind kind; std::string id, title, app, status; std::vector<std::wstring> names; };
struct Found { std::vector<const Item*> shown; size_t more = 0; bool typed = false; };

inline std::wstring utf16(const std::string& s) {
    std::wstring w(s.size(), 0);
    w.resize(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), int(w.size())));
    return w;
}

// As on the Assignments page and the idea cards.
inline std::string shownStatus(std::string s) {
    if (s == "active" || s == "in progress") return "In progress";
    if (!s.empty()) s[0] = char(std::toupper((unsigned char)s[0]));
    return s;
}

// In the order that settles a tie: the apps as on the app cards, then those with no floor. In each, agents, requirements, ideas and tasks.
inline std::vector<Item> build(const Snapshot& s, const View& view, int64_t now) {
    std::vector<Item> out;
    auto add = [&](Kind kind, const std::string& id, const std::string& title, const std::string& app, const std::string& status, std::initializer_list<std::string> others = {}) {
        Item i{kind, id, hideSecrets(title.empty() ? id : title), app, hideSecrets(status), {}};
        i.names = {utf16(hideSecrets(id)), utf16(i.title)};
        for (auto& n : others) i.names.push_back(utf16(hideSecrets(n)));
        out.push_back(std::move(i));
    };
    std::vector<std::string> apps;
    for (auto& f : view.floors) apps.push_back(f.path);
    for (auto& p : s.projects) if (std::find(apps.begin(), apps.end(), p.path) == apps.end()) apps.push_back(p.path);
    for (auto& app : apps) {
        auto agents = groupAgents(s, app, view.fresh, now);
        // The viewer lists who is working first. Here that would change the order while you read it.
        std::sort(agents.begin(), agents.end(), [](auto& a, auto& b) { return a.id < b.id; });
        for (auto& a : agents) add(Kind::Agent, a.id, a.title + (a.person.empty() ? "" : " " + a.person), app, a.status, {a.name, a.person});
        for (auto& p : s.projects) {
            if (p.path != app) continue;
            for (auto& r : p.requirements) add(Kind::Requirement, r.id, r.title, app, r.proven ? "Test passed" : "Test pending");
            for (auto& i : p.board.ideas) add(Kind::Idea, i.id, i.title, app, shownStatus(i.status));
            for (auto& t : p.tasks) add(Kind::Task, t.id, t.title, app, shownStatus(t.status));
        }
    }
    return out;
}

// Each word has to be in the title, a name or the ID, in any order. Everything typed being the ID comes first,
// then titles and names that start with everything typed, then the rest. The app on screen goes first in each.
inline Found search(const std::vector<Item>& items, const std::wstring& typed, const std::string& here, size_t most = 10) {
    std::vector<std::wstring> words;
    std::wstring all;
    std::wistringstream in(typed);
    for (std::wstring w; in >> w;) { words.push_back(w); all += (all.empty() ? L"" : L" ") + w; }
    if (words.empty()) return {};
    // Windows' own search ignores capital letters and accents. It finds an invisible character everywhere, with no length.
    auto length = [](const std::wstring& text, const std::wstring& part, DWORD how) {
        int n = 0;
        return !text.empty() && FindNLSStringEx(LOCALE_NAME_INVARIANT, how | LINGUISTIC_IGNORECASE | LINGUISTIC_IGNOREDIACRITIC,
            text.data(), int(text.size()), part.data(), int(part.size()), &n, nullptr, nullptr, 0) >= 0 ? size_t(n) : 0;
    };
    std::vector<std::pair<int, const Item*>> hits;
    for (auto& i : items) {
        auto holds = [&](auto& w) { return std::any_of(i.names.begin(), i.names.end(), [&](auto& n) { return length(n, w, FIND_FROMSTART) > 0; }); };
        if (!std::all_of(words.begin(), words.end(), holds)) continue;
        const bool exact = length(i.names[0], all, FIND_STARTSWITH) == i.names[0].size() && !i.names[0].empty();
        const bool starts = std::any_of(i.names.begin() + 1, i.names.end(), [&](auto& n) { return length(n, all, FIND_STARTSWITH) > 0; });
        hits.push_back({(exact ? 0 : starts ? 2 : 4) + (i.app != here), &i});
    }
    std::stable_sort(hits.begin(), hits.end(), [](auto& a, auto& b) { return a.first < b.first; });
    Found out;
    out.typed = true;
    for (auto& [rank, i] : hits) if (out.shown.size() < most) out.shown.push_back(i);
    out.more = hits.size() - out.shown.size();
    return out;
}

// The line above the results.
inline std::string summary(const Found& f, const std::string& typed) {
    const size_t n = f.shown.size();
    if (!f.typed) return "Looks at the names, titles and IDs of agents, tasks, requirements and ideas in every app.";
    if (!n) return "No name, title or ID matches “" + typed + "”.";
    if (!f.more) return std::to_string(n) + (n == 1 ? " match" : " matches");
    return "First " + std::to_string(n) + " matches. There " + (f.more == 1 ? "is " : "are ") + std::to_string(f.more) + " more: type more to narrow them down.";
}

// One line for each record file that Find needs and could not be read. The project log isn't one: Find doesn't look there.
inline std::string unreadLines(const Snapshot& s) {
    static const std::pair<const char*, const char*> kinds[] = {{"dashboard/tasks.json", "Its tasks are not searched."}, {"project/requirements.md", "Its requirements are not searched."},
        {"board/ideas/", "That idea is not searched."}, {"board/pm-record.json", "Its ideas may show an old status."}, {"", "Its records are not searched."}};
    std::string out;
    size_t files = 0;
    for (auto& p : s.projects) for (auto* list : {&p.unreadable, &p.board.unreadable}) for (auto& u : *list) {
        if (u.starts_with("project/log.md") || ++files > 4) continue;
        for (auto& [file, lost] : kinds) if (u.starts_with(file)) {
            out += (out.empty() ? "" : "\n") + ("Could not read " + workspaceName(p.path)) + ": " + u.substr(0, u.starts_with("board/") ? u.rfind(" (") : u.find(" (")) + ". " + lost;  // An idea's file name can have brackets of its own.
            break;
        }
    }
    return files > 4 ? out + "\n" + std::to_string(files - 4) + " more could not be read. Management, Overview names them all." : out;
}

// The key of the table row or card that holds an item, or empty if it has left the records.
// shortcut: if an app uses one ID twice, the first is opened. Give Item its position if that happens.
inline std::string locate(const Snapshot& s, const Management& m, const Item& item) {
    for (auto& p : s.projects) {
        if (p.path != item.app) continue;
        if (item.kind == Kind::Requirement) for (auto& r : p.requirements) if (r.id == item.id) return "req/" + p.path + "/" + r.id;
        if (item.kind == Kind::Idea) for (auto& i : p.board.ideas) if (i.id == item.id) return "idea|" + p.path + "|" + i.id;
        if (item.kind == Kind::Task) for (auto& r : m.groups.rows) if (r.key.starts_with("group/" + p.path + "/"))
            for (auto& t : r.tasks) if (t.id == item.id) return r.key;
    }
    return {};
}
} // namespace finder
