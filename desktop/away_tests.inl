#include "away.hpp"
static void testAway() {
    using namespace away;
    auto sample = [](const string& name, const string& left, int minutes, int recorded = -1) {
        std::ifstream in("../tests/away/case"+name+".jsonl");
        if (!in) in.open("tests/away/case"+name+".jsonl");
        CHECK(in.good());
        std::ostringstream log;
        log << in.rdbuf();
        auto lines = readLog(log.str());
        order(lines);
        int64_t start = parseTime(left);
        return summarize(lines,{start,start+minutes*60000},start+(recorded<0?minutes:recorded)*60000);
    };
    auto c = sample("1","2026-12-14T18:20:00Z",40);
    CHECK(c.gaps.size()==1 && c.gaps[0].first==parseTime("2026-12-14T18:44:00Z") && c.gaps[0].second-c.gaps[0].first==600000);
    CHECK(c.replies==1 && c.turns.begin()->first=="F:\\Sample_Lab|programmer" && c.turns.begin()->second[0]==parseTime("2026-12-14T18:41:30Z"));
    CHECK(c.stops.size()==1 && c.stops[0].agent=="F:\\Sample_Lab|process engineer" && c.stops[0].at==parseTime("2026-12-14T18:33:00Z"));
    CHECK(c.tasks.size()==1 && c.tasks[0].agent=="F:\\Garden_Desk|student" && c.tasks[0].task=="dr-t7" && c.tasks[0].at==parseTime("2026-12-14T18:57:00Z"));
    c = sample("2","2026-12-15T15:00:00Z",14);
    CHECK(!c.replies && c.tasks.empty() && c.stops.empty() && c.gaps.empty());
    c = sample("3","2026-12-15T04:40:00Z",55);
    CHECK(c.gaps.size()==1 && c.gaps[0].second-c.gaps[0].first==300000 && c.stops.size()==1 && c.replies==1 && c.tasks.size()==1 && c.tasks[0].task=="sim-t14");
    c = sample("4a","2026-12-16T14:00:00Z",20);
    CHECK(c.replies==1 && c.turns.begin()->second[0]==parseTime("2026-12-16T14:00:00.001Z") && c.tasks.size()==1 && c.tasks[0].task=="ah-t21");
    c = sample("4b","2026-12-16T16:00:00Z",30);
    CHECK(c.gaps.size()==1 && c.gaps[0].first==parseTime("2026-12-16T16:00:00Z") && c.gaps[0].second-c.gaps[0].first==360000 && c.replies==1);
    c = sample("5","2026-12-17T15:00:00Z",50);
    CHECK(c.replies==2 && c.stops.size()==2 && c.stops[0].at==parseTime("2026-12-17T15:08:00Z"));
    CHECK(c.stops.size()==2 && c.tasks.size()==1 && c.stops[1].since==parseTime("2026-12-17T15:28:00Z") && c.stops[1].since==c.tasks[0].since && c.stops[1].at==parseTime("2026-12-17T15:38:00Z"));
    c = sample("6","2026-12-17T20:00:00Z",40,12);
    CHECK(c.replies==1 && c.gaps.size()==1 && c.gaps[0].second-c.gaps[0].first==28*60000);
    History h;
    CHECK(!h.observe(10000,true) && !h.observe(10000+14*60000,false));
    CHECK(h.observe(10000+29*60000,false) && h.observe(10000+44*60000,true));
    History restored;
    CHECK(restored.load(h.encode(),h.last) && restored.periods.size()==2 && !restored.periods.front().closed && restored.periods.back().closed);
    restored.periods.clear();
    CHECK(h.load(restored.encode(),restored.last) && h.periods.empty() && !h.observe(restored.last+1,true));
    CHECK(!h.load("broken",restored.last) && !h.load("1000 1\n900 200 0",restored.last));
    c = summarize({}, {1000,1000+threshold}, 1000+threshold);
    CHECK(c.gaps.size()==1 && c.gaps[0].second-c.gaps[0].first==threshold);
    vector<LogLine> log{{1000,"","","on"},{2000,"A|a","s","idle"},{3000,"A|a","s","busy"},{4000,"A|a","s","turn"},{5000,"A|a","t","turn"}};
    c = summarize(log, {1000,1000+threshold}, 1000+threshold);
    CHECK(c.stops.empty() && c.turns.size()==1 && c.replies==2);
}
