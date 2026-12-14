// The Management tab's content, worked out from the snapshot. Follows management.js and dashboard.js.
#pragma once
#include "model.hpp"
#include <functional>

struct Row {
    std::vector<std::string> cells;
    std::string key, extra;         // Rows with extra text can be opened.
    float part = 0, whole = 0;      // Bar lengths, as fractions of the column.
    std::vector<std::string> tags;  // Roles, for the activity filter.
    float height = 0, opened = 0, width = 0;  // Remembered by the window between paints.
    struct Line { std::string id; size_t at = 0, size = 0; };
    std::vector<Line> tasks = {};   // R26: each task's ID, and where its line is in extra.
};
struct Table {
    std::vector<std::string> head;
    std::vector<float> weights;
    std::string empty = "No records available";
    int bar = -1;                   // Column that also draws the row's bar.
    std::vector<Row> rows;
};
struct Metric { std::string title, value, detail; float part = -1; };  // Below 0 draws no meter.
struct Management {
    std::vector<Metric> metrics;
    std::vector<std::pair<std::string, std::string>> roles;  // Id and name, for the activity filter.
    std::string primary, completion, ledgerNote, scopeSummary, taskScope, tokenTotal, tokenCoverage, issues;
    float completed = 0;
    Table workspaces, git, groups, agents, unmet, requirements, usage, directory, summaries, deliveries, activity;
};

// `when` turns Unix milliseconds into local text.
Management buildManagement(const Snapshot& s, int64_t now, const std::function<std::string(int64_t)>& when);
std::string grouped(int64_t n);  // 12,345
