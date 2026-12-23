// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 Guilherme de Menezes Furtado

#include "pathutil.hpp"

#include <algorithm>
#include <cstdio>
#include <sstream>

namespace pathutil {

namespace {

size_t seqLen(unsigned char c) {
    if (c < 0x80) return 1;
    if (c >= 0xC2 && c <= 0xDF) return 2;
    if (c >= 0xE0 && c <= 0xEF) return 3;
    if (c >= 0xF0 && c <= 0xF4) return 4;
    return 1;
}

bool cont(unsigned char c) { return (c & 0xC0) == 0x80; }

// Avanca uma posicao de caractere UTF-8; sequencias invalidas (overlong,
// surrogate, fora de faixa, C0/C1, continuacao solta) valem 1 byte.
size_t nextPos(const std::string& s, size_t pos) {
    if (pos >= s.size()) return s.size();
    unsigned char c = static_cast<unsigned char>(s[pos]);
    size_t len = seqLen(c);
    if (len == 1) return pos + 1;
    if (pos + len > s.size()) return pos + 1;
    for (size_t i = 1; i < len; ++i) {
        if (!cont(static_cast<unsigned char>(s[pos + i]))) return pos + 1;
    }
    unsigned int cp = 0;
    if (len == 2) {
        cp = ((c & 0x1Fu) << 6) | (static_cast<unsigned char>(s[pos + 1]) & 0x3Fu);
        if (cp < 0x80) return pos + 1;
    } else if (len == 3) {
        cp = ((c & 0x0Fu) << 12) |
             ((static_cast<unsigned char>(s[pos + 1]) & 0x3Fu) << 6) |
             (static_cast<unsigned char>(s[pos + 2]) & 0x3Fu);
        if (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF)) return pos + 1;
    } else {
        cp = ((c & 0x07u) << 18) |
             ((static_cast<unsigned char>(s[pos + 1]) & 0x3Fu) << 12) |
             ((static_cast<unsigned char>(s[pos + 2]) & 0x3Fu) << 6) |
             (static_cast<unsigned char>(s[pos + 3]) & 0x3Fu);
        if (cp < 0x10000 || cp > 0x10FFFF) return pos + 1;
    }
    return pos + len;
}

std::string sliceChars(const std::string& s, size_t startChar, size_t count) {
    size_t pos = 0;
    size_t idx = 0;
    while (pos < s.size() && idx < startChar) {
        pos = nextPos(s, pos);
        ++idx;
    }
    size_t begin = pos;
    idx = 0;
    while (pos < s.size() && idx < count) {
        pos = nextPos(s, pos);
        ++idx;
    }
    return s.substr(begin, pos - begin);
}

}  // namespace

std::string normalizeAbsolute(const std::string& input, const std::string& base) {
    std::string combined;
    if (input.empty()) {
        combined = base.empty() ? "/" : base;
    } else if (input[0] == '/') {
        combined = input;
    } else {
        std::string b = base.empty() ? "/" : base;
        if (b.back() != '/') b += '/';
        combined = b + input;
    }

    std::vector<std::string> parts;
    std::string cur;
    for (size_t i = 0; i <= combined.size(); ++i) {
        char c = (i < combined.size()) ? combined[i] : '/';
        if (c == '/') {
            if (cur.empty() || cur == ".") {
                // ignora
            } else if (cur == "..") {
                if (!parts.empty()) parts.pop_back();
            } else {
                parts.push_back(cur);
            }
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }

    if (parts.empty()) return "/";
    std::string out;
    for (const auto& p : parts) {
        out.push_back('/');
        out += p;
    }
    return out;
}

std::string join(const std::string& dir, const std::string& name) {
    if (dir.empty()) return name;
    if (name.empty()) return dir;
    if (name[0] == '/') return normalizeAbsolute(name, "/");
    if (dir == "/") return "/" + name;
    if (dir.back() == '/') return dir + name;
    return dir + "/" + name;
}

std::string parent(const std::string& path) {
    if (path.empty() || path == "/") return "/";
    size_t end = path.size();
    while (end > 1 && path[end - 1] == '/') --end;
    size_t pos = path.rfind('/', end - 1);
    if (pos == std::string::npos || pos == 0) return "/";
    return path.substr(0, pos);
}

std::string base(const std::string& path) {
    if (path.empty() || path == "/") return "/";
    size_t end = path.size();
    while (end > 1 && path[end - 1] == '/') --end;
    size_t pos = path.rfind('/', end - 1);
    if (pos == std::string::npos) return path.substr(0, end);
    return path.substr(pos + 1, end - pos - 1);
}

bool isUnder(const std::string& path, const std::string& root) {
    if (root.empty()) return false;
    if (root == "/") return !path.empty() && path[0] == '/';
    std::string r = root;
    while (r.size() > 1 && r.back() == '/') r.pop_back();
    if (path == r) return true;
    if (path.size() <= r.size()) return false;
    return path.compare(0, r.size(), r) == 0 && path[r.size()] == '/';
}

std::string formatSize(uint64_t bytes) {
    static const char* units[] = {"B", "KB", "MB", "GB", "TB"};
    double v = static_cast<double>(bytes);
    int u = 0;
    while (v >= 1024.0 && u < 4) {
        v /= 1024.0;
        ++u;
    }
    char buf[48];
    if (u == 0) {
        std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
    } else if (v < 9.95) {
        std::snprintf(buf, sizeof(buf), "%.1f %s", v, units[u]);
    } else {
        std::snprintf(buf, sizeof(buf), "%.0f %s", v, units[u]);
    }
    return std::string(buf);
}

std::string formatDate(time_t t, bool withTime) {
    struct tm tmv;
    if (!localtime_r(&t, &tmv)) return "--/--/--";
    char buf[40];
    if (withTime) {
        std::strftime(buf, sizeof(buf), "%d/%m/%Y %H:%M", &tmv);
    } else {
        std::strftime(buf, sizeof(buf), "%d/%m/%y", &tmv);
    }
    return std::string(buf);
}

std::string formatDateTime(time_t t) { return formatDate(t, true); }

std::vector<std::string> parseColonList(const std::string& text) {
    std::vector<std::string> out;
    std::stringstream ss(text);
    std::string item;
    while (std::getline(ss, item, ':')) {
        if (!item.empty()) out.push_back(item);
    }
    return out;
}

size_t displayWidth(const std::string& s) {
    size_t count = 0;
    size_t pos = 0;
    while (pos < s.size()) {
        pos = nextPos(s, pos);
        ++count;
    }
    return count;
}

size_t nextCharPos(const std::string& s, size_t pos) { return nextPos(s, pos); }

std::string sliceColumns(const std::string& s, size_t startCol, size_t count) {
    return sliceChars(s, startCol, count);
}

std::string fitRight(const std::string& s, size_t width, const char* ellipsis) {
    if (width == 0) return std::string();
    if (displayWidth(s) <= width) return s;
    std::string e = ellipsis ? ellipsis : "~";
    size_t ew = displayWidth(e);
    if (ew >= width) return sliceChars(e, 0, width);
    return sliceChars(s, 0, width - ew) + e;
}

std::string fitLeft(const std::string& s, size_t width, const char* ellipsis) {
    if (width == 0) return std::string();
    size_t total = displayWidth(s);
    if (total <= width) return s;
    std::string e = ellipsis ? ellipsis : "...";
    size_t ew = displayWidth(e);
    if (ew >= width) return sliceChars(e, 0, width);
    size_t keep = width - ew;
    return e + sliceChars(s, total - keep, keep);
}

std::string padRight(const std::string& s, size_t width) {
    size_t w = displayWidth(s);
    if (w >= width) return fitRight(s, width, "");
    return s + std::string(width - w, ' ');
}

std::string padLeft(const std::string& s, size_t width) {
    size_t w = displayWidth(s);
    if (w >= width) return fitRight(s, width, "");
    return std::string(width - w, ' ') + s;
}

}  // namespace pathutil
