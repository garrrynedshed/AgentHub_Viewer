#define NOMINMAX
#include <windows.h>
#include "live.hpp"
#include "json.hpp"
#include "secrets.hpp"
#include <algorithm>
#include <cctype>

using std::string;
using std::vector;
namespace fs = std::filesystem;

// Keeps line breaks, drops control codes and encrypted bodies, hides keys and passwords, and then limits the length.
static string tidy(const string& raw, size_t limit) {
    string out;
    for (size_t i = 0; i < raw.size();) {
        unsigned char c = raw[i];
        if (raw.compare(i, 5, "gAAAA") == 0) {
            while (i < raw.size() && (std::isalnum((unsigned char)raw[i]) || raw[i] == '_' || raw[i] == '=' || raw[i] == '-')) ++i;
            out += "(encrypted)";
            continue;
        }
        if (c == 27 && i + 1 < raw.size() && raw[i + 1] == '[') {  // Terminal color code
            for (i += 2; i < raw.size() && !std::isalpha((unsigned char)raw[i]); ++i) {}
            if (i < raw.size()) ++i;
            continue;
        }
        if (c >= 32 || c == '\n') out += char(c);
        else if (c == '\t') out += "  ";
        ++i;
    }
    out = hideSecrets(out);
    while (limit < out.size() && (out[limit] & 0xC0) == 0x80) ++limit;
    if (limit < out.size()) out.replace(limit, string::npos, "…");
    size_t a = out.find_first_not_of(" \n"), b = out.find_last_not_of(" \n");
    return a == string::npos ? "" : out.substr(a, b - a + 1);
}

// Message content is either a string or a list of parts with text.
static string contentText(const Json& content) {
    string out = content.str();
    for (auto& part : content.array) {
        string t = part["text"].str();
        if (part["type"].str() == "image" || part["type"].str() == "input_image") t = "(image)";
        if (!t.empty()) out += (out.empty() ? "" : "\n") + t;
    }
    return out;
}

// The most telling argument of a tool call.
static string callDetail(const Json& input) {
    for (const char* key : {"command", "cmd", "file_path", "path", "pattern", "query", "url", "message", "description", "prompt"}) {
        const Json& v = input[key];
        if (!v.str().empty()) return v.str();
        string joined;
        for (auto& part : v.array) joined += (joined.empty() ? "" : " ") + part.str();
        if (!joined.empty()) return joined;
    }
    return "";
}

static void push(vector<Step>& out, Step::Kind kind, int64_t time, const string& title, const string& detail) {
    if (detail.empty() && kind != Step::Tool && kind != Step::State) return;
    Step s;
    s.kind = kind; s.time = time; s.title = title; s.detail = detail;
    out.push_back(s);
}

vector<Step> readSteps(const string& line) {
    vector<Step> out;
    Json r;
    try { r = Json::parse(line); } catch (const std::exception&) { return out; }
    const int64_t time = parseTime(r["timestamp"].str());
    const string type = r["type"].str();
    const size_t sayLimit = 4000, callLimit = 600, resultLimit = 400;

    if (type == "response_item") {  // Codex
        const Json& p = r["payload"];
        const string kind = p["type"].str();
        if (kind == "message" && p["role"].str() == "assistant") push(out, Step::Say, time, "Message", tidy(contentText(p["content"]), sayLimit));
        else if (kind == "message" && p["role"].str() == "user") {
            string t = tidy(contentText(p["content"]), callLimit);
            if (!t.empty() && t[0] != '<') push(out, Step::State, time, "Assignment", t);
        }
        else if (kind == "agent_message") push(out, Step::State, time, "Message from " + p["author"].str(), "");
        else if (kind == "custom_tool_call") push(out, Step::Tool, time, p["name"].str(), tidy(p["input"].str(), callLimit));
        else if (kind == "function_call") {
            string detail = p["arguments"].str();
            try { string best = callDetail(Json::parse(detail)); if (!best.empty()) detail = best; } catch (const std::exception&) {}
            push(out, Step::Tool, time, p["name"].str(), tidy(detail, callLimit));
        }
        else if (kind == "function_call_output" || kind == "custom_tool_call_output") push(out, Step::Result, time, "Result", tidy(contentText(p["output"]), resultLimit));
    } else if (type == "event_msg") {
        const string kind = r["payload"]["type"].str();
        if (kind == "task_started") push(out, Step::State, time, "Turn started", "");
        else if (kind == "task_complete") push(out, Step::State, time, "Turn completed", "");
        else if (kind == "turn_aborted") push(out, Step::State, time, "Turn stopped", "");
    } else if (type == "assistant" || type == "user") {  // Claude
        const Json& content = r["message"]["content"];
        if (type == "user" && content.type == Json::String) push(out, Step::State, time, "Assignment", tidy(content.str(), callLimit));
        for (auto& part : content.array) {
            const string kind = part["type"].str();
            if (kind == "text") push(out, type == "user" ? Step::State : Step::Say, time, type == "user" ? "Assignment" : "Message", tidy(part["text"].str(), type == "user" ? callLimit : sayLimit));
            else if (kind == "tool_use") push(out, Step::Tool, time, part["name"].str(), tidy(callDetail(part["input"]), callLimit));
            else if (kind == "tool_result") {
                bool bad = part["is_error"].truthy();
                push(out, bad ? Step::Error : Step::Result, time, bad ? "Error" : "Result", tidy(contentText(part["content"]), resultLimit));
            }
        }
    }
    return out;
}

static fs::path findLog(const Session& s) {
    wchar_t home[MAX_PATH] = L"";
    GetEnvironmentVariableW(L"USERPROFILE", home, MAX_PATH);
    fs::path folder = fs::path(home) / ".codex" / "sessions";
    if (!s.codex()) {
        // Claude names a project folder after its path, with "-" for everything but letters and digits.
        int n = MultiByteToWideChar(CP_UTF8, 0, s.workspace.data(), int(s.workspace.size()), nullptr, 0);
        std::wstring project(n, 0);
        MultiByteToWideChar(CP_UTF8, 0, s.workspace.data(), int(s.workspace.size()), project.data(), n);
        for (wchar_t& c : project) if (c > 127 || !std::isalnum(c)) c = L'-';
        folder = fs::path(home) / ".claude" / "projects" / project;
    }
    const std::wstring ending = std::wstring(s.id.begin(), s.id.end()) + L".jsonl";
    std::error_code e;
    for (fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, e), end; !e && it != end; it.increment(e)) {
        const std::wstring name = it->path().filename().wstring();
        if (name.size() >= ending.size() && name.compare(name.size() - ending.size(), ending.size(), ending) == 0) return it->path();
    }
    return {};
}

bool LiveLog::follow(const Session& s) {
    if (id != s.id) { id = s.id; file.clear(); pending.clear(); steps.clear(); offset = 0; }
    if (file.empty()) file = findLog(s);
    HANDLE f = file.empty() ? INVALID_HANDLE_VALUE
        : CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) { problem = "This agent's session log could not be found."; file.clear(); return false; }
    problem.clear();
    LARGE_INTEGER size{};
    GetFileSizeEx(f, &size);
    const int64_t window = 8 * 1024 * 1024;  // Screenshots make some lines over 1 MB.
    if (size.QuadPart < offset) { offset = 0; pending.clear(); steps.clear(); }
    bool skipFirst = false;
    if (size.QuadPart - offset > window) { offset = size.QuadPart - window; pending.clear(); skipFirst = true; }
    LARGE_INTEGER at;
    at.QuadPart = offset;
    SetFilePointerEx(f, at, nullptr, FILE_BEGIN);
    string chunk(size_t(size.QuadPart - offset), 0);
    DWORD got = 0;
    if (!chunk.empty()) ReadFile(f, chunk.data(), DWORD(chunk.size()), &got, nullptr);
    CloseHandle(f);
    chunk.resize(got);
    offset += got;
    pending += chunk;

    const size_t before = steps.size();
    size_t start = 0;
    if (skipFirst) { size_t n = pending.find('\n'); start = n == string::npos ? pending.size() : n + 1; }
    for (size_t end; (end = pending.find('\n', start)) != string::npos; start = end + 1) {
        // Request copies and image results are large and hold nothing to show.
        if (end - start > 256 * 1024 || pending.compare(start, 20, "{\"type\":\"api-request") == 0) continue;
        for (auto& step : readSteps(pending.substr(start, end - start))) steps.push_back(step);
    }
    pending.erase(0, start);
    const bool added = steps.size() != before;
    if (steps.size() > 300) steps.erase(steps.begin(), steps.end() - 200);
    return added;
}
