// R22: promotion candidates on the Promotions page, on made-up files. No window is opened.
#include <windows.h>
#include <functional>
#include <iostream>
#include <string>
static std::wstring said;
static int answer = IDYES, dialogUsed = 0;
static std::function<INT_PTR(LPARAM)> onDialog;
static int WINAPI testMessage(HWND, LPCWSTR text, LPCWSTR, UINT) { said = text; return answer; }
static INT_PTR WINAPI testDialog(HINSTANCE, LPCWSTR id, HWND, DLGPROC, LPARAM l) { dialogUsed = int(reinterpret_cast<INT_PTR>(id)); return onDialog(l); }
#define MessageBoxW testMessage
#undef DialogBoxParamW
#define DialogBoxParamW testDialog
#define wWinMain unusedMain
#undef NOMINMAX
#include "main.cpp"

static int failures = 0;
#define CHECK(x) do { if (!(x)) { ++failures; std::cout << "FAIL line " << __LINE__ << ": " #x "\n"; } } while (0)
namespace fs = std::filesystem;

int main() {
    const string app = "F:\\Made_Up_App";
    const fs::path folder = fs::temp_directory_path() / ("agenthub-candidate-test-" + std::to_string(GetCurrentProcessId()));
    fs::create_directories(folder / "board");
    root = folder.wstring();
    const auto put = [](const string& text) { std::ofstream(candidateFile(), std::ios::binary) << text; };
    snapshot.projects.resize(1);
    snapshot.projects[0].path = app;
    auto& board = snapshot.projects[0].board;
    board.present = true;

    CHECK(allReviews().empty() && candidatesRead);  // No file: the page is as before.
    put(R"({"workspace":"F:\\Made_Up_App","updated":5,"candidates":[
        {"agent":"Ann","role":"programmer","to":"Lead-eligible","reason":"Uses sk-ant-usr01-MADEUP","ideas":[],"projects":["One, with Ben"],"suggested":["First project","Second project"]},
        {"agent":"Student","role":"student","to":"Specialist","reason":"Trials","suggested":["Third project"]}]})");
    board.promotions = {{"Ann", "student", app, "Student", "Specialist"}};
    board.ideas = {{"one", "Sample", "Seen", "", "posted"}};
    board.ideas[0].contributors = {{"Ben", "designer"}};
    refreshChoices();
    auto all = allReviews();
    CHECK(all.size() == 3 && all[0].id == "candidate-Ann" && all[1].id == "candidate-Student" && all[2].id == "one");
    CHECK(all[0].members[0].rank == Rank::Specialist && all[1].members[0].rank == Rank::Student);
    CHECK(all[0].description == "Uses [hidden key]" && awaitingDecisions() == 3);

    // Postpone shows that agent's suggestions, and saves the one chosen.
    onDialog = [](LPARAM l) { auto& in = *reinterpret_cast<AssignmentInput*>(l); CHECK(in.suggested.size() == 2); in.value = wide(in.suggested.at(1)); return IDOK; };
    decideReview(all[0], 2);
    refreshChoices();
    CHECK(dialogUsed == 210 && latestChoice(all[0]) && decisionLine(latestChoice(all[0]), all[0]) == "Postponed locally" && latestChoice(all[0])->assignment == "Second project");
    CHECK(awaitingDecisions() == 2 && !latestChoice(all[1]));
    onDialog = [](LPARAM) { return IDCANCEL; };
    decideReview(all[1], 2);
    refreshChoices();
    CHECK(!latestChoice(all[1]));
    decideReview(all[2], 2);  // An idea keeps its own form.
    CHECK(dialogUsed == 200);

    answer = IDNO;
    decideReview(all[1], 1);
    refreshChoices();
    CHECK(said.starts_with(L"Promote Student to Specialist?") && !latestChoice(all[1]));
    answer = IDYES;
    decideReview(all[1], 1);
    refreshChoices();
    CHECK(decisionLine(latestChoice(all[1]), all[1]) == "Approved, not recorded yet" && awaitingDecisions() == 1 && board.promotions.size() == 1);

    // Recorded by the manager, so there is nothing left to decide.
    board.promotions.push_back({"Ann", "programmer", app, "Specialist", "Lead-eligible"});
    all = allReviews();
    CHECK(all.size() == 2 && all[0].id == "candidate-Student");

    for (const char* bad : {"{", R"({"workspace":"F:\\Made_Up_App","candidates":[{"agent":"Ann","to":"Boss"}]})"}) {
        put(bad);
        CHECK(allReviews().size() == 1 && !candidatesRead);
    }
    fs::remove(candidateFile());
    CHECK(allReviews().size() == 1 && candidatesRead);

    // The real form: choosing a suggestion fills the box, and a blank one is refused.
    AssignmentInput form{L"Ann to Lead-eligible", L"", {"First project", "Second project"}};
    HWND dlg = CreateDialogParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(210), nullptr, assignmentDialog, reinterpret_cast<LPARAM>(&form));
    CHECK(dlg && SendDlgItemMessageW(dlg, 203, LB_GETCOUNT, 0, 0) == 2);
    SendMessageW(dlg, WM_COMMAND, IDOK, 0);
    CHECK(said.starts_with(L"Enter a follow-up assignment"));
    SendDlgItemMessageW(dlg, 203, LB_SETCURSEL, 1, 0);
    SendMessageW(dlg, WM_COMMAND, MAKEWPARAM(203, LBN_SELCHANGE), 0);
    wchar_t shown[100]{};
    GetDlgItemTextW(dlg, 202, shown, 100);
    CHECK(wstring(shown) == L"Second project");
    DestroyWindow(dlg);

    fs::remove_all(folder);
    std::cout << (failures ? "Candidate tests failed\n" : "All candidate tests passed\n");
    return failures != 0;
}
