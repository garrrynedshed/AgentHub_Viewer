#include "studio.hpp"
#include "studio_skills.hpp"
#include "json.hpp"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <regex>
#include <windows.h>

namespace studio {
namespace {

using Looks = std::array<BadgeLook, types.size()>;

Looks defaults() {
    Looks looks;
    for (size_t i = 0; i < types.size(); ++i) looks[i] = {types[i].defaultColor};
    return looks;
}

int ownerOf(const Looks& looks, int type, int color) {
    for (int i = 0; i < static_cast<int>(looks.size()); ++i)
        if (i != type && looks[i].color == color) return i;
    return -1;
}

template <typename Choices, typename Choice>
bool isChoice(const Choices& choices, Choice index) {
    return index >= 0 && static_cast<size_t>(index) < choices.size();
}

bool validLook(const BadgeLook& look) {
    return isChoice(colors, look.color) && isChoice(lanyards, look.lanyard)
        && isChoice(backgrounds, look.background);
}

Looks readLooks(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("Badge file cannot be opened");
    std::ostringstream contents;
    contents << in.rdbuf();
    const Json file = Json::parse(contents.str());
    const Json& version = file["version"];
    const Json& badges = file["badges"];
    if (version.type != Json::Number || version.number != 1 || badges.type != Json::Object)
        throw std::runtime_error("Unsupported badge settings");

    Looks looks = defaults();
    for (const auto& [id, value] : badges.object) {
        auto type = std::find_if(types.begin(), types.end(), [&](const BadgeType& t) { return t.id == id; });
        const std::string color = value["color"].str();
        auto foundColor = std::find_if(colors.begin(), colors.end(), [&](const BadgeColor& c) { return c.value == color; });
        BadgeLook look{static_cast<int>(foundColor - colors.begin()),
                       static_cast<int>(std::find(lanyards.begin(), lanyards.end(), value["lanyard"].str()) - lanyards.begin()),
                       static_cast<int>(std::find(backgrounds.begin(), backgrounds.end(), value["background"].str()) - backgrounds.begin())};
        if (type == types.end() || !validLook(look)) throw std::runtime_error("Invalid badge settings");
        looks[type - types.begin()] = look;
    }
    for (int i = 0; i < static_cast<int>(looks.size()); ++i)
        if (ownerOf(looks, i, looks[i].color) >= 0) throw std::runtime_error("Duplicate badge colors");
    return looks;
}

std::string writeLooks(const Looks& looks) {
    std::ostringstream out;
    out << "{\"version\":1,\"badges\":{";
    bool first = true;
    const Looks defaultLooks = defaults();
    for (size_t i = 0; i < looks.size(); ++i) {
        const auto& look = looks[i];
        if (look == defaultLooks[i]) continue;
        if (!first) out << ',';
        first = false;
        out << "\n  \"" << types[i].id << "\":{\"color\":\"" << colors[look.color].value
            << "\",\"lanyard\":\"" << lanyards[look.lanyard]
            << "\",\"background\":\"" << backgrounds[look.background] << "\"}";
    }
    out << "\n}}\n";
    return out.str();
}

bool replaceFile(const std::filesystem::path& path, const Looks& looks, bool damaged) {
    auto temp = path;
    temp += L".tmp";
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    out << writeLooks(looks);
    out.close();
    bool written = out.good();
    if (written && damaged) {
        auto backup = path;
        backup += L".damaged-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
        written = CopyFileW(path.c_str(), backup.c_str(), TRUE) != 0;
    }
    if (written) {
        for (int attempt = 0; attempt < 5; ++attempt) {
            if (attempt) Sleep(50);
            if (MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
                return true;
        }
    }
    DeleteFileW(temp.c_str());
    return false;
}

// A pointer skill AgentHub wrote: its header, then the real file's path between these two.
constexpr std::string_view pointerStart = "\n---\n\nRead this skill file and follow its instructions for the current task:\n\n`";
constexpr std::string_view pointerEnd = "`\n\nResolve any relative references from the original skill's directory.\n";

} // namespace

bool validSkillName(std::string_view name) {
    return !name.empty() && name.size() <= 55 && std::isalnum(static_cast<unsigned char>(name.front())) &&
        name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-_") == std::string_view::npos;
}

std::string readSkillFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return file ? std::string(std::istreambuf_iterator<char>(file), {}) : std::string{};
}

std::optional<std::string> preloadSkill(const std::string& source, const std::string& name) {
    if (!validSkillName(name) && !(name.starts_with("agenthub-") && validSkillName(std::string_view(name).substr(9)))) return {};
    const size_t bom = source.starts_with("\xef\xbb\xbf") ? 3 : 0;
    auto first = source.find('\n', bom);
    if (first == std::string::npos || skillValue(source.substr(bom, first - bom)) != "---") return {};
    const std::string newline = first && source[first - 1] == '\r' ? "\r\n" : "\n";
    const auto end = source.find(newline + "---" + newline, first + 1);
    const size_t closing = end == std::string::npos ? end : end + newline.size();
    if (closing == std::string::npos) return {};
    const auto header = source.substr(first + 1, closing - first - 1);
    static const std::regex field(R"((^|\n)skills:[ \t]*([^\r\n]*))");
    std::smatch match;
    std::string next = source;
    if (!std::regex_search(header, match, field)) {
        next.insert(closing, "skills:" + newline + "  - " + name + newline);
        return next;
    }

    const size_t valueStart = first + 1 + match.position(2);
    const auto value = match[2].str();
    const auto prefix = value.find_first_not_of(" \t");
    std::vector<std::string> names;
    size_t insert = 0;
    std::string added;
    if (prefix != std::string::npos && value[prefix] == '[') {
        auto bracket = value.find(']', prefix + 1);
        if (bracket == std::string::npos) return {};
        std::istringstream entries(value.substr(prefix + 1, bracket - prefix - 1));
        std::string entry;
        while (std::getline(entries, entry, ',')) {
            auto existing = skillValue(entry);
            if (!existing.empty()) names.push_back(existing);
        }
        insert = valueStart + bracket;
        added = (names.empty() || skillValue(value.substr(prefix + 1, bracket - prefix - 1)).ends_with(',') ? "" : ", ") + name;
    } else {
        if (prefix != std::string::npos && value[prefix] != '#') return {};
        insert = source.find('\n', valueStart) + 1;
        std::string indent = "  ";
        while (insert < closing) {
            auto lineEnd = source.find('\n', insert);
            auto line = source.substr(insert, lineEnd - insert);
            auto dash = line.find_first_not_of(" \t");
            if (dash == std::string::npos || line[dash] != '-' || line.substr(dash, 2) != "- ") break;
            if (names.empty()) indent = line.substr(0, dash);
            auto item = line.substr(dash + 2);
            names.push_back(skillValue(item.substr(0, item.find(" #"))));
            insert = lineEnd + 1;
        }
        added = indent + "- " + name + newline;
    }
    if (std::find(names.begin(), names.end(), name) != names.end()) return source;
    if (names.size() >= 32) return {};
    next.insert(insert, added);
    return next;
}

std::vector<ClaudeRole> loadClaudeRoles(const std::filesystem::path& directory, const std::vector<CodexSkill>& skills) {
    std::vector<ClaudeRole> roles;
    std::error_code error;
    for (std::filesystem::directory_iterator it(directory, error), end; !error && it != end; it.increment(error)) {
        if (it->path().extension() != ".md") continue;
        const auto file = readCodexSkill(it->path());
        if (file.name.empty() || file.description.empty()) continue;
        ClaudeRole role{file.name, file.description, file.source, {}};
        const auto source = readSkillFile(file.source);
        for (const auto& skill : skills)
            if (preloadSkill(source, skill.name) == source) role.preloaded.push_back(skill.name);
        roles.push_back(std::move(role));
    }
    std::sort(roles.begin(), roles.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
    return roles;
}

// Follows AgentHub's pointers to the real skill. Empty if a file is missing or the pointers loop.
CodexSkill realSkill(CodexSkill skill) {
    for (int step = 0; step < 8; ++step) {
        auto text = readSkillFile(skill.source);
        std::erase(text, '\r');  // A Git checkout may have changed the line endings.
        const auto body = text.find("\n---\n");
        if (!skill.name.starts_with("agenthub-") || body == std::string::npos || text.compare(body, pointerStart.size(), pointerStart)) return skill;
        auto target = text.substr(body + pointerStart.size());
        if (!target.ends_with(pointerEnd)) return skill;
        target.resize(target.size() - pointerEnd.size());
        try {
            const std::filesystem::path path(std::u8string(target.begin(), target.end()));
            if (!path.is_absolute() || path.filename() != "SKILL.md") return {};  // This also leaves out network paths, which could hold the window up: they don't count as absolute here.
            skill = readCodexSkill(path);
        } catch (const std::filesystem::filesystem_error&) {  // The path is not valid text.
            return {};
        }
    }
    return {};
}

std::string enableClaudeSkill(const std::filesystem::path& workspace, const std::string& role, const CodexSkill& chosen) {
    const auto skill = readCodexSkill(chosen.source).name == chosen.name ? realSkill(chosen) : CodexSkill{};
    if (workspace.empty() || !validSkillName(role) || !validSkillName(skill.name))
        return "The source skill or Claude Code role is unavailable.";
    const auto alias = "agenthub-" + skill.name;
    const auto agent = workspace / ".claude" / "agents" / (role + ".md");
    const auto existing = readSkillFile(agent);
    const auto updated = preloadSkill(existing, alias);
    if (!updated) return "Could not update this Claude Code role's skills list.";

    const auto destination = workspace / ".claude" / "skills" / alias / "SKILL.md";
    const auto sourcePath = skill.source.generic_u8string();
    std::string description;
    for (const char ch : skill.description) {
        if (ch == '"' || ch == '\\') description += '\\';
        description += ch == '\n' || ch == '\r' ? ' ' : ch;
    }
    const std::string header = "---\nname: " + alias + "\n";
    const std::string body = std::string(pointerStart) + std::string(sourcePath.begin(), sourcePath.end()) + std::string(pointerEnd);
    const std::string wrapper = header + "description: \"" + description + "\"" + body;
    auto write = [](const std::filesystem::path& path, const std::string& contents, bool replace) {
        auto temp = path;
        temp += L".agenthub-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
        std::ofstream out(temp, std::ios::binary);
        out << contents;
        out.close();
        if (out.good() && MoveFileExW(temp.c_str(), path.c_str(), replace ? MOVEFILE_REPLACE_EXISTING : 0)) return true;
        DeleteFileW(temp.c_str());
        return false;
    };
    std::error_code error;
    std::filesystem::create_directories(destination.parent_path(), error);
    if (error) return "Could not create the project's Claude Code skill folder.";
    // Only a file AgentHub wrote for this same source, with nothing added, may be refreshed.
    const auto current = readSkillFile(destination);
    const bool ours = current.starts_with(header + "description: ") && current.ends_with(body) &&
        current.find('\n', header.size()) == current.size() - body.size();
    if (current != wrapper && !write(destination, wrapper, ours))
        return "Could not add the Claude Code skill. Check for an existing skill with the same name.";
    if (*updated != existing && (readSkillFile(agent) != existing || !write(agent, *updated, true)))
        return "The skill is available in the project. The Claude Code role could not be updated.";
    return "Enabled " + skill.name + " for new Claude Code " + role + " subagents.";
}

int typeFor(std::string_view role) {
    std::string id;
    for (unsigned char ch : role)
        if (ch != '-' && ch != '_' && !std::isspace(ch)) id += static_cast<char>(std::tolower(ch));
    if (id == "githubstatus") return -1;
    if (id == "assistantprogrammer" || id == "videoprogrammer") id = "programmer";
    auto type = std::find_if(types.begin(), types.end(), [&](const BadgeType& t) {
        std::string canonical(t.id);
        canonical.erase(std::remove(canonical.begin(), canonical.end(), '-'), canonical.end());
        return canonical == id;
    });
    return type == types.end() ? static_cast<int>(types.size()) - 1 : static_cast<int>(type - types.begin());
}

Settings::Settings() : looks(defaults()), draft(looks[0]) {}

std::string Settings::readWarning() const {
    if (!damaged) return {};
    return hasGoodSettings ? "Badge settings could not be read. Showing the last good badges."
                           : "Badge settings could not be read. Showing default badges.";
}

void Settings::load(std::filesystem::path file) {
    if (path != file) {
        looks = defaults();
        hasGoodSettings = false;
    }
    path = std::move(file);
    notice.clear();
    damaged = false;
    std::error_code error;
    const bool exists = std::filesystem::exists(path, error);
    if (exists || error) {
        try {
            looks = readLooks(path);
            hasGoodSettings = true;
        } catch (const std::runtime_error&) {
            damaged = true;
            notice = readWarning();
        }
    } else {
        looks = defaults();
        hasGoodSettings = false;
    }
    draft = saved(selected);
}

void Settings::select(int type) {
    if (!isChoice(types, type)) return;
    selected = type;
    cancel();
}

int Settings::colorOwner(int color) const { return ownerOf(looks, selected, color); }

void Settings::reset() {
    BadgeLook resetLook{types[selected].defaultColor};
    int owner = colorOwner(resetLook.color);
    notice.clear();
    if (owner >= 0) {
        resetLook.color = draft.color;
        notice = "Default color is used by " + std::string(types[owner].name) + ". Keeping this badge's color.";
    }
    draft = resetLook;
}

void Settings::cancel() {
    draft = saved(selected);
    notice.clear();
}

bool Settings::save() {
    if (!validLook(draft)) {
        notice = "Badge not saved. Choose an available color and valid badge options.";
        return false;
    }
    auto next = looks;
    if (!path.empty()) {
        std::error_code error;
        if (std::filesystem::exists(path, error) || error) {
            try {
                next = readLooks(path);
                damaged = false;
            } catch (const std::runtime_error&) {
                damaged = true;
            }
        } else {
            damaged = false;
        }
    }
    if (ownerOf(next, selected, draft.color) >= 0) {
        notice = "Badge not saved. Another type uses that color.";
        return false;
    }
    next[selected] = draft;
    if (path.empty() || !replaceFile(path, next, damaged)) {
        notice = "Badge not saved. Your choices are still here. Try again.";
        return false;
    }
    looks = next;
    hasGoodSettings = true;
    damaged = false;
    notice = "Badge saved for all workers of this type.";
    return true;
}

} // namespace studio
