// Follows one agent's session log so its work can be shown as it happens.
#pragma once
#include "model.hpp"
#include <filesystem>

struct Step {
    enum Kind { Say, Tool, Result, Error, State } kind = State;
    int64_t time = 0;
    std::string title, detail;
    float height = 0, width = 0;  // Remembered by the window between paints.
};

// Reads one log line from Codex or Claude. Most lines are bookkeeping and give no steps.
std::vector<Step> readSteps(const std::string& line);

class LiveLog {
    std::string id, pending;
    std::filesystem::path file;
    int64_t offset = 0;
public:
    std::vector<Step> steps;  // Oldest first.
    std::string problem;
    // Switches to this session if needed, then reads what was added. True if steps arrived.
    bool follow(const Session& s);
};
