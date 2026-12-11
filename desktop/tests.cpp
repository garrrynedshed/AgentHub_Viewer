// Checks the snapshot rules. With a file argument, also prints what the window would show for it.
#include "board.hpp"
#include "json.hpp"
#include "live.hpp"
#include "manage.hpp"
#include "model.hpp"
#include "office_layout.hpp"
#include "run_stats.hpp"
#include "studio.hpp"
#include "studio_skills.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <windows.h>

static int failures = 0;
#define CHECK(x) do { if (!(x)) { ++failures; std::cout << "FAIL line " << __LINE__ << ": " #x "\n"; } } while (0)

#include "floor_tests.inl"

int main(int argc, char** argv) {
    office::Layout layout;
    CHECK(layout.valid() && layout.width() == 862 && layout.height() == 706);
    CHECK(layout.room(4).x == 310 && layout.room(4).y == 258);
    CHECK(layout.slotCount() == 9 && layout.roomAt(6) == -1);
    CHECK(layout.moveRoom(0, 4) && layout.roomAt(0) == 4 && layout.slotFor(0) == 4);
    CHECK(layout.moveRoom(4, 8) && layout.roomAt(4) == -1 && layout.slotFor(0) == 8);
    CHECK(!layout.moveRoom(4, 7) && !layout.moveRoom(8, 8) && !layout.moveRoom(8, 9));
    CHECK(layout.addRoom(7) && layout.count == 7 && layout.roomAt(7) == 6);
    CHECK(!layout.addRoom(8) && !layout.addRoom(9));
    CHECK(layout.addRoom() && layout.slotFor(7) == 4);
    layout.columns = 4;
    CHECK(layout.slotCount() == 12 && layout.slotFor(0) == 8 && layout.slotFor(7) == 4);

    std::stringstream savedLayout;
    savedLayout << layout;
    office::Layout reopened;
    CHECK(bool(savedLayout >> reopened) && reopened.valid() && reopened.columns == 4 && reopened.count == 8);
    for (int i = 0; i < layout.count; ++i) CHECK(layout.slotFor(i) == reopened.slotFor(i));
    std::istringstream oldLayout("2 7\n");
    CHECK(bool(oldLayout >> reopened) && reopened.columns == 2 && reopened.count == 7 && reopened.slotFor(6) == 6);
    std::istringstream oldSlotLayout("4 8\n8 1 2 3 0 5 7 4\n");
    CHECK(bool(oldSlotLayout >> reopened) && reopened.columns == 4 && reopened.count == 8);
    CHECK(reopened.slotFor(0) == 8 && reopened.slotFor(7) == 4);
    CHECK(reopened.roomType(7) == office::RoomType::Unassigned);
    std::istringstream duplicateRoomSlot("3 6\n0 1 2 3 4 4\n");
    CHECK(!(duplicateRoomSlot >> reopened) && reopened.columns == 4 && reopened.count == 8);
    std::istringstream partialRoomSlots("3 6\n0 1");
    CHECK(!(partialRoomSlots >> reopened) && reopened.columns == 4 && reopened.count == 8);

    office::Layout editable;
    int addedId = -1;
    CHECK(!editable.canDeleteRoom(0) && !editable.deleteRoom(0) && !editable.deleteRoom(6));
    CHECK(!editable.setRoomType(0, office::RoomType::Office));
    CHECK(!editable.setRoomType(6, office::RoomType::Office));
    CHECK(editable.addRoom() && editable.addRoom() && editable.addRoom());
    CHECK(editable.addRoom(11, &addedId) && addedId == 9 && editable.count == 10);
    CHECK(editable.setRoomType(7, office::RoomType::Workshop));
    CHECK(!editable.setRoomType(7, static_cast<office::RoomType>(99)));
    CHECK(editable.moveRoom(7, 8) && editable.roomAt(8) == 7);
    CHECK(editable.roomType(editable.roomAt(8)) == office::RoomType::Workshop);
    CHECK(editable.canDeleteRoom(6) && editable.deleteRoom(6) && editable.slotFor(6) == -1);
    CHECK(editable.deleteRoom(11) && editable.count == 8 && editable.roomAt(11) == -1);
    CHECK(editable.slotCount() == 12 && editable.roomAt(8) == 7 && editable.roomAt(7) == 8);
    std::stringstream deletedLayout;
    deletedLayout << editable;
    CHECK(bool(deletedLayout >> reopened) && reopened.valid() && reopened.count == 8);
    CHECK(reopened.slotCount() == 12 && reopened.roomAt(11) == -1 && reopened.roomAt(8) == 7);
    CHECK(reopened.roomType(7) == office::RoomType::Workshop);
    CHECK(reopened.deleteRoom(8) && reopened.roomType(7) == office::RoomType::Unassigned);
    CHECK(reopened.addRoom(11, &addedId) && addedId == 6);
    CHECK(reopened.addRoom(8, &addedId) && addedId == 7 && reopened.roomType(7) == office::RoomType::Unassigned);

    std::ostringstream untypedSlots;
    untypedSlots << "3 6\nv2 12\n0 1 2 3 4 5";
    for (int id = office::roleRooms; id < office::maxRooms; ++id) untypedSlots << " -1";
    std::istringstream oldDeletedSlots(untypedSlots.str());
    CHECK(bool(oldDeletedSlots >> reopened) && reopened.slotCount() == 12 && reopened.count == 6);
    CHECK(reopened.roomType(0) == office::RoomType::Unassigned);

    office::Layout selectedGrid;
    CHECK(selectedGrid.setGrid(4, 4) && selectedGrid.slotCount() == 16);
    CHECK(selectedGrid.addOffices(15, 5) == 8 && selectedGrid.count == 14);
    CHECK(selectedGrid.roomAt(5) == 5 && selectedGrid.roomAt(8) == -1);
    const int cornerOffice = selectedGrid.roomAt(15);
    CHECK(cornerOffice >= office::roleRooms && selectedGrid.roomType(cornerOffice) == office::RoomType::Office);
    CHECK(!selectedGrid.setGrid(3, 4) && selectedGrid.slotFor(cornerOffice) == 15);
    CHECK(selectedGrid.setGrid(3, 5) && selectedGrid.slotFor(cornerOffice) == 8);
    CHECK(selectedGrid.deleteRoom(8) && selectedGrid.slotCount() == 15);
    selectedGrid.palette = 2;
    std::stringstream gridSettings;
    gridSettings << selectedGrid;
    CHECK(bool(gridSettings >> reopened) && reopened.columns == 3 && reopened.rows == 5 && reopened.palette == 2);
    CHECK(reopened.slotCount() == 15 && reopened.roomAt(8) == -1);
    CHECK(reopened.roomType(reopened.roomAt(6)) == office::RoomType::Office);
    CHECK(!reopened.addRoom(15) && reopened.addOffices(-1, 0) == 0);
    office::Layout largeGrid;
    CHECK(largeGrid.setGrid(4, 8) && largeGrid.addOffices(0, 31) == -1);
    CHECK(largeGrid.count == office::roleRooms && largeGrid.roomAt(31) == -1);

    office::Layout assignedOffices;
    const std::string floorA = R"(F:\Project One)";
    const std::string floorB = R"(F:\Project Two)";
    CHECK(assignedOffices.addRoom(6));
    CHECK(assignedOffices.assignOffice(floorA, "programmer", 6));
    CHECK(assignedOffices.assignOffice(floorA, "designer", 6));
    CHECK(assignedOffices.assignOffice(floorB, "programmer", 3));
    CHECK(!assignedOffices.assignOffice(floorA, "programmer", 7));
    CHECK(assignedOffices.moveRoom(6, 8) && assignedOffices.roomAt(8) == 6);
    std::stringstream savedOffices;
    savedOffices << assignedOffices;
    CHECK(bool(savedOffices >> reopened) && reopened.slotFor(6) == 8);
    CHECK(reopened.officeFor(floorA, "programmer") == 6);
    CHECK(reopened.officeFor(floorA, "designer") == 6);
    CHECK(reopened.officeFor(floorB, "programmer") == 3);
    CHECK(reopened.assignOffice(floorA, "designer", -1));
    CHECK(reopened.officeFor(floorA, "designer") == -1);
    CHECK(reopened.deleteRoom(8) && reopened.addRoom(8));
    CHECK(reopened.officeFor(floorA, "programmer") == -1);
    CHECK(reopened.officeFor(floorB, "programmer") == 3);

    for (int columns = 1; columns <= office::maxColumns; ++columns) {
        office::Layout arranged{columns, office::maxRooms};
        CHECK(arranged.valid() && !arranged.addRoom());
        CHECK(arranged.slotCount() % columns == 0);
        for (int i = 0; i < arranged.slotCount(); ++i) {
            auto room = arranged.room(i);
            CHECK(room.x >= 0 && room.y >= 0);
            CHECK(room.x + room.w < arranged.width() && room.y + room.h < arranged.height());
            if (i >= columns) {
                auto above = arranged.room(i - columns);
                CHECK(above.y + above.h < room.y);
            }
            if (i % columns) {
                auto left = arranged.room(i - 1);
                CHECK(left.x + left.w < room.x);
            }
        }
    }
    CHECK(!(office::Layout{0, 6}).valid());
    CHECK(!(office::Layout{3, 5}).valid());

    office::Layout hallGrid;
    CHECK(hallGrid.setGrid(8, 4));
    CHECK(hallGrid.hallY(0) == hallGrid.hallY(8) && hallGrid.hallY(16) > hallGrid.hallY(8));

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
    CHECK(v.agents[0].working[0]->statusText(true, true) == "Working on this assignment");
    const auto providers = readSnapshot(R"json({"agents":[
      {"id":"12345678-1234-1234-1234-123456789abc","provider":"claude","state":"finished","action":"Checked the model"},
      {"id":"87654321-1234-1234-1234-123456789abc","provider":"codex","state":"stopped","skills":["arena","pm"]},
      {"id":"agent-1","provider":"claude","active":true,"request":{"kind":"question","text":"Which color?"}}
    ]})json");
    CHECK(providers.sessions.size() == 3);
    CHECK(!providers.sessions[0].codex() && providers.sessions[0].label().find("Claude Code") != std::string::npos);
    CHECK(providers.sessions[0].statusText(true, false) == "Finished the last turn");
    CHECK(providers.sessions[1].codex() && providers.sessions[1].statusText(true, false) == "The last turn was stopped");
    CHECK(providers.sessions[1].skills == (std::vector<std::string>{"arena", "pm"}));
    CHECK(providers.sessions[2].statusText(true, true) == "Waiting for your answer");
    CHECK(providers.sessions[2].statusText(false, false) == "Activity feed disconnected");
    CHECK(v.agents[0].history[0]->requirements.size() == 2);
    // A message in the last 30 seconds puts both sides in the meeting room.
    CHECK(agent(v, "programmer").status == "Collaborating" && agent(v, "programmer").room == 4);
    CHECK(agent(v, "project lead").status == "Collaborating" && agent(v, "project lead").partner == "Programmer Gauss");
    const auto lead = agent(v, "project lead"), programmer = agent(v, "programmer");
    CHECK(lead.supervisors.empty() && lead.reports.size() == 1 && lead.reports[0]->id == "c1");
    CHECK(programmer.reports.empty() && programmer.supervisors.size() == 1 && programmer.supervisors[0]->id == "root");
    CHECK(agent(v, "student").supervisors.empty());
    CHECK(agent(v, "student").status == "No recent activity" && agent(v, "student").room == 3);
    CHECK(agent(v, "github-status").git->changes == 3);
    CHECK(v.records[0].note == "Gauss sent an update to Project lead");
    CHECK(v.tasks[0].id == "map-1");
    CHECK(v.waiting.size() == 1 && v.waiting[0].workspace == "F:\\Other");
    CHECK(agent(buildView(s, "F:\\Other", now), "designer").status == "Awaiting response");
    Snapshot idlePrimary = s;
    for (auto& session : idlePrimary.sessions) if (session.workspace == idlePrimary.primary) session.active = false;
    const View activeFloor = buildView(idlePrimary, "", now);
    CHECK(activeFloor.workspace == "F:\\Other" && agent(activeFloor, "designer").status == "Awaiting response");
    CHECK(buildView(idlePrimary, idlePrimary.primary, now).workspace == idlePrimary.primary);
    CHECK(buildView(idlePrimary, "", now + 10000).workspace == idlePrimary.primary);
    // Ten seconds on, the snapshot is stale and nobody may look busy.
    View stale = buildView(s, "", now + 10000);
    CHECK(!stale.fresh && agent(stale, "programmer").status == "Disconnected" && agent(stale, "programmer").working.empty());
    CHECK(agent(stale, "programmer").supervisors.empty() && agent(stale, "project lead").reports.empty());

    Snapshot nested = s;
    nested.sessions[2].parent = "root"; // Too old to be visible as a live report.
    nested.sessions[3].parent = "c1";   // The next delegate opened a different workspace.
    auto main = buildView(nested, "F:\\Main", now);
    auto other = buildView(nested, "F:\\Other", now);
    CHECK(agent(main, "project lead").reports.size() == 1);
    const auto reports = agent(main, "programmer").reports;
    const auto supervisors = agent(other, "designer").supervisors;
    CHECK(reports.size() == 1 && reports[0]->id == "agent-9");
    CHECK(supervisors.size() == 1 && supervisors[0]->id == "c1");
    nested.sessions[3].parent = "missing";
    CHECK(agent(buildView(nested, "F:\\Other", now), "designer").supervisors.empty());

    using studio::typeFor;
    const int programmerType = typeFor("Video  Programmer"), designerType = typeFor("designer");
    CHECK(programmerType == typeFor("assistant_programmer") && programmerType == typeFor("Programmer"));
    CHECK(typeFor("Github_STATUS") == -1 && typeFor("visual_designer") == typeFor("Visual Designer"));
    namespace fs = std::filesystem;
    auto directory = fs::temp_directory_path() / ("agenthub-studio-test-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(GetTickCount64()));
    CHECK(fs::create_directory(directory));
    auto settingsFile = directory / "badge-settings.json";
    studio::Settings looks;
    looks.load(settingsFile);
    looks.select(programmerType);
    const int original = looks.draft.color;
    looks.draft = {8, 1, 1};
    CHECK(looks.dirty() && looks.save());
    looks.select(designerType);
    looks.draft.color = original;
    CHECK(looks.save());
    looks.select(programmerType);
    looks.reset();
    const studio::BadgeLook partial{8, 0, 0};
    CHECK(looks.draft == partial && looks.notice.find("Designer") != std::string::npos && looks.save());
    studio::Settings disk;
    disk.load(settingsFile);
    CHECK(disk.saved(programmerType) == partial && disk.saved(designerType).color == original);
    looks.draft.color = 9;
    disk.select(designerType);
    disk.draft.color = 9;
    CHECK(disk.save());
    CHECK(!looks.save() && looks.draft.color == 9 && looks.saved(programmerType) == partial);
    looks.cancel();
    CHECK(!looks.dirty());
    looks.reset();
    CHECK(looks.save()); // Still using the current in-memory color selection.
    looks.reset();       // Now sees the designer's updated saved color.
    CHECK(looks.draft.color == original && looks.save());
    disk.load(settingsFile);
    CHECK(disk.saved(programmerType).color == original);
    HANDLE lock = CreateFileW(settingsFile.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(lock != INVALID_HANDLE_VALUE);
    looks.draft.color = 10;
    CHECK(!looks.save() && looks.draft.color == 10 && looks.saved(programmerType).color == original);
    if (lock != INVALID_HANDLE_VALUE) CloseHandle(lock);
    std::ofstream(settingsFile, std::ios::binary | std::ios::trunc) << "damaged";
    looks.load(settingsFile);
    CHECK(looks.saved(designerType).color == 9 && looks.notice.find("last good") != std::string::npos);
    looks.select(programmerType);
    CHECK(looks.readWarning().find("last good") != std::string::npos);
    looks.draft.color = 10;
    CHECK(looks.save());
    CHECK(looks.readWarning().empty());
    size_t backups = 0;
    for (const auto& entry : fs::directory_iterator(directory)) {
        if (entry.path() == settingsFile) continue;
        std::ifstream input(entry.path(), std::ios::binary);
        std::string bytes;
        input >> bytes;
        input.close();
        CHECK(bytes == "damaged");
        ++backups;
        fs::remove(entry.path());
    }
    CHECK(backups == 1);
    fs::remove(settingsFile);
    fs::remove(directory);

    studio::SkillCatalog catalog;
    catalog.load(fs::exists("studio-skills.json") ? fs::path(".") : fs::path(".."));
    size_t skillStatements = 0;
    for (const std::string_view role : {"project-manager", "programmer", "designer", "visual-designer", "student", "github"}) {
        const auto* card = catalog.find(role);
        CHECK(card != nullptr);
        if (card) skillStatements += card->statements.size();
    }
    CHECK(skillStatements == 52 && catalog.find("fallback") == nullptr);
    fs::create_directories(directory / "workspace" / "arena");
    fs::create_directories(directory / "personal" / "arena");
    std::ofstream(directory / "workspace" / "arena" / "SKILL.md", std::ios::binary)
        << "\xef\xbb\xbf---\r\nname: 'arena'\r\ndescription: >-\r\n  Inspect Arena models\r\n  and compare expressions.\r\n---\r\n";
    std::ofstream(directory / "personal" / "arena" / "SKILL.md")
        << "---\nname: arena\ndescription: Personal duplicate\n---\n";
    std::ofstream(directory / "programmer.toml")
        << "name = \"programmer\"\ndescription = \"Build a discrete event model.\"\n";
    auto codexSkills = studio::loadCodexSkills({directory / "missing", directory / "workspace", directory / "personal"});
    CHECK(codexSkills.size() == 1);
    if (!codexSkills.empty()) {
        CHECK(codexSkills.front().name == "arena");
        CHECK(codexSkills.front().description == "Inspect Arena models and compare expressions.");
    }
    CHECK(studio::codexRoleDescription(directory / "programmer.toml") == "Build a discrete event model.");
    CHECK(studio::skillValue(" 'the format''s skill' ") == "the format's skill");
    auto flow = studio::preloadSkill("---\r\nname: programmer\r\nskills: [existing]\r\n---\r\nBody\r\n", "agenthub-arena");
    CHECK(flow && *flow == "---\r\nname: programmer\r\nskills: [existing, agenthub-arena]\r\n---\r\nBody\r\n");
    CHECK(!studio::preloadSkill("---\nname: a\nskills: *unsupported\n---\n", "agenthub-arena"));
    const auto claudeAgent = directory / ".claude" / "agents" / "programmer.md";
    fs::create_directories(claudeAgent.parent_path());
    std::ofstream(claudeAgent, std::ios::binary) << "---\nname: programmer\nskills:\n  - existing\n---\nRole body\n";
    if (!codexSkills.empty()) {
        CHECK(studio::enableClaudeSkill(directory, "programmer", codexSkills.front()).starts_with("Enabled "));
        CHECK(studio::enableClaudeSkill(directory, "programmer", codexSkills.front()).starts_with("Enabled "));
    }
    CHECK(studio::readSkillFile(claudeAgent) == "---\nname: programmer\nskills:\n  - existing\n  - agenthub-arena\n---\nRole body\n");
    const auto bridge = directory / ".claude" / "skills" / "agenthub-arena" / "SKILL.md";
    CHECK(studio::readSkillFile(bridge).find("workspace/arena/SKILL.md") != std::string::npos);
    if (!codexSkills.empty()) {
        auto skill = codexSkills.front();
        skill.description = "Say \"go\": C:\\models";
        auto old = studio::readSkillFile(bridge);
        const auto line = old.find("description:");
        old.replace(line, old.find('\n', line) - line, "description: Load the arena skill from its original local source.");
        std::ofstream(bridge, std::ios::binary) << old;
        CHECK(studio::enableClaudeSkill(directory, "programmer", skill).starts_with("Enabled "));
        CHECK(studio::readCodexSkill(bridge).description == skill.description);
        const auto roles = studio::loadClaudeRoles(directory / ".claude" / "agents", studio::loadCodexSkills({directory / ".claude" / "skills"}));
        CHECK(roles.empty());
        std::ofstream(claudeAgent, std::ios::binary) << "---\nname: programmer\ndescription: Builds it.\nskills:\n  - agenthub-arena\n---\nBody\n";
        const auto loaded = studio::loadClaudeRoles(directory / ".claude" / "agents", studio::loadCodexSkills({directory / ".claude" / "skills"}));
        CHECK(loaded.size() == 1 && loaded[0].description == "Builds it." && loaded[0].preloaded == std::vector<std::string>{"agenthub-arena"});
        CHECK(studio::loadClaudeRoles(directory / "missing", {}).empty());
        skill.description = "One\n---\nTwo";
        CHECK(studio::enableClaudeSkill(directory, "programmer", skill).starts_with("Enabled "));
        CHECK(studio::readCodexSkill(bridge).description == "One --- Two");
        auto extra = studio::readSkillFile(bridge);
        extra.insert(extra.find("\n---\n\nRead"), "\nallowed-tools: Read");
        std::ofstream(bridge, std::ios::binary) << extra;
        skill.description = "Changed";
        CHECK(!studio::enableClaudeSkill(directory, "programmer", skill).starts_with("Enabled "));
        CHECK(studio::readSkillFile(bridge) == extra);
        std::ofstream(bridge, std::ios::binary) << "---\nname: agenthub-arena\ndescription: Hand written.\n---\nMine\n";
        CHECK(!studio::enableClaudeSkill(directory, "programmer", skill).starts_with("Enabled "));
        CHECK(studio::readSkillFile(bridge).ends_with("Mine\n"));
    }
    fs::remove(bridge);
    fs::remove(bridge.parent_path());
    fs::remove(bridge.parent_path().parent_path());
    fs::remove(claudeAgent);
    fs::remove(claudeAgent.parent_path());
    fs::remove(claudeAgent.parent_path().parent_path());
    fs::remove(directory / "programmer.toml");
    for (auto scope : {"workspace", "personal"}) {
        fs::remove(directory / scope / "arena" / "SKILL.md");
        fs::remove(directory / scope / "arena");
        fs::remove(directory / scope);
    }
    fs::remove(directory);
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
    // R11 board
    {
        auto idea = [](const std::string& id, const std::string& status) {
            return BoardFile{id + ".json", "{\"schema\":1,\"id\":\"" + id + "\",\"title\":\"T " + id + "\",\"status\":\"" + status +
                "\",\"poster\":{\"persona\":\"\",\"role\":\"programmer\",\"tool\":\"claude\",\"workspace\":\"F:\\\\A\"},"
                "\"posted\":\"2026-12-09T16:10:00Z\",\"notes\":{\"time\":\"2026-12-09T16:10:00Z\",\"status\":\"posted\",\"text\":\"First post.\"}}", false};
        };
        auto pm = [](const std::string& decisions) { return BoardFile{"pm-record.json", "{\"schema\":1,\"decisions\":[" + decisions + "]}", true}; };
        // posterCannotSelect
        Board b = readBoard({idea("a", "selected")}, {}, true);
        CHECK(b.ideas.size() == 1 && b.ideas[0].status == "posted" && b.ideas[0].posterStatus == "posted");
        CHECK(b.ideas[0].notes.size() == 1 && b.ideas[0].poster.tool == "claude" && b.ideas[0].posted > 0);
        CHECK(posterStatus("parked") == "parked" && posterStatus("withdrawn") == "withdrawn" && posterStatus("under review") == "posted");
        // decisionWins
        b = readBoard({idea("a", "parked"), pm("{\"idea\":\"a\",\"status\":\"under review\",\"date\":\"2026-12-09\"}")}, {}, true);
        CHECK(b.ideas[0].status == "under review" && b.ideas[0].posterStatus == "parked" && b.problems.empty());
        b = readBoard({idea("a", "posted"), pm("{\"idea\":\"a\",\"status\":\"selected\",\"requirement\":\"R12\",\"date\":\"2026-12-09\"}")}, {}, true);
        CHECK(b.ideas[0].status == "selected" && b.ideas[0].requirement == "R12" && b.decisions.size() == 1 && b.decisions[0].date > 0);
        // cutFileIsOneProblem
        b = readBoard({idea("good", "posted"), BoardFile{"cut.json", "{\"schema\":1,\"id\":\"cut\",\"title\":\"Half", false}}, {}, true);
        CHECK(b.ideas.size() == 1 && b.problems.size() == 1 && b.problems[0].find("cut.json") != std::string::npos);
        // unknownDecisionReported
        b = readBoard({idea("a", "posted"), pm("{\"idea\":\"nope\",\"status\":\"selected\"}")}, {}, true);
        CHECK(b.problems.size() == 1 && b.problems[0] == "decision for unknown idea nope" && b.ideas[0].status == "posted");
        // The id defaults to the file name.
        b = readBoard({BoardFile{"20261209-x.json", "{\"schema\":1,\"title\":\"X\"}", false}}, {}, true);
        CHECK(b.ideas.size() == 1 && b.ideas[0].id == "20261209-x");
        // toolLabels and watcher problems
        CHECK(toolLabel("claude") == "Claude Code" && toolLabel("codex") == "Codex");
        b = readBoard({}, {"big.json is larger than 16 KB"}, true);
        CHECK(b.present && b.problems.size() == 1 && b.problems[0] == "big.json is larger than 16 KB");
        // pm-record lists
        b = readBoard({BoardFile{"pm-record.json",
            "{\"promotions\":{\"persona\":\"Meitner\",\"role\":\"student\",\"tools\":[\"claude\",\"codex\"],\"from\":\"Student\",\"to\":\"Specialist\",\"existingLead\":false,\"date\":\"2026-12-09\"},"
            "\"leadAppointments\":[{\"initiative\":\"v5\",\"lead\":\"programmer\",\"tools\":[\"claude\"],\"start\":\"2026-12-09\",\"end\":null}]}", true}}, {}, true);
        CHECK(b.promotions.size() == 1 && b.promotions[0].tools.size() == 2 && b.promotions[0].to == "Specialist" && b.promotions[0].date > 0);
        CHECK(b.leads.size() == 1 && b.leads[0].initiative == "v5" && b.leads[0].start > 0 && b.leads[0].end == 0);
    }
    // R11 board in the snapshot
    {
        const std::string snap = R"({"updated":"2026-12-09T20:00:00Z","primaryWorkspace":"F:/A","agents":[],"portfolio":[
            {"path":"F:/A","board":{"present":true,"files":[{"name":"x.json","pm":false,"text":"{\"id\":\"x\",\"title\":\"X\",\"notes\":[{\"text\":\"one\"},{\"text\":\"two\"}]}"}],"problems":[]},
             "roster":[{"tool":"claude","role":"programmer","file":".claude/agents/programmer.md"},{"tool":"codex","role":"programmer-two","file":".codex/agents/programmer-two.toml"}]},
            {"path":"F:/D","board":{"present":false,"files":[],"problems":[]},"roster":[]}]})";
        const Snapshot s = readSnapshot(snap);
        // snapshotCarriesBoard
        CHECK(s.projects.size() == 2 && s.projects[0].board.present && s.projects[0].board.ideas.size() == 1);
        CHECK(!s.projects[0].board.ideas.empty() && s.projects[0].board.ideas[0].notes.size() == 2);
        // missingBoardIsNotAnError
        CHECK(s.projects.size() == 2 && !s.projects[1].board.present && s.projects[1].board.problems.empty());
        // rosterRead
        CHECK(s.projects[0].roster.size() == 2 && s.projects[0].roster[0].tool == "claude" && s.projects[0].roster[1].role == "programmer-two");
        CHECK(s.projects[0].roster[0].workspace == "F:/A" && s.projects[0].roster[0].file == ".claude/agents/programmer.md");
    }
    // R11 teams, ranks, counts and org chart
    {
        const std::vector<RosterEntry> roster{{"F:/A", "claude", "github", ".claude/agents/github.md"}};
        // teamRule
        CHECK(teamFor("Project lead", roster) == Team::MainSessions);
        CHECK(teamFor("project-manager", roster) == Team::ProjectManagement);
        CHECK(teamFor("visual-designer", roster) == Team::DesignStudio);
        CHECK(teamFor("programmer-two", roster) == Team::Engineering);
        CHECK(teamFor("github", roster) == Team::Operations);
        CHECK(teamFor("document-keeper", roster) == Team::Operations);
        CHECK(teamFor("general-purpose", roster) == Team::UnassignedHelpers);
        CHECK(teamFor("mockup", roster) == Team::UnassignedHelpers);
        CHECK(std::string(teamName(Team::MainSessions)) == "Project Management \xC2\xB7 main sessions" && std::string(rankName(Rank::LeadEligible)) == "Lead-eligible");
        // highestRankWins
        std::vector<Promotion> promos(3);
        promos[0].persona = "Meitner"; promos[0].from = "Student"; promos[0].to = "Specialist";
        promos[1].persona = "Meitner"; promos[1].from = "Specialist"; promos[1].to = "Lead-eligible";
        promos[2].role = "designer"; promos[2].existingLead = true;
        CHECK(rankOf("Meitner", promos) == Rank::LeadEligible && rankOf("designer", promos) == Rank::LeadEligible);
        CHECK(rankOf("student", promos) == Rank::Student && rankOf("programmer", promos) == Rank::Specialist);
        // tvCountsMatchSessions, orgChartLeads and helpersAggregated
        Snapshot s;
        s.projects.resize(1);
        s.projects[0].path = "F:/A";
        s.projects[0].board.present = true;
        s.projects[0].roster = roster;
        s.projects[0].board.leads.resize(2);
        s.projects[0].board.leads[0].initiative = "v5"; s.projects[0].board.leads[1].initiative = "R9"; s.projects[0].board.leads[1].end = 5;
        s.projects[0].board.ideas.resize(2);
        s.projects[0].board.ideas[0].status = "posted"; s.projects[0].board.ideas[1].status = "under review";
        const int64_t now = 1000000;
        auto session = [&](const char* role, const char* provider, int64_t age) {
            Session x; x.workspace = "F:/A"; x.role = role; x.name = role; x.provider = provider; x.active = true; x.time = now - age; return x;
        };
        s.sessions = {session("programmer", "claude", 1000), session("programmer", "codex", 1000), session("designer", "codex", 130000),
                      session("general-purpose", "claude", 1000), session("general-purpose", "claude", 2000)};
        auto counts = tvCounts(s, now);
        CHECK(counts.size() == 1 && counts[0].claude == 3 && counts[0].codex == 1 && counts[0].fresh == 1 && counts[0].review == 1 && counts[0].board);
        const OrgChart chart = buildOrgChart(s, now);
        CHECK(chart.leads.size() == 1 && chart.leads[0]->initiative == "v5");
        int helpers = 0, helperWorking = 0, github = 0;
        for (auto& p : chart.people) {
            if (p.team == Team::UnassignedHelpers && p.role == "general-purpose") { ++helpers; helperWorking = p.working; CHECK(p.file.empty()); }
            if (p.role == "github") { ++github; CHECK(p.team == Team::Operations && p.name == "Github" && p.tool == "claude"); }
        }
        CHECK(helpers == 1 && helperWorking == 2 && github == 1);
    }
    // R11 hover tips
    {
        Snapshot s;
        s.projects.resize(2);
        s.projects[0].path = "F:/SimulationDev_App"; s.projects[0].board.present = true;
        s.projects[1].path = "F:/DrivingRange_Data";
        s.projects[0].board.ideas.resize(1);
        s.projects[0].board.ideas[0].status = "posted";
        const int64_t now = 1000000;
        Session a; a.workspace = s.projects[0].path; a.provider = "claude"; a.active = true; a.time = now; a.role = "programmer";
        Session b = a; b.provider = "codex";
        s.sessions = {a, b};
        std::string tip = tvTipText(tvCounts(s, now), s);
        // tvTipPlural, tvTipNoBoard and tvTipToolSplit
        CHECK(tip.rfind("Task board \xC2\xB7 click for the full board\n", 0) == 0);
        CHECK(tip.find("1 new idea \xC2\xB7") != std::string::npos);
        CHECK(tip.find("(1 Claude Code \xC2\xB7 1 Codex)") != std::string::npos);
        CHECK(tip.find("DrivingRange_Data: 0 working now (0 Claude Code \xC2\xB7 0 Codex) \xC2\xB7 no board yet") != std::string::npos);
        CHECK(tip.find("DrivingRange_Data") < tip.find("SimulationDev_App"));
        s.projects[0].board.ideas.resize(2);
        s.projects[0].board.ideas[1].id = "pick"; s.projects[0].board.ideas[1].title = "Replay"; s.projects[0].board.ideas[1].status = "selected";
        s.projects[0].board.ideas[1].requirement = "R12";
        s.projects[0].board.ideas.push_back(s.projects[0].board.ideas[0]);
        s.projects[0].board.decisions.push_back({"pick", "selected", "R12", "", parseTime("2026-12-09T00:00:00Z")});
        s.projects[0].board.problems.push_back("cut.json is not valid JSON (it may be mid-save)");
        tip = tvTipText(tvCounts(s, now), s);
        CHECK(tip.find("2 new ideas") != std::string::npos);
        CHECK(tip.find("Latest selection: Replay (R12, 2026-12-09)") != std::string::npos);
        CHECK(tip.find("Could not show SimulationDev_App: cut.json is not valid JSON") != std::string::npos);
        // orgTip
        OrgChart chart;
        LeadAppointment v5; v5.initiative = "v5"; v5.lead = "programmer";
        chart.leads.push_back(&v5);
        chart.people.push_back({"Programmer", "programmer", "claude", "F:/A", "x", Team::Engineering, Rank::LeadEligible, 2});
        chart.people.push_back({"Programmer", "programmer", "codex", "F:/A", "y", Team::Engineering, Rank::Specialist, 0});
        const std::string org = orgTipText(chart);
        CHECK(org.rfind("Org chart \xC2\xB7 click for the full chart\n", 0) == 0);
        CHECK(org.find("Engineering: 2 (2 working)") != std::string::npos && org.find("Design Studio") == std::string::npos);
        CHECK(org.find("Project Leads: Programmer (v5)") != std::string::npos);
    }
    // R11 full board builders
    {
        Snapshot s;
        s.projects.resize(2);
        s.projects[0].path = "F:/B"; s.projects[1].path = "F:/A";
        const int64_t now = 1000000;
        auto session = [&](const char* ws, const char* role) { Session x; x.workspace = ws; x.role = role; x.provider = "codex"; x.active = true; x.time = now; return x; };
        s.sessions = {session("F:/B", "designer"), session("F:/A", "programmer"), session("F:/B", "programmer"), session("F:/A", "designer"), session("F:/A", "designer")};
        s.sessions.push_back(session("F:/A", "student")); s.sessions.back().active = false;   // not working: no group
        s.projects[1].tasks.push_back({"t1", "Designer", "Draw", "complete", "designer", ""});
        s.projects[1].tasks.push_back({"t2", "Designer", "Draw more", "assigned", "designer", ""});
        // projectBoardGroups
        auto groups = projectBoard(s, now);
        CHECK(groups.size() == 4);
        if (groups.size() == 4) {
            CHECK(groups[0].app == "F:/A" && groups[0].team == Team::DesignStudio && groups[0].people.size() == 2 && groups[0].openTasks.size() == 1);
            CHECK(groups[1].app == "F:/A" && groups[1].team == Team::Engineering);
            CHECK(groups[2].app == "F:/B" && groups[2].team == Team::DesignStudio && groups[3].team == Team::Engineering);
        }
        // ideaBoardOrder
        s.projects[0].board.ideas.resize(4);
        s.projects[0].board.ideas[0].title = "posted new"; s.projects[0].board.ideas[0].status = "posted"; s.projects[0].board.ideas[0].updated = 9;
        s.projects[0].board.ideas[1].title = "picked"; s.projects[0].board.ideas[1].status = "selected"; s.projects[0].board.ideas[1].updated = 1;
        s.projects[0].board.ideas[2].title = "parked"; s.projects[0].board.ideas[2].status = "parked"; s.projects[0].board.ideas[2].updated = 20;
        s.projects[0].board.ideas[3].title = "posted old"; s.projects[0].board.ideas[3].status = "posted"; s.projects[0].board.ideas[3].updated = 2;
        auto ideas = ideaBoard(s);
        CHECK(ideas.size() == 4 && ideas[0]->title == "picked" && ideas[1]->title == "posted new" && ideas[2]->title == "posted old" && ideas[3]->title == "parked");
        // ideaByline: app, role and persona, tool, status, requirement and the day it was posted
        Idea idea;
        idea.app = "F:/SimulationDev_App"; idea.status = "selected"; idea.requirement = "R12"; idea.posted = 1796800000000;   // 2026-12-09 07:06 UTC
        idea.poster = {"Meitner", "student", "codex", "F:/SimulationDev_App"};
        CHECK(ideaByline(idea) == "SimulationDev_App \xC2\xB7 student (Meitner) \xC2\xB7 Codex \xC2\xB7 selected \xC2\xB7 R12 \xC2\xB7 posted 2026-12-09");
        idea.poster.persona.clear(); idea.requirement.clear(); idea.posted = 0; idea.app.clear();
        CHECK(ideaByline(idea) == "SimulationDev_App \xC2\xB7 student \xC2\xB7 Codex \xC2\xB7 selected");
    }
    // R13 idea board: sections, completed ideas and promotion notes
    {
        auto idea = [](const std::string& id, const std::string& status, const std::string& updated = "2026-12-01", const std::string& more = "") {
            return BoardFile{id + ".json", "{\"id\":\"" + id + "\",\"title\":\"" + id + "\",\"status\":\"" + status + "\",\"updated\":\"" + updated + "\"" + more + "}"};
        };
        auto pm = [](const std::string& json) { return BoardFile{"pm-record.json", json, true}; };
        // Only the Project Manager completes an idea. The newest decision wins; on one day, the later entry. Neither is lost.
        Board b = readBoard({idea("a", "completed"), idea("b", "posted"), idea("c", "posted"), idea("d", "posted"), pm(R"({"decisions":[
            {"idea":"b","status":"completed","date":"2026-12-20"},{"idea":"b","status":"selected","requirement":"R12","date":"2026-12-10"},
            {"idea":"c","status":"selected","date":"2026-12-10T22:00:00Z"},{"idea":"c","status":"completed","date":"2026-12-10"},
            {"idea":"d","status":"completed","date":"2026-12-10"},{"idea":"d","status":"selected","date":"2026-12-11"}]})")}, {}, true);
        CHECK(b.ideas[0].status == "posted" && b.ideas[1].status == "completed" && b.ideas[1].requirement == "R12" && b.ideas[2].status == "completed" && b.ideas[3].status == "selected");
        CHECK(b.decisions.size() == 6 && b.problems.empty() && boardDay(b.ideas[1].decided) == "2026-12-20");

        Snapshot s;
        s.projects.resize(2);
        s.projects[0].path = "F:/A"; s.projects[1].path = "F:/B";
        s.projects[0].board = readBoard({idea("posted", "posted"), idea("withdrawn", "withdrawn", "2026-12-09"), idea("parked", "parked", "2026-12-08"), idea("old", "posted", "2026-12-07"),
            idea("new", "posted"), idea("no", "posted"), idea("picked", "posted"), idea("review", "posted"), pm(R"({"decisions":[
            {"idea":"old","status":"completed","date":"2026-12-02"},{"idea":"new","status":"selected","requirement":"R9","date":"2026-12-01"},{"idea":"new","status":"completed","date":"2026-12-05"},
            {"idea":"no","status":"not selected","date":"2026-12-05"},{"idea":"picked","status":"selected","date":"2026-11-05"},{"idea":"review","status":"under review","date":"2026-12-05"}],
            "promotions":[{"persona":"Ada","role":"student","from":"Student","to":"Specialist","idea":"new","date":"2026-12-01"},{"persona":"","role":"visual-designer","from":"Specialist","to":"Lead-eligible","idea":"elsewhere","date":"2025-02-28"},
                          {"persona":"Cy","from":"Student","to":"Specialist","idea":null}]})")}, {}, true);
        s.projects[1].board = readBoard({idea("elsewhere", "posted", "2026-01-01"), idea("new", "posted", "2026-01-01")}, {}, true);
        auto ids = [&] { std::string out; for (auto* i : ideaBoard(s)) out += i->id + std::to_string(int(ideaSection(*i))) + " "; return out; };
        CHECK(ids() == "picked0 review0 posted0 elsewhere0 new0 parked0 new1 old1 withdrawn2 no2 ");
        const auto counts = tvCounts(s, 0);
        CHECK(counts[0].fresh == 1 && counts[0].review == 1 && counts[1].fresh == 2);
        CHECK(tvTipText(counts, s).find("Latest selection: new (R9, 2026-12-01)") != std::string::npos);   // Finished since, but still the last one selected.

        // Promotions, by idea id. An id used in two apps means the one in the promotion's own app.
        const int64_t now = parseTime("2026-12-11T00:00:00Z");
        auto& ours = s.projects[0].board;
        const auto mine = ideaPromotions(s, ours.ideas[4]), other = ideaPromotions(s, s.projects[1].board.ideas[0]);
        CHECK(mine.size() == 1 && promotionText(*mine[0], now) == "Promotion: Ada: Student to Specialist, Dec 1" && promotedRank(*mine[0]) == Rank::Specialist);
        CHECK(other.size() == 1 && promotionText(*other[0], now) == "Promotion: Visual Designer: Specialist to Lead-eligible, Feb 28, 2025" && promotedRank(*other[0]) == Rank::LeadEligible);
        CHECK(ideaPromotions(s, ours.ideas[0]).empty() && ideaPromotions(s, s.projects[1].board.ideas[1]).empty());
        CHECK(promotionText(ours.promotions[2], now) == "Promotion: Cy: Student to Specialist");
        Promotion odd;   // An impossible date must not crash the board.
        odd.persona = "Di"; odd.to = "Specialist"; odd.date = parseTime("9999-99-99T00:00:00Z");
        CHECK(promotionText(odd, now).starts_with("Promotion: Di: Specialist, "));
    }
    // R14 team ideas
    {
        Snapshot s;
        s.projects.resize(1);
        auto team = [](const std::string& id, const std::string& contributors) {
            return BoardFile{id + ".json", "{\"id\":\"" + id + "\",\"app\":\"F:/Sample_App\",\"status\":\"posted\",\"posted\":\"2026-12-10\",\"poster\":{\"persona\":\"Ada\",\"role\":\"programmer\",\"tool\":\"claude\"},\"contributors\":" + contributors + "}"};
        };
        s.projects[0].board = readBoard({team("pair", R"([{"persona":"Ada","role":"programmer","tool":"claude"},{"persona":"Ben","role":"designer","tool":"codex"},"junk",{"persona":""}])"),
            team("one", R"({"role":"student","tool":"codex"})"), team("solo", "[]"), team("done", R"([{"persona":"Ada"}])"), BoardFile{"pm-record.json", R"({"decisions":[{"idea":"done","status":"completed"}]})", true}}, {}, true);
        auto& ideas = s.projects[0].board.ideas;
        CHECK(ideas[0].contributors.size() == 2 && ideas[1].contributors.size() == 1 && ideas[2].contributors.empty());
        CHECK(ideaByline(ideas[0]) == "Sample_App \xC2\xB7 team idea \xC2\xB7 posted \xC2\xB7 posted 2026-12-10");
        CHECK(contributorsText(ideas[0]) == "Contributors: Ada (programmer, Claude Code), Ben (designer, Codex)");
        CHECK(contributorsText(ideas[1]) == "Contributors: Student (Codex)" && contributorsText(ideas[3]) == "Contributors: Ada");
        CHECK(ideaByline(ideas[2]) == "Sample_App \xC2\xB7 programmer (Ada) \xC2\xB7 Claude Code \xC2\xB7 posted \xC2\xB7 posted 2026-12-10");
        const auto open = openTeamIdeas(s);
        CHECK(open.size() == 2 && open[0]->id == "pair" && open[1]->id == "one");
    }
    // R13 offices for promoted agents
    {
        Board b = readBoard({BoardFile{"pm-record.json", R"({"promotions":[{"persona":"Erlang","role":"student"},{"persona":"","role":"designer","workspace":"F:/A","title":"Lead Designer"},{"persona":"Head Keeper","role":"keeper"}],
            "employees":[{"number":9,"roles":["head-keeper","keeper"]}],
            "offices":[{"agent":"ERLANG","workspace":"F:/A","beside":"Engineering","date":"2026-12-12"},{"agent":"erlang","workspace":"F:/A","beside":"Operations","date":"2026-12-11"},{"agent":"erlang","workspace":"F:/B","beside":"Operations","date":"2026-12-11"},
                       {"agent":"designer","workspace":"F:/A","beside":"Engineering","date":"2026-12-11"},{"agent":"designer","workspace":"F:/B","beside":"Engineering","date":"2026-12-11"},
                       {"agent":"keeper","workspace":"F:/A","beside":"Engineering","date":"2026-12-11"},{"agent":"student","workspace":"F:/A","beside":"Engineering","date":"2026-12-11"},{"agent":"ada","workspace":"F:/A","beside":"Engineering","date":"2026-12-11"}]})", true}}, {}, true);
        CHECK(b.offices.size() == 8 && b.problems.empty());
        Snapshot apps;
        for (auto app : {"F:/A", "F:/B"}) {
            Project p;
            p.path = app;
            for (auto file : {"Erlang", "designer", "keeper", "ben"}) p.roster.push_back({app, "claude", file, ""});
            apps.projects.push_back(p);
        }
        std::vector<std::string> problems;
        std::string found;
        for (auto& o : promotedOffices(apps, b, problems)) found += o.agent + "," + o.name + "," + o.workspace + "," + o.beside + "," + boardDay(o.date) + "\n";
        CHECK(found == "erlang,Erlang,F:/A,Engineering,2026-12-12\nerlang,Erlang,F:/B,Operations,2026-12-11\ndesigner,Lead Designer,F:/A,Engineering,2026-12-11\nkeeper,Head Keeper,F:/A,Engineering,2026-12-11\n");
        // A role's promotion counts only in the app it names. Erlang's promotion from student does not promote the student role.
        CHECK((problems == std::vector<std::string>{"office for Designer, who has no promotion", "office for Student, who has no promotion", "office for Ada, who has no promotion"}));
        // A malformed record is a problem to see, and the rest of the file still counts.
        b = readBoard({BoardFile{"pm-record.json", R"({"offices":["x",{"agent":"ada","workspace":"F:/A","beside":"Engineering","date":"soon"},{"agent":7},{"agent":"ben","workspace":"F:/A","beside":"Engineering","date":"2026-12-11"}],"promotions":[{"persona":"Ben"}]})", true}}, {}, true);
        CHECK(b.offices.size() == 1 && b.problems.size() == 3 && b.problems[1] == "office record 2, which needs an agent, a workspace, a room to go beside and a date");
        CHECK(promotedOffices(apps, b, problems).size() == 1);
        // An app or an agent written differently from the agent file's own would be given an empty office.
        b = readBoard({BoardFile{"pm-record.json", R"({"promotions":[{"persona":"Erlang"},{"persona":"Head Keeper"}],"employees":[{"number":9,"roles":["head-keeper","keeper"]}],
            "offices":[{"agent":"erlang","workspace":"F:\\A","beside":"Engineering","date":"2026-12-11"},{"agent":"head-keeper","workspace":"F:/A","beside":"Engineering","date":"2026-12-11"}]})", true}}, {}, true);
        problems.clear();
        CHECK(promotedOffices(apps, b, problems).empty());
        CHECK((problems == std::vector<std::string>{"office for Erlang, because F:\\A has no agent file called erlang", "office for Head Keeper, because F:/A has no agent file called head-keeper"}));
        b = readBoard({BoardFile{"pm-record.json", R"({"offices":"none"})", true}}, {}, true);
        CHECK(b.problems.size() == 1 && b.offices.empty());
        b = readBoard({BoardFile{"pm-record.json", R"({"offices":null})", true}}, {}, true);
        CHECK(b.problems.empty());
    }
    // A promoted role's title: shown as its name, while its team, badge and other roles stay as they were
    {
        Snapshot s;
        s.projects.resize(2);
        s.projects[0].path = "F:/A"; s.projects[1].path = "F:/B";
        s.projects[0].roster = {{"F:/A", "claude", "visual-designer", "a1"}, {"F:/A", "claude", "designer", "a2"}};
        s.projects[1].roster = {{"F:/B", "codex", "visual-designer", "b1"}};
        s.projects[0].board = readBoard({{"pm-record.json", R"({"promotions":[{"persona":"","role":"visual-designer","workspace":"","from":"Specialist","to":"Lead-eligible","date":"2026-12-11","title":"Lead Visual Designer"}]})", true}}, {}, true);
        auto titled = [&] { int n = 0; for (auto& p : buildOrgChart(s, 0).people) if (p.name == "Lead Visual Designer") { ++n; CHECK(p.team == Team::DesignStudio && p.rank == Rank::LeadEligible && p.history.size() == 1); } return n; };
        CHECK(titled() == 2);
        for (auto& p : buildOrgChart(s, 0).people) if (p.role == "designer") CHECK(p.name == "Designer" && p.rank == Rank::Specialist);
        Session x; x.workspace = "F:/B"; x.role = "visual-designer";
        s.sessions = {x};
        const auto floor = groupAgents(s, "F:/B", false, 0);
        CHECK(floor.size() == 1 && floor[0].name == "Lead Visual Designer" && floor[0].room == 1 && studio::typeFor(floor[0].id) == studio::typeFor("visual-designer"));
        s.projects[0].board.promotions[0].workspace = "F:/A";   // only in the app it names
        CHECK(titled() == 1 && groupAgents(s, "F:/B", false, 0)[0].name == "Visual-designer");
    }
    // Nicknames are not people: only an agent's own role makes it the promoted agent. Titles come before names.
    {
        const Snapshot s = readSnapshot(R"json({"portfolio":[{"path":"F:/A","tasks":[{"id":"t","owner":"Meitner","title":"A task","status":"active"}],"board":{"present":true,"files":[{"name":"pm-record.json","pm":true,
          "text":"{\"promotions\":[{\"persona\":\"Meitner\",\"role\":\"student\",\"specialization\":\"programmer\",\"to\":\"Specialist\"},{\"persona\":\"Head Keeper\",\"specialization\":\"head-keeper\"}],\"employees\":[{\"number\":5,\"roles\":[\"student\"]},{\"number\":12,\"roles\":[\"meitner\",\"old-meitner\"]}]}"}]}}],
          "agents":[{"id":"1","name":"Meitner","role":"student","workspace":"F:/A"},{"id":"2","name":"Euler","role":"meitner","workspace":"F:/A"},
                    {"id":"3","name":"Hilbert","role":"programmer-two","workspace":"F:/A"},{"id":"4","name":"Head-Keeper","role":"head-keeper","workspace":"F:/A"}]})json");
        CHECK(s.sessions[0].name == "student" && s.sessions[0].task == "Assignment details unavailable" && s.sessions[2].name == "Hilbert");
        CHECK(titleAndName(s, s.sessions[0]) == "Student" && titleAndName(s, s.sessions[1]) == "Programmer Meitner");
        CHECK(titleAndName(s, s.sessions[2]) == "Programmer two Hilbert" && titleAndName(s, s.sessions[3]) == "Head Keeper");
        for (auto& a : groupAgents(s, "F:/A", false, 0)) {
            if (a.id == "student") CHECK(a.name == "Student" && a.person.empty() && a.number == 5 && a.badge == "student");
            if (a.id == "meitner") CHECK(a.name == "Programmer Meitner" && a.title == "Programmer" && a.person == "Meitner" && a.number == 12 && a.badge == "programmer" && a.room == 2);
            if (a.id == "programmer-two") CHECK(a.name == "Programmer-two" && a.person == "Hilbert" && a.number == 0);
            if (a.id == "head-keeper") CHECK(a.name == "Head Keeper" && a.person.empty());
        }
        CHECK(employeeNumber(s, "Old meitner") == 12);
    }
    // R11 org chart filters and promoted personas
    {
        Snapshot s;
        s.projects.resize(2);
        s.projects[0].path = "F:/A"; s.projects[1].path = "F:/B";
        s.projects[0].roster = {{"F:/A", "claude", "programmer", "a1"}, {"F:/A", "codex", "programmer", "a2"}, {"F:/A", "codex", "designer", "a3"}};
        s.projects[1].roster = {{"F:/B", "codex", "programmer", "b1"}, {"F:/B", "claude", "designer", "b2"}};
        Promotion p;
        p.persona = "Meitner"; p.role = "student"; p.workspace = "F:/A"; p.from = "Student"; p.to = "Specialist"; p.specialization = "designer"; p.tools = {"codex"};
        s.projects[0].board.promotions.push_back(p);
        const OrgChart chart = buildOrgChart(s, 1000000);
        // orgFilter
        auto picked = filterOrg(chart, "F:/A", "codex");
        CHECK(picked.size() == 3);
        for (auto* o : picked) CHECK(o->workspace == "F:/A" && o->tool == "codex");
        CHECK(filterOrg(chart, "", "").size() == chart.people.size() && filterOrg(chart, "F:/B", "").size() == 2);
        // orgPromotedPersonPlaced
        const OrgPerson* meitner = nullptr;
        for (auto& o : chart.people) if (o.name == "Meitner") meitner = &o;
        CHECK(meitner && meitner->team == Team::DesignStudio && meitner->rank == Rank::Specialist && meitner->history.size() == 1);
        // orgPersonaFileMerged: the persona's own agent file is the same person, not a second Operations entry
        s.projects[0].roster.push_back({"F:/A", "codex", "meitner", ".codex/agents/meitner.toml"});
        Session x; x.workspace = "F:/A"; x.role = "meitner"; x.name = "Euler"; x.provider = "codex"; x.active = true; x.time = 1000000;
        s.sessions.push_back(x);
        const OrgChart merged = buildOrgChart(s, 1000000);
        int count = 0;
        const OrgPerson* m = nullptr;
        for (auto& o : merged.people) if (o.name == "Meitner" || o.role == "meitner") { ++count; m = &o; }
        CHECK(count == 1);
        CHECK(m && m->name == "Meitner" && m->team == Team::DesignStudio && m->rank == Rank::Specialist && m->working == 1 &&
              m->history.size() == 1 && m->file == ".codex/agents/meitner.toml");
        // orgPersonaInOtherApp: the persona's file in an app other than the promotion's is still that persona
        s.projects[1].roster.push_back({"F:/B", "codex", "meitner", ".codex/agents/meitner.toml"});
        const OrgChart both = buildOrgChart(s, 1000000);
        count = 0;
        for (auto& o : both.people)
            if (o.name == "Meitner" || o.role == "meitner") {
                ++count;
                CHECK(o.file == ".codex/agents/meitner.toml" && o.team == Team::DesignStudio && o.rank == Rank::Specialist && o.history.size() == 1);
            }
        CHECK(count == 2);
        s.projects[0].roster.pop_back();   // now only F:/B has the persona file
        const OrgChart onlyB = buildOrgChart(s, 1000000);
        count = 0; m = nullptr;
        for (auto& o : onlyB.people) if (o.name == "Meitner" || o.role == "meitner") { ++count; m = &o; }
        CHECK(count == 1);
        CHECK(m && m->workspace == "F:/B" && m->team == Team::DesignStudio && m->history.size() == 1);
    }
    // R12 agent stats. Every expected value is worked by hand.
    {
        TIME_ZONE_INFORMATION montreal{};
        montreal.Bias = 300;
        montreal.StandardDate = {0, 11, 0, 1, 2, 0, 0, 0};   // First Sunday of November.
        montreal.DaylightDate = {0, 3, 0, 2, 2, 0, 0, 0};    // Second Sunday of March.
        montreal.DaylightBias = -60;
        // Formats: each share on its own, halves up; times to the minute, or to the second under 10 minutes.
        CHECK(shareText(0, 80) == "0%" && shareText(80, 80) == "100%" && shareText(1, 0) == "—");
        CHECK(shareText(5, 80) == "6.3%" && shareText(25, 80) == "31.3%" && shareText(50, 80) == "62.5%" && shareText(10, 600) == "1.7%");
        CHECK(shareText(1, 100000) == "0.0%" && shareText(99999, 100000) == "100.0%");
        CHECK(lengthText(0) == "0 min" && lengthText(40000) == "40 s" && lengthText(90000) == "1 min 30 s" && lengthText(599000) == "9 min 59 s");
        CHECK(lengthText(629000) == "10 min" && lengthText(630000) == "11 min" && lengthText(3599700) == "1 h" && lengthText(52200000) == "14 h 30 min");
        // A half-written or unreadable line is skipped.
        CHECK(readLog("{\"time\":\"2026-12-09T05:00:00Z\",\"agent\":\"\",\"session\":\"\",\"state\":\"on\"}\r\nnot json\n\n{\"time\":\"\",\"state\":\"on\"}\n{\"time\":\"2026-12-09T05").size() == 1);

        using Log = std::vector<LogLine>;
        const int64_t day = parseTime("2026-12-09T05:00:00Z");   // Midnight in Montreal.
        auto m = [&](int minutes) { return day + minutes * 60000LL; };
        const std::string P = "F:/A|programmer", D = "F:/A|designer";
        Snapshot s;
        s.updated = m(100);
        auto agent = [&](const char* app, const char* role, const char* name = "", const char* tool = "claude") {
            Session x;
            x.workspace = app; x.role = role; x.name = *name ? name : role; x.provider = tool;
            s.sessions.push_back(x);
        };
        agent("F:/A", "programmer");
        auto page = [&](const Log& log, StatsWindow w = StatsWindow::Today) { return statsPage(s, log, w, s.updated, false, &montreal); };
        auto find = [](const StatsPage& p, const std::string& name, const std::string& app = "A") {
            for (auto& r : p.rows) if (r.agent == name && r.app == app) return r;
            return StatsRow{};
        };
        auto spent = [](const StatsRow& r, int busy, int waiting, int blocked, int unknown) {
            return r.spent == std::array<int64_t, 4>{busy * 60000LL, waiting * 60000LL, blocked * 60000LL, unknown * 60000LL} && r.to - r.from == (busy + waiting + blocked + unknown) * 60000LL;
        };
        const Log listed{{m(-60), "", "", "on", {}}, {m(-60), P, "", "tasks", {}}}, unlisted{{m(-60), "", "", "on", {}}, {m(-60), P, "", "noledger", {}}};
        auto with = [](Log log, const Log& more) { log.insert(log.end(), more.begin(), more.end()); return log; };

        // statsStates: overlapping sessions count once, a session from yesterday is cut at midnight, a question or an open
        // task is blocked, and nothing after the snapshot's time counts.
        StatsPage p = page(with(listed, {{m(-10), P, "x1", "busy", {}}, {m(20), P, "x2", "busy", {}}, {m(30), P, "x1", "done", {}}, {m(40), P, "x2", "done", {}},
            {m(50), P, "", "tasks", {"t"}}, {m(60), P, "x2", "blocked", {}}, {m(70), P, "x2", "idle", {}}, {m(80), P, "", "closed", {"t"}}, {m(80), P, "", "tasks", {}},
            {m(90), P, "x1", "busy", {}}, {m(150), P, "", "closed", {"u"}}, {m(200), P, "x1", "done", {}}}));
        StatsRow r = find(p, "Programmer");
        CHECK(spent(r, 50, 20, 30, 0) && r.handled == "1 task" && p.notices.empty() && p.footnote.empty());
        CHECK(r.cells[0].share == "50.0%" && r.cells[0].time == "50 min" && r.cells[3].share == "0%" && r.cells[3].time == "0 min" && r.when.empty());

        // statsBeforeLog: time before the log is unknown even if a session's line is older, and nothing is counted.
        p = page({{m(-10), P, "x1", "busy", {}}, {m(10), "", "", "on", {}}, {m(10), P, "", "tasks", {}}, {m(40), P, "x1", "turn", {}}, {m(40), P, "x1", "done", {}}});
        r = find(p, "Programmer");
        CHECK(spent(r, 30, 60, 0, 10) && r.handled == "Not counted" && p.footnote.empty());
        CHECK(p.notices == std::vector<std::string>{"Recording started Dec 9, 12:10 AM. Time before that is unknown."});
        p = page({});
        r = find(p, "Programmer");
        CHECK(spent(r, 0, 0, 0, 100) && r.cells[0].share == "—" && r.cells[1].share == "—" && r.cells[2].share == "—" && r.cells[3].share == "100%" && r.handled == "Not counted");
        CHECK(p.notices == std::vector<std::string>{"Recording has not started yet, so all time is unknown."});
        CHECK(page({{m(101), "", "", "on", {}}}).notices == p.notices);   // The log is ahead of the snapshot.

        // statsOff: time with the watcher off is unknown, even in a session that was busy before and after.
        r = find(page(with(listed, {{m(0), P, "x1", "busy", {}}, {m(30), "", "", "off", {}}, {m(50), "", "", "on", {}}})), "Programmer");
        CHECK(spent(r, 80, 0, 0, 20));

        // statsTaskList: tasks only if the app had a list when the window began, whatever it has now.
        p = page(with(unlisted, {{m(40), P, "", "tasks", {}}, {m(50), P, "", "closed", {"t"}}, {m(60), P, "x1", "turn", {}}}));
        r = find(p, "Programmer");
        CHECK(spent(r, 0, 60, 0, 40) && r.handled == "1 turn" && p.notices.empty());
        CHECK(p.footnote == "A turn is one finished agent reply, not a task. Unassigned helpers always count turns, because they own no tasks.");
        p = page(with(listed, {{m(40), P, "", "noledger", {}}, {m(20), P, "", "closed", {"t", "u"}}, {m(60), P, "x1", "turn", {}}}));
        CHECK(find(p, "Programmer").handled == "2 tasks" && p.notices.empty());
        // The list is the app's: another agent's line is enough.
        CHECK(find(page({{m(-60), "", "", "on", {}}, {m(-60), D, "", "tasks", {}}, {m(10), P, "", "tasks", {}}}), "Programmer").handled == "0 tasks");

        // statsNoTaskList: waiting is unknown, not zero, but a recorded question still counts as blocked.
        p = page(with(unlisted, {{m(10), P, "x1", "blocked", {}}, {m(30), P, "x1", "idle", {}}}));
        r = find(p, "Programmer");
        CHECK(spent(r, 0, 0, 20, 80) && r.cells[0].share == "0%" && r.cells[1].share == "—" && r.cells[2].share == "20.0%");
        CHECK(p.notices == std::vector<std::string>{"No task list for A, so its waiting and blocked time is unknown and it counts turns."});
        CHECK(find(page(unlisted), "Programmer").cells[2].share == "—");

        // statsTurns: only "turn" lines count. A lead's own turn ends while its helper keeps it busy.
        r = find(page(with(unlisted, {{m(10), P, "x1", "busy", {}}, {m(20), P, "x1", "turn", {}}, {m(30), P, "x1", "done", {}}, {m(40), P, "x1", "busy", {}}, {m(50), P, "x1", "done", {}}})), "Programmer");
        CHECK(spent(r, 30, 0, 0, 70) && r.handled == "1 turn");
        // Never 0 when it can't be known: work ended and no turn was recorded, or nothing was recorded at all.
        CHECK(find(page(with(unlisted, {{m(10), P, "x1", "busy", {}}, {m(30), P, "x1", "done", {}}})), "Programmer").handled == "Not counted");
        CHECK(find(page(with(unlisted, {{m(-10), "", "", "off", {}}})), "Programmer").handled == "Not counted");
        CHECK(find(page(with(unlisted, {{m(10), P, "x1", "busy", {}}})), "Programmer").handled == "0 turns");
        CHECK(find(page(with(unlisted, {{m(30), "", "", "off", {}}, {m(50), "", "", "on", {}}})), "Programmer").handled == "Not counted");

        // statsPrevious: a task closed after the session counts until the agent's next session starts, and no later.
        const Log two = with({{m(-600), "", "", "on", {}}, {m(-600), P, "", "tasks", {}}}, {{m(-500), P, "x1", "busy", {}}, {m(-450), P, "", "closed", {"t"}}, {m(-400), P, "x1", "done", {}},
            {m(-300), P, "", "closed", {"u", "v"}}, {m(-200), P, "", "closed", {"w"}}, {m(-200), P, "x2", "busy", {}}});
        r = find(page(two, StatsWindow::Previous), "Programmer");
        CHECK(r.from == m(-500) && r.to == m(-400) && spent(r, 100, 0, 0, 0) && r.handled == "3 tasks" && r.when == "Dec 8, 3:40 PM – 5:20 PM · 1 h 40 min");
        // The next session starts the moment the first ends.
        CHECK(find(page({two[0], two[1], two[2], two[3], two[4], two[5], {m(-400), P, "x4", "busy", {}}}, StatsWindow::Previous), "Programmer").handled == "1 task");
        // With no activity today it is the last finished session.
        const Log finished = with(two, {{m(-100), P, "x2", "done", {}}});
        r = find(page(finished, StatsWindow::Previous), "Programmer");
        CHECK(r.from == m(-200) && r.to == m(-100) && r.handled == "1 task");
        // A third session today, and the second is still open: the second did not end before the third began.
        r = find(page(with(two, {{m(10), P, "x3", "busy", {}}, {m(20), P, "x2", "done", {}}}), StatsWindow::Previous), "Programmer");
        CHECK(r.from == m(-500));
        // An old session is resumed today: it is the current one, and nothing ended before it began.
        r = find(page(with(finished, {{m(10), P, "x1", "busy", {}}}), StatsWindow::Previous), "Programmer");
        CHECK(r.to == 0 && r.when == "No previous session recorded" && r.cells[3].share == "—" && r.handled == "—");
        // A session of one moment, and one that began before the log.
        r = find(page(with(listed, {{m(-30), P, "x1", "turn", {}}, {m(10), P, "x2", "busy", {}}}), StatsWindow::Previous), "Programmer");
        CHECK(r.when == "Session too short to measure" && r.from == r.to && r.cells[0].share == "—" && r.handled == "—");
        p = page(with(listed, {{m(-70), P, "x1", "busy", {}}, {m(-50), P, "x1", "done", {}}}), StatsWindow::Previous);
        CHECK(spent(find(p, "Programmer"), 10, 0, 0, 10) && find(p, "Programmer").handled == "Not counted");
        CHECK(p.notices == std::vector<std::string>{"Recording started Dec 8, 11:00 PM. Time before that is unknown."});
        CHECK(p.caption == "Each agent's last session that ended before its current one");

        // statsUpdates: what each window says when updates stop.
        CHECK(page(listed).caption == "Midnight to 1:40 AM, Montreal time (1 h 40 min)");
        CHECK(statsPage(s, listed, StatsWindow::Today, s.updated + 14999, false, &montreal).notices.empty());
        CHECK(statsPage(s, listed, StatsWindow::Today, s.updated + 15000, false, &montreal).notices == std::vector<std::string>{"Disconnected. These figures stop at Dec 9, 1:40 AM."});
        CHECK(statsPage(s, listed, StatsWindow::Today, s.updated + 15000, false, &montreal, true).notices.empty());   // Updates are starting.
        CHECK(statsPage(s, listed, StatsWindow::Previous, s.updated, true, &montreal).notices == std::vector<std::string>{"Updates paused. These figures stop at Dec 9, 1:40 AM."});
        p = statsPage(s, finished, StatsWindow::Today, m(1500), false, &montreal);
        CHECK(p.rows.empty() && p.caption.empty() && p.empty == "No figures for today yet.");
        CHECK(p.notices == std::vector<std::string>{"Disconnected. The last update was Dec 9, 1:40 AM, so there are no figures for today yet."});
        CHECK(statsPage(s, finished, StatsWindow::Today, m(1500), true, &montreal).notices[0] == "Updates paused. The last update was Dec 9, 1:40 AM, so there are no figures for today yet.");
        r = find(statsPage(s, two, StatsWindow::Previous, m(1500), false, &montreal), "Programmer");
        CHECK(r.from == m(-500));   // The second session was still open at the last update, so it has not finished.
        CHECK(statsPage({}, {}, StatsWindow::Today, m(0), false, &montreal).empty == "Waiting for the first agent snapshot");

        // statsDaylightSaving: 2:30 PM is 13.5 hours after midnight in spring and 15.5 in fall.
        s.updated = parseTime("2026-03-08T18:30:00Z");
        CHECK(page({}).caption == "Midnight to 2:30 PM, Montreal time (13 h 30 min)" && localMidnight(s.updated, &montreal) == parseTime("2026-03-08T05:00:00Z"));
        s.updated = parseTime("2026-11-01T19:30:00Z");
        CHECK(page({}).caption == "Midnight to 2:30 PM, Montreal time (15 h 30 min)" && localMidnight(s.updated, &montreal) == parseTime("2026-11-01T04:00:00Z"));
        s.updated = parseTime("2026-12-11T04:30:45Z");   // Already tomorrow in UTC.
        CHECK(page({}).caption == "Midnight to 11:30 PM, Montreal time (23 h 30 min)" && page({}).rows[0].cells[3].time == "23 h 30 min");

        // statsRows: every agent on the floor, by app and then name, personas apart, helpers together and last.
        s = {};
        s.updated = m(100);
        CHECK(page({}).rows.empty() && page({}).notices.empty() && page({}).empty == "No agent activity recorded yet.");
        s.projects.resize(2);
        s.projects[0].path = "F:/A"; s.projects[1].path = "F:/B";
        s.projects[0].git.known = true;
        s.projects[0].roster = {{"F:/A", "claude", "github", "g"}};
        Promotion meitner;
        meitner.persona = "Meitner"; meitner.role = "student"; meitner.specialization = "designer";
        s.projects[0].board.promotions.push_back(meitner);
        agent("F:/B", "designer", "", "codex");
        agent("F:/A", "web-fetch");
        agent("F:/A", "general-purpose");
        agent("F:/A", "student", "Meitner", "codex");
        agent("F:/A", "student", "Curie", "codex");
        agent("F:/A", "Project lead", "", "codex");
        agent("F:/A", "Project lead");
        agent("F:/A", "programmer-two");
        agent("F:/A", "github");
        p = page({{m(-60), "", "", "on", {}}, {m(-60), "F:/A|web fetch", "", "tasks", {"t"}}, {m(-60), "F:/A|general purpose", "", "tasks", {}}, {m(-60), "F:/A|programmer two", "", "tasks", {}},
            {m(-60), "F:/B|designer", "", "noledger", {}}, {m(0), "F:/A|meitner", "e", "busy", {}}, {m(10), "F:/A|student", "c", "busy", {}}, {m(0), "F:/A|general purpose", "g", "busy", {}},
            {m(5), "F:/A|web fetch", "f", "busy", {}}, {m(20), "F:/A|web fetch", "f", "turn", {}}, {m(20), "F:/A|web fetch", "f", "done", {}}, {m(30), "F:/A|general purpose", "g", "turn", {}},
            {m(30), "F:/A|general purpose", "g", "done", {}}, {m(0), "F:/A|nobody", "n", "busy", {}}});
        std::string names;
        for (auto& x : p.rows) names += x.app + "/" + x.agent + "/" + x.tool + "\n";
        CHECK(names == "A/Github/Claude Code\nA/Meitner/Codex\nA/Programmer-two/Claude Code\nA/Project lead/Claude Code and Codex\nA/Student/Codex\nA/Unassigned helpers/Claude Code\nB/Designer/Codex\n");
        CHECK(spent(find(p, "Meitner"), 100, 0, 0, 0) && spent(find(p, "Student"), 90, 0, 0, 10) && spent(find(p, "Programmer-two"), 0, 100, 0, 0));
        // Two helpers overlap, one of them holds an open task, and the row counts turns though the app has a task list.
        CHECK(spent(find(p, "Unassigned helpers"), 30, 0, 70, 0) && find(p, "Unassigned helpers").handled == "2 turns" && find(p, "Meitner").handled == "0 tasks");
        CHECK(p.notices == std::vector<std::string>{"No task list for B, so its waiting and blocked time is unknown and it counts turns."});

        // statsAcceptance: the hand-worked example, with the arithmetic in its README.md.
        auto file = [](const char* name) {
            std::ifstream in(std::string("../prototypes/R12-run-stats/acceptance/") + name, std::ios::binary);
            CHECK(in.good());
            return std::string{std::istreambuf_iterator<char>(in), {}};
        };
        s = readSnapshot(file("example-state.js"));
        const Log example = readLog(file("activity-log.local.txt"));
        auto shows = [&](const StatsPage& q, const char* name, const std::string& expected) {
            const StatsRow x = find(q, name, "Coffee_Shop");
            std::string got = x.handled;
            for (auto& c : x.cells) got += " | " + c.share + " " + c.time;
            if (got != expected) std::cout << name << " shows " << got << "\n";
            return got == expected;
        };
        p = page(example);
        CHECK(p.rows.size() == 2 && p.notices.empty() && p.caption == "Midnight to 10:00 AM, Montreal time (10 h)");
        CHECK(spent(find(p, "Programmer", "Coffee_Shop"), 105, 405, 45, 45) && spent(find(p, "Designer", "Coffee_Shop"), 95, 10, 450, 45));
        CHECK(shows(p, "Programmer", "2 tasks | 17.5% 1 h 45 min | 67.5% 6 h 45 min | 7.5% 45 min | 7.5% 45 min"));
        CHECK(shows(p, "Designer", "2 tasks | 15.8% 1 h 35 min | 1.7% 10 min | 75.0% 7 h 30 min | 7.5% 45 min"));
        p = page(example, StatsWindow::Previous);
        CHECK(p.rows.size() == 2 && spent(find(p, "Programmer", "Coffee_Shop"), 105, 0, 15, 0) && spent(find(p, "Designer", "Coffee_Shop"), 50, 0, 25, 5));
        CHECK(shows(p, "Programmer", "2 tasks | 87.5% 1 h 45 min | 0% 0 min | 12.5% 15 min | 0% 0 min"));
        CHECK(shows(p, "Designer", "1 task | 62.5% 50 min | 0% 0 min | 31.3% 25 min | 6.3% 5 min"));
        CHECK(find(p, "Programmer", "Coffee_Shop").when == "Dec 8, 9:00 AM – 11:00 AM · 2 h" && find(p, "Designer", "Coffee_Shop").when == "Dec 8, 1:00 PM – 2:20 PM · 1 h 20 min");
    }
    floorTests();
    std::cout << (failures ? "Tests failed\n" : "All tests passed\n");
    return failures != 0;
}
