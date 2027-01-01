#pragma once
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <cstdio>
#include <string>

namespace OverlayProtocol {
inline std::string encode(const std::string& text) {
    static constexpr char digits[]="0123456789abcdef";
    std::string out; out.reserve(text.size()*2);
    for(unsigned char c:text) { out+=digits[c>>4]; out+=digits[c&15]; }
    return out.empty()?"-":out;
}
inline std::string quote(const std::string& text) {
    std::string out = "\"";
    for (unsigned char c : text) {
        if (c == '"' || c == '\\') { out += '\\'; out += c; }
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else if (c < 32) { char escaped[7]; std::snprintf(escaped,sizeof(escaped),"\\u%04x",c); out+=escaped; }
        else out += c;
    }
    return out + '"';
}
inline int nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
inline bool text(const std::string& hex, std::string& out, size_t limit = 256) {
    out.clear();
    if (hex == "-") return true;
    if (hex.size() % 2 || hex.size() > limit * 2) return false;
    for (size_t i = 0; i < hex.size(); i += 2) {
        int a = nibble(hex[i]), b = nibble(hex[i + 1]);
        if (a < 0 || b < 0 || (a == 0 && b == 0)) return false;
        out += static_cast<char>((a << 4) | b);
    }
    return true;
}
inline bool number(const std::string& text, float& out, float low, float high) {
    char* end = nullptr;
    errno = 0;
    float v = std::strtof(text.c_str(), &end);
    if (text.empty() || errno || !end || *end || !std::isfinite(v) || v < low || v > high) return false;
    out = v;
    return true;
}
inline bool pointer(const std::string& text, uintptr_t& out) {
    if (text.empty() || text[0] == '-') return false;
    char* end = nullptr;
    errno = 0;
    auto v = std::strtoull(text.c_str(), &end, 0);
    if (errno || !end || *end || v > UINTPTR_MAX) return false;
    out = static_cast<uintptr_t>(v);
    return true;
}
inline bool boolean(const std::string& text, bool& out) {
    if (text != "true" && text != "false") return false;
    out = text == "true";
    return true;
}
}
