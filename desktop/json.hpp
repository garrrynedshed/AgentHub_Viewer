// Minimal JSON reader for the watcher's snapshot. Text stays UTF-8.
#pragma once
#include <cstdint>
#include <cstdlib>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

struct Json {
    enum Type { Null, Bool, Number, String, Array, Object } type = Null;
    bool boolean = false;
    double number = 0;
    std::string string;
    std::vector<Json> array;
    std::map<std::string, Json> object;

    const Json& operator[](const char* key) const {
        static const Json none;
        auto it = object.find(key);
        return it == object.end() ? none : it->second;
    }
    std::string str() const { return type == String ? string : std::string(); }
    bool truthy() const { return type == Bool && boolean; }
    // PowerShell may unroll a one-item array, so a lone object counts as a list of one.
    std::vector<const Json*> items() const {
        std::vector<const Json*> out;
        if (type == Array) for (auto& v : array) out.push_back(&v);
        else if (type == Object && !object.empty()) out.push_back(this);
        return out;
    }
    static Json parse(const std::string& text);
};

class JsonParser {
    const std::string& s;
    size_t i = 0;
    int depth = 0;
    [[noreturn]] void fail() const { throw std::runtime_error("Invalid JSON at byte " + std::to_string(i)); }
    void space() { while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) ++i; }
    bool eat(char c) { space(); if (i < s.size() && s[i] == c) { ++i; return true; } return false; }
    void need(char c) { if (!eat(c)) fail(); }
    void word(const char* w) { for (; *w; ++w, ++i) if (i >= s.size() || s[i] != *w) fail(); }
    unsigned hex4() {
        unsigned v = 0;
        for (int n = 0; n < 4; ++n, ++i) {
            if (i >= s.size()) fail();
            char c = s[i];
            v = v * 16 + (c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : (fail(), 0));
        }
        return v;
    }
    static void utf8(std::string& out, unsigned c) {
        if (c < 0x80) out += char(c);
        else if (c < 0x800) { out += char(0xC0 | c >> 6); out += char(0x80 | (c & 63)); }
        else if (c < 0x10000) { out += char(0xE0 | c >> 12); out += char(0x80 | (c >> 6 & 63)); out += char(0x80 | (c & 63)); }
        else { out += char(0xF0 | c >> 18); out += char(0x80 | (c >> 12 & 63)); out += char(0x80 | (c >> 6 & 63)); out += char(0x80 | (c & 63)); }
    }
    std::string text() {
        need('"');
        std::string out;
        while (true) {
            if (i >= s.size()) fail();
            char c = s[i++];
            if (c == '"') return out;
            if (c != '\\') { out += c; continue; }
            if (i >= s.size()) fail();
            switch (c = s[i++]) {
                case 'n': out += '\n'; break;
                case 't': out += '\t'; break;
                case 'r': out += '\r'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case '"': case '\\': case '/': out += c; break;
                case 'u': {
                    unsigned v = hex4();
                    if (v >= 0xD800 && v < 0xDC00 && s.compare(i, 2, "\\u") == 0) {
                        size_t mark = i;
                        i += 2;
                        unsigned low = hex4();
                        if (low >= 0xDC00 && low < 0xE000) v = 0x10000 + ((v - 0xD800) << 10) + (low - 0xDC00);
                        else i = mark;
                    }
                    // The watcher shortens text by length, which can cut an emoji in half.
                    utf8(out, v >= 0xD800 && v < 0xE000 ? 0xFFFD : v);
                    break;
                }
                default: fail();
            }
        }
    }
    Json value() {
        if (++depth > 64) fail();
        space();
        if (i >= s.size()) fail();
        Json v;
        char c = s[i];
        if (c == '{') {
            ++i; v.type = Json::Object;
            if (!eat('}')) {
                do { space(); std::string key = text(); need(':'); v.object[key] = value(); } while (eat(','));
                need('}');
            }
        } else if (c == '[') {
            ++i; v.type = Json::Array;
            if (!eat(']')) { do v.array.push_back(value()); while (eat(',')); need(']'); }
        } else if (c == '"') { v.type = Json::String; v.string = text(); }
        else if (c == 't') { word("true"); v.type = Json::Bool; v.boolean = true; }
        else if (c == 'f') { word("false"); v.type = Json::Bool; }
        else if (c == 'n') word("null");
        else {
            char* end = nullptr;
            v.type = Json::Number;
            v.number = std::strtod(s.c_str() + i, &end);
            if (end == s.c_str() + i) fail();
            i = end - s.c_str();
        }
        --depth;
        return v;
    }
public:
    explicit JsonParser(const std::string& text) : s(text) {}
    Json run() { Json v = value(); space(); if (i != s.size()) fail(); return v; }
};
inline Json Json::parse(const std::string& text) { return JsonParser(text).run(); }
