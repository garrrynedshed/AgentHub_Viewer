#pragma once
#include <array>
#include <filesystem>
#include <string>
#include <string_view>

namespace studio {

struct BadgeType { std::string_view id, name; int defaultColor; };
inline constexpr std::array<BadgeType, 8> types{{
    {"project-lead", "Project lead", 0}, {"project-manager", "Project manager", 1},
    {"programmer", "Programmer", 2}, {"designer", "Designer", 3},
    {"visual-designer", "Visual designer", 4}, {"student", "Student", 5},
    {"github", "GitHub", 6}, {"fallback", "Any other type", 7}
}};
struct BadgeColor { std::string_view name, value; unsigned hex; };
inline constexpr std::array<BadgeColor, 12> colors{{
    {"Gold", "#f2d16b", 0xf2d16b}, {"Lavender", "#c7a6fa", 0xc7a6fa}, {"Sky blue", "#89c9f0", 0x89c9f0},
    {"Orange", "#f5a25d", 0xf5a25d}, {"Pink", "#f29bd0", 0xf29bd0}, {"Green", "#a8dc8a", 0xa8dc8a},
    {"Silver", "#c9d3e4", 0xc9d3e4}, {"Slate", "#98a5bb", 0x98a5bb}, {"Turquoise", "#5fd6c4", 0x5fd6c4},
    {"Coral", "#f47c74", 0xf47c74}, {"Olive", "#a8a04f", 0xa8a04f}, {"Periwinkle", "#8a9bff", 0x8a9bff}
}};
inline constexpr std::array<std::string_view, 3> lanyards{"Solid", "Striped", "Clip only"};
inline constexpr std::array<std::string_view, 3> backgrounds{"Plain", "Dots", "Corner"};

int typeFor(std::string_view role);

struct BadgeLook {
    int color = 0, lanyard = 0, background = 0;
    bool operator==(const BadgeLook&) const = default;
};

class Settings {
    using Looks = std::array<BadgeLook, types.size()>;
    Looks looks{};
    std::filesystem::path path;
    bool hasGoodSettings = false;
    bool damaged = false;

public:
    int selected = 0;
    BadgeLook draft;
    std::string notice;

    Settings();
    void load(std::filesystem::path file);
    const BadgeLook& saved(int type) const { return looks.at(type); }
    bool dirty() const { return draft != saved(selected); }
    std::string readWarning() const;
    void select(int type);
    int colorOwner(int color) const;
    void reset();
    void cancel();
    bool save();
};

} // namespace studio
