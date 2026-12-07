// Checks the snapshot rules. With a file argument, also prints what the window would show for it.
#include "json.hpp"
#include "live.hpp"
#include "manage.hpp"
#include "model.hpp"
#include <fstream>
#include <iostream>
#include <sstream>

static int failures = 0;
#define CHECK(x) do { if (!(x)) { ++failures; std::cout << "FAIL line " << __LINE__ << ": " #x "\n"; } } while (0)

int main(int argc, char** argv) {
    CHECK(parseTime("1970-01-01T00:00:01.5Z") == 1500);
    CHECK(parseTime("2026-12-07T02:59:55.0397923Z") == 1796612395039LL);
    CHECK(parseTime("2026-12-07T02:59:55-05:00") - parseTime("2026-12-07T02:59:55Z") == 5 * 3600000);
    CHECK(parseTime("") == 0);

    CHECK(plainText("please  fix\nthe **map**") == "Fix the map");
    CHECK(plainText("See [Viewer](https://x.test/a) now") == "See Viewer now");
    CHECK(plainText("See [Viewer](https://x.te") == "See Viewer");
    CHECK(plainText("Gauss gAAAAAbc_-= done") == "Gauss done");
    CHECK(plainText("gAAAAAbc").empty());
    CHECK(plainText("<system>hi").empty());
    CHECK(plainText("Awaiting a recorded assignment").empty());

    CHECK(Json::parse(R"({"a":"\u00b7\ud83d\ude00"})")["a"].str() == "·😀");
    CHECK(Json::parse(R"(["\ud83d..."])").array[0].str() == "\xEF\xBF\xBD...");
    bool threw = false;
    try { Json::parse("{\"a\":"); } catch (const std::exception&) { threw = true; }
    CHECK(threw);

    const std::string file = R"json(window.officeSnapshot = {"updated":"2026-12-07T03:00:00Z","primaryWorkspace":"F:\\Main",
      "requirements":[{"id":"R1","title":"One","proven":true,"priority":"Must","blocker":"none","score":90,"remaining":[]},{"id":"R2","title":"Two","proven":false,"priority":"Must","blocker":"none","score":"45","remaining":["Verify acceptance test"]}],
      "confidence":45,"deliveries":[{"date":"2026-12-06","title":"Fits","status":"Awaiting customer review"}],
      "dashboard":{"scope":"S","coverage":"C","gate":70,"issues":[],"tokens":[{"owner":"Gauss","total":1234567},{"owner":"PM","total":null},{"owner":null,"total":1000}]},
      "portfolio":[{"path":"F:\\Main","hasLedger":true,"requirements":[{"id":"R1","title":"One","proven":true,"priority":"Must","remaining":[]},{"id":"R2","title":"Two","proven":false,"priority":"Must","remaining":["Verify acceptance test"]},{"id":"R3","title":"Three","priority":"Must (proposed)"}],"git":{"branch":"main","status":"ok","changes":3,"checked":"2026-12-07T03:00:00Z"},
        "tasks":[{"id":"done-1","owner":"Gauss","title":"Done","status":"complete"},{"id":"map-1","owner":"Gauss","title":"Draw the map","status":"active"}]}],
      "events":[{"time":"2026-12-07T02:59:50Z","actor":"c1","peer":"/root","sharedTask":"gAAAAAxyz","delegation":false}],
      "agents":[
        {"id":"root","name":"Project lead","role":"Project lead","workspace":"F:\\Main","active":false,"time":"2026-12-07T02:00:00Z","task":"Plan"},
        {"id":"c1","name":"Gauss","role":"programmer","parent":"root","workspace":"F:\\Main","active":true,"time":"2026-12-07T02:59:50Z","task":"Do map-1 now",
          "history":{"task":"x","summary":"ok","time":"2026-12-07T01:00:00Z","requirements":"R1 R12"}},
        {"id":"c2","name":"Old","role":"student","workspace":"F:\\Main","active":true,"time":"2026-12-07T01:00:00Z","task":""},
        {"id":"agent-9","name":"Ada","role":"designer","workspace":"F:\\Other","active":true,"time":"2026-12-07T02:59:50Z","task":"Ask","request":{"kind":"question","text":"Which color?"}}
      ]};)json";
    const Snapshot s = readSnapshot(file);
    const int64_t now = parseTime("2026-12-07T03:00:05Z");
    auto agent = [](const View& v, const char* id) { for (auto& a : v.agents) if (a.id == id) return a; return Agent{}; };

    View v = buildView(s, "", now);
    CHECK(v.fresh && v.workspace == "F:\\Main" && v.floors.size() == 2 && v.floors[0].name == "Main");
    CHECK(v.agents[0].id == "programmer" && v.agents[0].working.size() == 1);
    CHECK(v.agents[0].working[0]->task == "Draw the map");
    CHECK(v.agents[0].history[0]->requirements.size() == 2);
    // A message in the last 30 seconds puts both sides in the meeting room.
    CHECK(agent(v, "programmer").status == "Collaborating" && agent(v, "programmer").room == 4);
    CHECK(agent(v, "project lead").status == "Collaborating" && agent(v, "project lead").partner == "Gauss");
    CHECK(agent(v, "student").status == "No recent activity" && agent(v, "student").room == 3);
    CHECK(agent(v, "github-status").git->changes == 3);
    CHECK(v.records[0].note == "Gauss sent an update to Project lead");
    CHECK(v.tasks[0].id == "map-1");
    CHECK(v.waiting.size() == 1 && v.waiting[0].workspace == "F:\\Other");
    CHECK(agent(buildView(s, "F:\\Other", now), "designer").status == "Awaiting response");
    // Ten seconds on, the snapshot is stale and nobody may look busy.
    View stale = buildView(s, "", now + 10000);
    CHECK(!stale.fresh && agent(stale, "programmer").status == "Disconnected" && agent(stale, "programmer").working.empty());
    CHECK(buildView(Snapshot{}, "", now).agents.empty());

    auto steps = readSteps(R"({"type":"assistant","timestamp":"2026-12-07T03:00:00Z","message":{"content":[{"type":"thinking","thinking":""},{"type":"text","text":"Hi"},{"type":"tool_use","name":"Bash","input":{"command":"ls","description":"List"}}]}})");
    CHECK(steps.size() == 2 && steps[0].kind == Step::Say && steps[0].detail == "Hi" && steps[1].title == "Bash" && steps[1].detail == "ls");
    steps = readSteps(R"({"type":"user","message":{"content":[{"type":"tool_result","is_error":true,"content":[{"type":"text","text":"\u001b[31mNo\u001b[0m file"}]}]}})");
    CHECK(steps.size() == 1 && steps[0].kind == Step::Error && steps[0].detail == "No file");
    steps = readSteps(R"({"type":"response_item","payload":{"type":"function_call","name":"send_message","arguments":"{\"message\":\"gAAAAabc\"}"}})");
    CHECK(steps.size() == 1 && steps[0].kind == Step::Tool && steps[0].detail == "(encrypted)");
    steps = readSteps(R"({"type":"response_item","payload":{"type":"message","role":"assistant","content":[{"type":"output_text","text":"Done"}]}})");
    CHECK(steps.size() == 1 && steps[0].detail == "Done");
    CHECK(readSteps(R"({"type":"response_item","payload":{"type":"reasoning"}})").empty());
    CHECK(readSteps("{broken").empty());

    const Management g = buildManagement(s, now, [](int64_t) { return std::string("T"); });
    CHECK(g.metrics[0].value == "45%" && g.metrics[1].value == "50%" && g.metrics[2].value == "50%" && g.metrics[3].value == "50%" && g.metrics[4].value == "1");
    CHECK(g.tokenTotal == "1,235,567");
    CHECK(g.usage.rows.size() == 3 && g.usage.rows[0].cells[3] == "1,234,567" && g.usage.rows[1].cells[3] == "Unknown" && g.usage.rows[2].cells[0] == "Unattributed");
    CHECK(g.unmet.rows.size() == 1 && g.unmet.rows[0].cells[0] == "R2" && g.requirements.rows.size() == 3);
    CHECK(g.requirements.rows[0].extra.find("Gauss") != std::string::npos);
    CHECK(g.agents.rows.size() == 1 && g.agents.rows[0].cells[2] == "1 / 2" && g.completed == .5f);
    CHECK(g.groups.rows.size() == 2 && g.groups.rows[0].cells[0] == "Draw the map");
    CHECK(grouped(0) == "0" && grouped(999) == "999" && grouped(1000) == "1,000");

    if (argc > 1) {
        std::ifstream in(argv[1], std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        const Snapshot real = readSnapshot(text.str());
        for (auto& f : buildView(real, "", real.updated + 1000).floors) {
            View r = buildView(real, f.path, real.updated + 1000);
            std::cout << f.name << ": " << r.records.size() << " activities, " << r.tasks.size() << " tasks\n";
            for (auto& a : r.agents) std::cout << "  " << a.name << " | " << a.status << " | sessions " << a.members.size() << " | turns " << a.history.size() << "\n";
        }
        // The newest session of each role, as Live work would open it.
        for (auto& f : buildView(real, "", real.updated).floors)
            for (auto& a : buildView(real, f.path, real.updated).agents) {
                if (a.members.empty()) continue;
                LiveLog log;
                log.follow(*a.members[0]);
                std::cout << f.name << " / " << a.members[0]->label() << ": " << log.steps.size() << " steps " << log.problem << "\n";
                for (size_t i = log.steps.size() > 2 ? log.steps.size() - 2 : 0; i < log.steps.size(); ++i)
                    std::cout << "    " << log.steps[i].title << " | " << log.steps[i].detail.substr(0, 90) << "\n";
            }
    }
    std::cout << (failures ? "Tests failed\n" : "All tests passed\n");
    return failures != 0;
}
