// R22: agents put up for promotion without an idea, from board/promotion-candidates.json. Included by reviews.inl.
// Each is shown and decided like an idea whose id is "candidate-<agent>", so decisions share one file.
static const string candidatePrefix = "candidate-";
static vector<PromotionReview> candidates;
static std::map<string, vector<string>> suggestedProjects;  // By id.
static bool candidatesRead = true;
static std::pair<std::filesystem::file_time_type, uintmax_t> candidateStamp;
static auto candidateFile() { return std::filesystem::path(root) / "board" / "promotion-candidates.json"; }
static bool isCandidate(const PromotionReview& r) { return r.id.starts_with(candidatePrefix); }

static void refreshCandidates() {
    std::error_code ec, none;
    const std::pair stamp{std::filesystem::last_write_time(candidateFile(), ec), std::filesystem::file_size(candidateFile(), none)};
    if (stamp == candidateStamp && candidatesRead) return;
    candidateStamp = stamp;
    candidates.clear();
    suggestedProjects.clear();
    candidatesRead = true;
    if (!std::filesystem::exists(candidateFile(), ec) && !ec) return;
    try {
        std::ifstream in(candidateFile(), std::ios::binary);
        if (!in) throw std::runtime_error("unreadable");
        const Json file = Json::parse(string(std::istreambuf_iterator<char>(in), {}));
        const auto lines = [](const Json& list) { vector<string> out; for (auto* v : list.items()) out.push_back(hideSecrets(v->str())); return out; };
        for (auto* c : file["candidates"].items()) {
            const string agent = (*c)["agent"].str(), to = (*c)["to"].str(), workspace = file["workspace"].str();
            if (agent.empty() || workspace.empty() || (to != "Specialist" && to != "Lead-eligible")) throw std::runtime_error("incomplete");
            PromotionReview r{workspace, candidatePrefix + agent, agent + " to " + to, hideSecrets((*c)["reason"].str()), agent,
                              {{agent, (*c)["role"].str(), "claude", Rank::Student, lines((*c)["ideas"]), lines((*c)["projects"])}}, int64_t(file["updated"].number)};
            suggestedProjects[r.id] = lines((*c)["suggested"]);
            candidates.push_back(r);
        }
    } catch (const std::exception&) {
        candidates.clear();
        suggestedProjects.clear();
        candidatesRead = false;
    }
}

// Everything the Promotions page asks about. A candidate leaves the list once the manager has recorded the promotion.
static vector<PromotionReview> allReviews() {
    refreshCandidates();
    vector<PromotionReview> out;
    for (auto r : candidates)
        for (auto& p : snapshot.projects) {
            if (appKey(p.path) != appKey(r.workspace)) continue;
            auto& m = r.members[0];
            m.rank = rankOf(m.name, p.board.promotions);
            if (m.rank < (r.title.ends_with(" to Specialist") ? Rank::Specialist : Rank::LeadEligible)) out.push_back(r);
        }
    for (auto& r : promotionReviews(snapshot)) out.push_back(r);
    return out;
}
