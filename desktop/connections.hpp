// The folders the user connected and the agents they added. Saved by the app in connections.local.json; the watcher reads only these folders.
#pragma once
#include "json.hpp"
#include "model.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <string>
#include <vector>

struct AddedAgent { std::string folder, role, name, badge; };   // role: lowercase, as Agent::id. name, badge: empty means automatic.
struct FoundRole { std::string folder, role, name; int sessions = 0; };  // A role in a connected folder that isn't on the floor yet.

struct Connections {
    std::vector<std::string> folders;
    std::vector<AddedAgent> agents;

    static std::string key(std::string s) { for (auto& c : s) c = char(std::tolower((unsigned char)c)); return s; }
    static bool same(const std::string& a, const std::string& b) { return key(a) == key(b); }
    AddedAgent* find(const std::string& folder, const std::string& role) {
        for (auto& a : agents) if (same(a.folder, folder) && same(a.role, role)) return &a;
        return nullptr;
    }
    bool connected(const std::string& folder) const {
        return std::any_of(folders.begin(), folders.end(), [&](auto& f) { return same(f, folder); });
    }
    bool connect(std::string folder) {
        while (folder.size() > 3 && (folder.back() == '\\' || folder.back() == '/')) folder.pop_back();
        if (folder.empty() || connected(folder)) return false;
        folders.push_back(folder);
        return true;
    }
    // Disconnecting forgets the folder's agents too, as the user expects a clean slate if they connect it again.
    void disconnect(const std::string& folder) {
        std::erase_if(folders, [&](auto& f) { return same(f, folder); });
        std::erase_if(agents, [&](auto& a) { return same(a.folder, folder); });
    }
    bool add(const std::string& folder, const std::string& role) {
        if (!connected(folder) || find(folder, role)) return false;
        agents.push_back({folder, key(role), "", ""});
        return true;
    }
    void remove(const std::string& folder, const std::string& role) {
        std::erase_if(agents, [&](auto& a) { return same(a.folder, folder) && same(a.role, role); });
    }
};

inline Connections readConnections(const std::string& text) {
    Connections c;
    const Json root = Json::parse(text);
    for (auto* f : root["folders"].items()) if (!f->str().empty()) c.connect(f->str());
    for (auto* a : root["agents"].items()) {
        const auto folder = (*a)["folder"].str(), role = (*a)["role"].str();
        if (role.empty() || !c.connected(folder) || c.find(folder, role)) continue;
        c.agents.push_back({folder, Connections::key(role), (*a)["name"].str(), (*a)["badge"].str()});
    }
    return c;
}

inline std::string jsonText(const std::string& s) {
    std::string out = "\"";
    for (unsigned char ch : s) {
        if (ch == '"' || ch == '\\') { out += '\\'; out += char(ch); }
        else if (ch < 0x20) { char buf[8]; std::snprintf(buf, sizeof buf, "\\u%04x", ch); out += buf; }
        else out += char(ch);
    }
    return out + "\"";
}

inline std::string writeConnections(const Connections& c) {
    std::string out = "{\n  \"folders\": [";
    for (size_t i = 0; i < c.folders.size(); ++i) out += (i ? ", " : "") + jsonText(c.folders[i]);
    out += "],\n  \"agents\": [";
    for (size_t i = 0; i < c.agents.size(); ++i) {
        const auto& a = c.agents[i];
        out += std::string(i ? "," : "") + "\n    {\"folder\": " + jsonText(a.folder) + ", \"role\": " + jsonText(a.role) +
               ", \"name\": " + jsonText(a.name) + ", \"badge\": " + jsonText(a.badge) + "}";
    }
    return out + (c.agents.empty() ? "]\n}\n" : "\n  ]\n}\n");
}

// Keeps only the sessions of agents the user added, and names and badges them as the user chose.
// Returns the other roles found in connected folders, so the user can add them.
inline std::vector<FoundRole> applyConnections(Snapshot& s, Connections& c) {
    std::map<std::pair<std::string, std::string>, FoundRole> found;
    std::erase_if(s.sessions, [&](const Session& x) {
        if (!c.connected(x.workspace)) return true;
        if (c.find(x.workspace, x.role)) return false;
        auto& f = found[{Connections::key(x.workspace), Connections::key(x.role)}];
        if (!f.sessions) { f = {x.workspace, Connections::key(x.role), x.role, 0}; if (!f.name.empty()) f.name[0] = char(std::toupper((unsigned char)f.name[0])); }
        ++f.sessions;
        return true;
    });
    std::erase_if(s.projects, [&](const Project& p) { return !c.connected(p.path); });
    s.custom.clear();
    for (auto& a : c.agents) s.custom[{Connections::key(a.folder), a.role}] = {a.name, a.badge};
    std::vector<FoundRole> out;
    for (auto& [k, f] : found) out.push_back(f);
    return out;
}
