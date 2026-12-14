#pragma once
#include "json.hpp"
#include "secrets.hpp"
#include <algorithm>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <string_view>
#include <utility>

namespace studio {

enum class SkillSourceState { Current, Changed, Missing };

struct SkillStatement {
    std::string part, text, lines;
    bool claudeOnly() const { return part == "What it can use (Claude)"; }
};

struct SkillCard {
    std::string role, source;
    uint64_t fingerprint = 0;
    std::vector<SkillStatement> statements;
};

class SkillCatalog {
    std::vector<SkillCard> cards;
public:
    void load(const std::filesystem::path& viewerRoot) {
        cards.clear();
        std::ifstream file(viewerRoot / "studio-skills.json", std::ios::binary);
        if (!file) return;
        std::string contents{std::istreambuf_iterator<char>(file), {}};
        Json catalog;
        try {
            catalog = Json::parse(contents);
        } catch (const std::runtime_error&) {
            return;
        }
        for (const auto* row : catalog["cards"].items()) {
            SkillCard card;
            card.role = (*row)["role"].str();
            card.source = (*row)["source"].str();
            if (card.role.empty() || card.role.find_first_not_of("abcdefghijklmnopqrstuvwxyz-") != std::string::npos ||
                card.source != ".claude/agents/" + card.role + ".md") continue;
            const auto hex = (*row)["fingerprint"].str();
            const auto parsed = std::from_chars(hex.data(), hex.data() + hex.size(), card.fingerprint, 16);
            if (hex.size() != 16 || parsed.ec != std::errc{} || parsed.ptr != hex.data() + hex.size()) continue;
            for (const auto* statement : (*row)["statements"].items()) {
                SkillStatement item{(*statement)["part"].str(), (*statement)["text"].str(), (*statement)["lines"].str()};
                if (!item.part.empty() && !item.text.empty() && !item.lines.empty())
                    card.statements.push_back(std::move(item));
            }
            if (!card.statements.empty() && !find(card.role)) cards.push_back(std::move(card));
        }
    }

    const SkillCard* find(std::string_view normalizedRole) const {
        auto card = std::find_if(cards.begin(), cards.end(), [&](const SkillCard& entry) {
            return entry.role == normalizedRole;
        });
        return card == cards.end() ? nullptr : &*card;
    }
};

inline std::string skillSourceName(const SkillCard& card) { return card.source; }

inline SkillSourceState skillSourceState(const SkillCard& card, const std::filesystem::path& projectRoot) {
    if (projectRoot.empty()) return SkillSourceState::Missing;
    std::ifstream file(projectRoot / card.source, std::ios::binary);
    if (!file) return SkillSourceState::Missing;
    const std::string contents{std::istreambuf_iterator<char>(file), {}};
    if (file.bad()) return SkillSourceState::Missing;

    // Read the same fingerprint across Windows and Unix checkouts and UTF-8 BOM variants.
    uint64_t hash = 14695981039346656037ull;
    for (size_t i = contents.starts_with("\xef\xbb\xbf") ? 3 : 0; i < contents.size(); ++i) {
        if (contents[i] == '\r' && i + 1 < contents.size() && contents[i + 1] == '\n') continue;
        hash = (hash ^ static_cast<unsigned char>(contents[i])) * 1099511628211ull;
    }
    return hash == card.fingerprint ? SkillSourceState::Current : SkillSourceState::Changed;
}

struct CodexSkill {
    std::string name, description;
    std::filesystem::path source;
};

struct ClaudeRole {
    std::string name, description;
    std::filesystem::path source;
    std::vector<std::string> preloaded;
};

bool validSkillName(std::string_view name);
std::string readSkillFile(const std::filesystem::path& path);
std::optional<std::string> preloadSkill(const std::string& source, const std::string& name);
CodexSkill realSkill(CodexSkill skill);
std::string enableClaudeSkill(const std::filesystem::path& workspace, const std::string& role, const CodexSkill& chosen);
std::vector<ClaudeRole> loadClaudeRoles(const std::filesystem::path& directory, const std::vector<CodexSkill>& skills);

inline std::string skillValue(std::string value) {
    const auto first = value.find_first_not_of(" \t\r");
    if (first == std::string::npos) return {};
    value = value.substr(first, value.find_last_not_of(" \t\r") - first + 1);
    if (value.size() > 1 && value.front() == '"' && value.back() == '"') {
        try { return Json::parse(value).str(); } catch (const std::runtime_error&) {}
    }
    if (value.size() > 1 && value.front() == '\'' && value.back() == '\'') {
        value = value.substr(1, value.size() - 2);
        for (size_t quote = 0; (quote = value.find("''", quote)) != std::string::npos; ++quote) value.erase(quote, 1);
    }
    return value;
}

inline CodexSkill readCodexSkill(const std::filesystem::path& path) {
    std::ifstream file(path);
    std::string line;
    if (!std::getline(file, line)) return {};
    if (line.starts_with("\xef\xbb\xbf")) line.erase(0, 3);
    if (skillValue(line) != "---") return {};

    CodexSkill skill{{}, {}, path};
    bool descriptionBlock = false;
    bool closed = false;
    while (std::getline(file, line)) {
        if (skillValue(line) == "---") { closed = true; break; }
        if (line.starts_with("name:")) {
            skill.name = skillValue(line.substr(5));
        } else if (line.starts_with("description:")) {
            skill.description = skillValue(line.substr(12));
            descriptionBlock = !skill.description.empty() && (skill.description[0] == '>' || skill.description[0] == '|');
            if (descriptionBlock) skill.description.clear();
            continue;
        } else if (descriptionBlock && (line.starts_with(' ') || line.starts_with('\t'))) {
            const auto paragraph = skillValue(line);
            if (!paragraph.empty()) skill.description += (skill.description.empty() ? "" : " ") + paragraph;
            continue;
        }
        descriptionBlock = false;
    }
    skill.description = hideSecrets(skill.description);
    return closed ? skill : CodexSkill{};
}

// With followPointers, AgentHub's own pointer skills are replaced by the skills they lead to.
inline std::vector<CodexSkill> loadCodexSkills(const std::vector<std::filesystem::path>& directories, bool followPointers = false) {
    std::map<std::string, CodexSkill> skills;
    std::vector<CodexSkill> pointedTo;
    for (const auto& directory : directories) {
        std::error_code error;
        for (std::filesystem::recursive_directory_iterator it(directory, std::filesystem::directory_options::skip_permission_denied, error), end;
             !error && it != end; it.increment(error)) {
            std::error_code entryError;
            if (it->path().filename() != "SKILL.md" || !it->is_regular_file(entryError)) continue;
            auto skill = readCodexSkill(it->path());
            if (followPointers) {
                skill = realSkill(std::move(skill));
                if (skill.source != it->path()) { pointedTo.push_back(std::move(skill)); continue; }
            }
            if (!skill.name.empty() && !skill.description.empty()) {
                const auto name = skill.name;
                skills.try_emplace(name, std::move(skill));
            }
        }
    }
    // A skill found in the folders themselves wins over one a pointer leads to.
    for (auto& skill : pointedTo)
        if (!skill.name.empty() && !skill.description.empty()) skills.try_emplace(skill.name, skill);
    std::vector<CodexSkill> result;
    for (auto& entry : skills) result.push_back(std::move(entry.second));
    return result;
}

inline std::string codexRoleDescription(const std::filesystem::path& path) {
    std::ifstream file(path);
    std::string line;
    while (std::getline(file, line)) {
        if (line.starts_with("developer_instructions")) break;
        constexpr std::string_view field = "description";
        if (line.starts_with(field)) {
            const auto equal = line.find('=', field.size());
            if (equal != std::string::npos && skillValue(line.substr(field.size(), equal - field.size())).empty())
                return hideSecrets(skillValue(line.substr(equal + 1)));
        }
    }
    return {};
}

} // namespace studio
