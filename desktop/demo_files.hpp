// R29. Open a local file for one use. Keep its checked handle and directory
// handles alive during that use, never across monitor refreshes.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace demo {
namespace detail {

struct Close { void operator()(HANDLE h) const { CloseHandle(h); } };
using Handle = std::unique_ptr<void, Close>;

enum class Format { Unknown, Html, Script, Png };
inline Format format(std::wstring_view path) {
    const auto dot = path.rfind('.');
    if (dot == path.npos || dot == 0 || path[dot-1] == L'\\' || path[dot-1] == L'/') return Format::Unknown;
    std::wstring ext(path.substr(dot));
    for (auto& c : ext) if (c >= L'A' && c <= L'Z') c += L'a' - L'A';
    if (ext == L".html" || ext == L".htm") return Format::Html;
    if (ext == L".ps1" || ext == L".py" || ext == L".js" || ext == L".cjs") return Format::Script;
    if (ext == L".png") return Format::Png;
    return Format::Unknown;
}

inline bool drivePath(std::wstring_view path) {
    return path.size() > 3 && ((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z'))
        && path[1] == ':' && path[2] == '\\' && path.find(L':', 2) == path.npos && path.find(L'\0') == path.npos;
}

// The root comes from View.workspace (UTF-8), never from task evidence.
inline std::wstring appFolder(std::string_view workspace) {
    if (workspace.empty() || workspace.size() >= 4 * MAX_PATH) return {};
    std::wstring app(MAX_PATH, 0);
    app.resize(MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, workspace.data(), int(workspace.size()), app.data(), MAX_PATH));
    std::replace(app.begin(), app.end(), L'/', L'\\');
    while (app.ends_with(L'\\')) app.pop_back();
    if (!drivePath(app)) return {};
    const auto drive = GetDriveTypeW(app.substr(0, 3).c_str());
    if (drive != DRIVE_FIXED && drive != DRIVE_REMOVABLE && drive != DRIVE_RAMDISK) return {};
    return app;
}

inline std::wstring relativeName(std::string_view record) {
    if (record.empty() || record.size() >= MAX_PATH || record.front() == '/' || record.front() == '\\' ||
        record.back() == '/' || record.back() == '\\' || record.back() == '.') return {};
    if (record.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.()/\\") != record.npos) return {};
    std::wstring path;
    // Accept ./ and redundant separators inside a label. Never collapse '..'
    // across an unchecked directory.
    while (!record.empty()) {
        const auto end = record.find_first_of("/\\");
        const auto part = record.substr(0, end);
        if (part == "..") return {};
        if (!part.empty() && part != ".") {
            if (!path.empty()) path += L'\\';
            path.append(part.begin(), part.end());
        }
        if (end == record.npos) break;
        record.remove_prefix(end + 1);
    }
    return path;
}

inline bool component(std::wstring_view name) {
    if (name.empty() || name.back() == '.' || name.back() == ' ') return false;
    std::wstring base(name.substr(0, name.find('.')));
    while (base.ends_with(L' ')) base.pop_back();
    for (auto& c : base) if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
    if (base == L"NUL" || base == L"CON" || base == L"PRN" || base == L"AUX") return false;
    return !(base.size() == 4 && (base.starts_with(L"COM") || base.starts_with(L"LPT")) &&
             base.back() >= '0' && base.back() <= '9');
}

// Only ordinary, short DOS paths can be handed to the Viewer.
inline std::wstring resolved(HANDLE h) {
    wchar_t name[MAX_PATH + 4];
    const DWORD n = GetFinalPathNameByHandleW(h, name, MAX_PATH + 4, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (n <= 4 || n >= MAX_PATH + 4 || std::wstring_view(name, 4) != L"\\\\?\\") return {};
    std::wstring path(name + 4, n - 4);
    return drivePath(path) ? path : std::wstring{};
}

} // namespace detail

struct LocalFile {
    std::wstring path;  // Resolved absolute path. Only a page may go to Open demo.
    FILETIME changed{};
    std::vector<detail::Handle> directories;
    detail::Handle file;
    explicit operator bool() const { return bool(file); }
    HANDLE get() const { return file.get(); }  // Borrowed. The owner closes it.
};

inline int64_t unixMs(FILETIME t) {
    if (!t.dwHighDateTime && !t.dwLowDateTime) return 0;
    return ((int64_t(t.dwHighDateTime) << 32 | t.dwLowDateTime) - 116444736000000000LL) / 10000;
}

namespace detail {

inline LocalFile openLocal(const std::wstring& app, const std::wstring& relative, Format wanted) {
    if (app.empty() || relative.empty() || wanted == Format::Unknown || format(relative) != wanted ||
        app.size() + 1 + relative.size() >= MAX_PATH) return {};
    const std::wstring full = app + L'\\' + relative;
    LocalFile out;
    std::wstring root;
    // Open one component at a time without following even an intermediate
    // junction to another drive or share. No rename or write sharing during use.
    for (size_t begin = 3;;) {
        const auto end = full.find(L'\\', begin);
        const bool folder = end != full.npos;
        if (!component(std::wstring_view(full).substr(begin, end - begin))) return {};
        const DWORD access = folder || wanted == Format::Script ? FILE_READ_ATTRIBUTES : GENERIC_READ;
        const DWORD flags = FILE_FLAG_OPEN_REPARSE_POINT | (folder ? FILE_FLAG_BACKUP_SEMANTICS : 0);
        HANDLE raw = CreateFileW(full.substr(0, end).c_str(), access, FILE_SHARE_READ, nullptr, OPEN_EXISTING, flags, nullptr);
        if (raw == INVALID_HANDLE_VALUE) return {};
        Handle h(raw);
        BY_HANDLE_FILE_INFORMATION info{};
        if (GetFileType(raw) != FILE_TYPE_DISK || !GetFileInformationByHandle(raw, &info) ||
            (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
            bool(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != folder) return {};
        if (!folder) {
            // Multiple hard links can give one file a second name outside this app.
            if (info.nNumberOfLinks != 1 || root.empty()) return {};
            out.path = resolved(raw);
            if (!out.path.starts_with(root) || format(out.path) != wanted ||
                CompareStringOrdinal(out.path.c_str() + root.size(), -1, relative.c_str(), -1, TRUE) != CSTR_EQUAL) return {};
            out.changed = info.ftLastWriteTime;
            out.file = std::move(h);
            return out;
        }
        if (end == app.size()) {
            root = resolved(raw);
            if (root.empty()) return {};
            root += L'\\';
        }
        out.directories.push_back(std::move(h));
        begin = end + 1;
    }
}

} // namespace detail
} // namespace demo
