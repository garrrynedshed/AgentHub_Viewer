// R13: who goes to a lounge, and who keeps which seat. R14: who is in a lounge session. No drawing, so it can be tested alone.
#pragma once

#include "floor_route.hpp"
#include "model.hpp"

#include <tuple>

namespace office {

constexpr int64_t loungeDelay = 120000;  // Two minutes.
constexpr int meetingRoom = 4;

struct Seat { int room, index; bool session = false; bool operator==(const Seat&) const = default; };
struct Resident { std::string id; int home; bool rests = false, session = false; int64_t since = INT64_MAX; bool gitStatus = false; };  // since: when it finished.
// When each agent finished, by workspace and role. Keep one for as long as the viewer runs.
using IdleSince = std::map<std::pair<std::string, std::string>, int64_t>;

inline std::string roleKey(std::string role) {  // As board.cpp has it.
    for (auto& c : role) c = c == '-' ? ' ' : char(std::tolower((unsigned char)c));
    return role;
}

// Call with every new snapshot. An agent has finished when its newest session says finished or stopped, and none is running or asking.
// The time is kept until it works again: a message can change a session's time, and must move nobody.
inline void trackIdle(IdleSince& idle, const Snapshot& s) {
    std::map<std::pair<std::string, std::string>, const Session*> newest;
    std::set<std::pair<std::string, std::string>> busy;
    for (const auto& x : s.sessions) {
        const auto key = std::pair{x.workspace, roleKey(x.role)};
        auto& found = newest[key];
        if (!found || x.time > found->time) found = &x;
        if (x.active || !x.request.text.empty()) busy.insert(key);
    }
    for (const auto& [key, x] : newest)
        if (!busy.count(key) && (x->state == "finished" || x->state == "stopped")) idle.try_emplace(key, x->time);
        else idle.erase(key);
}

// R14: an agent whose running task is a lounge session. shortcut: two sessions at once would share one lounge.
inline bool inSession(const Agent& a) {
    return std::any_of(a.members.begin(), a.members.end(), [](const Session* m) { return m->active && m->task.starts_with("Lounge session:"); });
}

// A promoted agent's own name, or what the list of agents calls it.
inline std::string signName(const Agent& a) { return !a.person.empty() && upper(a.person) == upper(a.id) ? a.person : a.name; }

inline std::string joined(const std::vector<std::string>& names) {  // "Ada, Ben and Cara"
    std::string all;
    for (size_t i = 0; i < names.size(); ++i) all += (!i ? "" : i + 1 < names.size() ? ", " : " and ") + names[i];
    return all;
}

// "SESSION: ADA AND BEN", or as many names as fit.
inline std::string sessionSign(const std::vector<std::string>& names, size_t letters) {
    auto sign = "SESSION: " + joined(names);
    for (size_t shown = names.size(); sign.size() > letters && shown--;) {
        sign = "SESSION: " + std::to_string(names.size()) + (names.size() == 1 ? " agent" : " agents");
        for (size_t i = 0; i < shown; ++i) sign = (i ? sign + ", " : "SESSION: ") + names[i];
        if (shown) sign += " + " + std::to_string(names.size() - shown);
    }
    return upper(sign);
}

// What pointing at a lounge's coffee table says. others: those there who aren't in the session.
inline std::string loungeTip(const std::vector<std::string>& session, int others, bool connected, size_t openIdeas, bool anyIdeas) {
    const auto count = std::to_string(others) + (connected ? " idle" : "") + (others == 1 ? " agent" : " agents");
    return (session.empty() ? "Lounge \xC2\xB7 " + (others ? count : "nobody here") : "Lounge session \xC2\xB7 " + joined(session) + (others ? "\n" + count : "")) +
           (openIdeas ? "\nOpen team ideas: " + std::to_string(openIdeas) + " \xC2\xB7 click for the idea board" : anyIdeas ? "\nNo open team ideas" : "\nNo team ideas yet");
}

// Two minutes after it finished, if it has an agent file in this app and none of its helpers is running.
inline bool restsInLounge(const Snapshot& s, const View& v, const Agent& a, const IdleSince& idle, int64_t now) {
    const auto key = roleKey(a.id);
    const auto since = idle.find({v.workspace, key});
    if (a.git || since == idle.end() || now - since->second < loungeDelay) return false;
    auto named = [&](const auto& x) { return roleKey(x.role) == key; };
    const bool real = std::any_of(s.projects.begin(), s.projects.end(), [&](const Project& p) {
        return p.path == v.workspace && std::any_of(p.roster.begin(), p.roster.end(), named);
    });
    const bool twin = std::any_of(v.agents.begin(), v.agents.end(), [&](const Agent& b) { return b.id > a.id && roleKey(b.id) == key; });
    return real && !twin && std::none_of(s.sessions.begin(), s.sessions.end(), [&](const Session& x) {
        return x.active && std::any_of(s.sessions.begin(), s.sessions.end(), [&](const Session& m) {
            return (x.parent == m.id || x.parentSession == m.id) && m.workspace == v.workspace && named(m);
        });
    });
}

// Everyone on the floor being shown. Home is the office it was given, or its usual room.
inline std::vector<Resident> residents(const Snapshot& s, const View& v, const Layout& layout, const IdleSince& idle, int64_t now) {
    std::vector<Resident> all;
    for (const auto& a : v.agents) {
        const int office = a.git ? -1 : layout.officeFor(v.workspace, a.id);
        const auto since = idle.find({v.workspace, roleKey(a.id)});
        all.push_back({a.id, office >= 0 ? office : a.room, restsInLounge(s, v, a, idle, now), inSession(a),
                       since == idle.end() ? INT64_MAX : since->second, a.git != nullptr});
    }
    return all;
}

// Gives everyone on one floor a seat, and moves as few as it can. When the lounges are full, whoever finished last stays.
// While disconnected, nobody moves on old information. It only says where they start.
inline void seatAgents(std::map<std::string, Seat>& kept, std::vector<Resident> agents, const Layout& layout, bool connected) {
    std::sort(agents.begin(), agents.end(), [](auto& a, auto& b) { return std::tie(b.since, a.id) < std::tie(a.since, b.id); });
    connected |= kept.empty();
    const auto before = std::exchange(kept, {});
    std::set<std::pair<int, int>> taken;
    auto sit = [&](const Resident& a, Seat seat) {
        if (kept.count(a.id) || !taken.insert({seat.room, seat.index}).second) return;
        kept[a.id] = seat;
    };
    auto stay = [&](const Resident& a, auto right) {
        const auto at = before.find(a.id);
        if (at != before.end() && right(at->second)) sit(a, at->second);
    };
    std::vector<int> lounges;
    for (int room = 0; room < maxRooms; ++room) if (layout.roomType(room) == RoomType::Lounge) lounges.push_back(room);

    if (!connected) for (const auto& a : agents) stay(a, [&](const Seat& at) {
        return a.gitStatus ? at.room == a.home && at.index > 0 : layout.slotFor(at.room) >= 0;
    });
    else if (!lounges.empty()) {
        for (const auto& a : agents) if (a.session) stay(a, [&](const Seat& at) { return at.session && at.room == lounges[0]; });
        for (const auto& a : agents) if (a.session)  // The middle seats first.
            for (int i = 0; i < loungeSeats; ++i) sit(a, {lounges[0], (i + 4) % loungeSeats, true});
        std::vector<const Resident*> resting;
        for (const auto& a : agents)
            if (a.rests && !kept.count(a.id) && resting.size() + taken.size() < lounges.size() * loungeSeats) resting.push_back(&a);
        for (const auto* a : resting) stay(*a, [&](const Seat& at) { return layout.roomType(at.room) == RoomType::Lounge && at.index < loungeSeats; });
        for (const auto* a : resting) for (int room : lounges) for (int i = 0; i < loungeSeats; ++i) sit(*a, {room, i});
    }
    // Operations has one desk. Reserve its first standing place for the status badge
    // before keeping home seats, but never count it against the lounge capacity.
    for (const auto& a : agents) if (a.gitStatus)
        for (int i = 1; !kept.count(a.id); ++i) sit(a, {a.home, i});
    auto home = [&](const Resident& a) { return a.session ? meetingRoom : a.home; };
    for (const auto& a : agents) stay(a, [&](const Seat& at) { return at.room == home(a) && !at.session; });
    for (const auto& a : agents) for (int i = 0; !kept.count(a.id); ++i) sit(a, {home(a), i});
}

} // namespace office
