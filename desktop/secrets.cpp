#define NOMINMAX
#include <windows.h>
#include "secrets.hpp"
#include <cstdint>
#include <vector>

// Windows' own copy of ICU (Windows 10 version 1903 and later). It runs the watcher's patterns unchanged, and unlike
// std::regex it doesn't run out of stack on a long text. The compiler brings the library but not the header.
struct URegularExpression;
extern "C" {
    __declspec(dllimport) URegularExpression* uregex_open(const char16_t* pattern, int32_t length, uint32_t flags, void* parseError, int* status);
    __declspec(dllimport) void uregex_setText(URegularExpression*, const char16_t* text, int32_t length, int* status);
    __declspec(dllimport) void uregex_setTimeLimit(URegularExpression*, int32_t limit, int* status);
    __declspec(dllimport) void uregex_setStackLimit(URegularExpression*, int32_t bytes, int* status);
    __declspec(dllimport) int8_t uregex_find(URegularExpression*, int32_t start, int* status);
    __declspec(dllimport) int32_t uregex_replaceAll(URegularExpression*, const char16_t* shown, int32_t shownLength, char16_t* out, int32_t room, int* status);
}

static const struct { std::u16string find, show; } rules[] = {
#include "../secret-rules.inc"
};

static bool replaceSecrets(std::u16string& text) {
    static const std::vector<URegularExpression*> found = [] {
        std::vector<URegularExpression*> out;
        for (auto& rule : rules) {
            int status = 0;
            out.push_back(uregex_open(rule.find.data(), int32_t(rule.find.size()), 2 /* ignore case */, nullptr, &status));
            // About a second, and room for one very long word.
            if (status <= 0) uregex_setTimeLimit(out.back(), 10000, &status);
            if (status <= 0) uregex_setStackLimit(out.back(), 64 << 20, &status);
            if (status > 0) out.back() = nullptr;
        }
        return out;
    }();
    for (size_t i = 0; i < found.size(); ++i) {
        if (!found[i]) return false;
        int status = 0;
        uregex_setText(found[i], text.data(), int32_t(text.size()), &status);
        const bool any = uregex_find(found[i], 0, &status);
        if (status > 0) return false;
        if (!i && !any) return true;  // The quick look.
        if (!i || !any) continue;
        std::u16string out(text.size() * 5 + 64, 0);  // The shortest, pwd=x, grows to pwd=[hidden password].
        const int32_t size = uregex_replaceAll(found[i], rules[i].show.data(), int32_t(rules[i].show.size()), out.data(), int32_t(out.size()), &status);
        if (status > 0) return false;
        out.resize(size);
        text = out;
    }
    return true;
}

std::string hideSecrets(const std::string& text) {
    std::u16string wide(text.size(), 0);  // Never longer than the UTF-8.
    wide.resize(MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), reinterpret_cast<wchar_t*>(wide.data()), int(wide.size())));
    const std::u16string before = wide;
    if ((wide.empty() && !text.empty()) || !replaceSecrets(wide)) return "[hidden: AgentHub could not check this text for keys]";
    if (wide == before) return text;
    std::string out(wide.size() * 3, 0);
    out.resize(WideCharToMultiByte(CP_UTF8, 0, reinterpret_cast<const wchar_t*>(wide.data()), int(wide.size()), out.data(), int(out.size()), nullptr, nullptr));
    return out;
}
