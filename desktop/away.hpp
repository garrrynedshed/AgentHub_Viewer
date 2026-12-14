#pragma once
#include "run_stats.hpp"
#include <algorithm>
#include <map>
#include <set>
#include <sstream>
#include <tuple>

namespace away {
using std::string;
using std::vector;
constexpr int64_t threshold = 15 * 60000;
struct Absence { int64_t left, back; bool closed = false; };
struct History {
    int64_t last = 0;
    vector<Absence> periods;
    bool observe(int64_t input, bool opening) {
        bool returned = last && input - last >= threshold;
        if (returned) periods.push_back({last, input, opening});
        last = std::max(input, last);
        return returned;
    }
    string encode() const {
        std::ostringstream out;
        out << last << ' ' << periods.size() << '\n';
        for (auto& p : periods) out << p.left << ' ' << p.back << ' ' << p.closed << '\n';
        return out.str();
    }
    bool load(const string& data, int64_t now) {
        std::istringstream in(data);
        History read;
        size_t count;
        if (!(in >> read.last >> count) || read.last <= 0 || read.last > now + 60000) return false;
        int64_t end = 0;
        for (size_t i = 0; i < count; ++i) {
            Absence p{};
            if (!(in >> p.left >> p.back >> p.closed) || p.left < end || p.back > read.last ||
                p.back - p.left < threshold) return false;
            read.periods.push_back(p);
            end = p.back;
        }
        if (!(in >> std::ws).eof()) return false;
        *this = std::move(read);
        return true;
    }
};
struct Item { string agent; int64_t at, since; string task; };
struct Card {
    vector<std::pair<int64_t,int64_t>> gaps;
    vector<Item> stops, tasks;
    std::map<string,vector<int64_t>> turns;
    std::set<string> noLedger;
    size_t replies = 0;
};
// Always sort by the event's own time. The watcher writes a silent stop 15 minutes late.
inline void order(vector<LogLine>& lines) {
    std::stable_sort(lines.begin(), lines.end(), [](auto& a, auto& b){return a.time < b.time;});
}
inline Card summarize(const vector<LogLine>& lines, Absence p, int64_t updated) {
    Card c;
    if (p.back - p.left < threshold) return c;
    bool on = false;
    int64_t cursor = p.left, off = 0;
    std::map<int64_t,int64_t> resumes;
    std::map<string,bool> ledger;
    for (const auto& l : lines) {
        if (l.time >= p.back) break;
        if (!l.agent.empty()) {
            if (l.state == "noledger" || l.state == "tasks") {
                string app = l.agent.substr(0, l.agent.rfind('|'));
                ledger[app] = l.state == "tasks";
                if (!ledger[app] && l.time > p.left) c.noLedger.insert(app);
            }
            continue;
        }
        if (l.state == "on" && !on) {
            if (l.time > cursor) c.gaps.emplace_back(cursor, l.time);
            if (off) resumes[l.time] = off;
            on = true;
        } else if (l.state == "off") {
            if (on) cursor = std::max(p.left, l.time);
            on = false;
            off = l.time;
        }
    }
    for (auto& [app, known] : ledger) if (!known) c.noLedger.insert(app);
    if (on) cursor = p.back - updated > 60000 ? std::max(p.left, updated) : p.back;
    if (cursor < p.back) c.gaps.emplace_back(cursor, p.back);

    std::map<std::pair<string,string>,const LogLine*> last;
    std::set<std::tuple<string,string,int64_t>> replies;
    for (const auto& l : lines) {
        if (l.time >= p.back) break;
        if (l.time <= p.left || l.agent.empty()) continue;
        if (l.state == "closed") {
            for (auto& id : l.tasks) c.tasks.push_back({l.agent,l.time,resumes[l.time],id});
        } else if (!l.session.empty()) {
            if (l.state == "turn") {
                c.turns[l.agent].push_back(l.time);
                replies.emplace(l.agent,l.session,l.time);
                ++c.replies;
            }
            last[{l.agent,l.session}] = &l;
        }
    }
    for (auto& [_,l] : last)
        if (l->state == "idle" && !replies.count({l->agent,l->session,l->time}))
            c.stops.push_back({l->agent,l->time,resumes[l->time],{}});
    std::stable_sort(c.stops.begin(), c.stops.end(), [](auto& a, auto& b){return a.at < b.at;});
    return c;
}
} // namespace away
