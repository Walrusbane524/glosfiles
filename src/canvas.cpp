// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 Guilherme de Menezes Furtado

#include "canvas.hpp"

#include <cstdio>

namespace {

size_t utf8SeqLen(unsigned char c) {
    if (c < 0x80) return 1;
    if (c >= 0xC2 && c <= 0xDF) return 2;
    if (c >= 0xE0 && c <= 0xEF) return 3;
    if (c >= 0xF0 && c <= 0xF4) return 4;
    return 1;
}

bool validCont(unsigned char c) { return (c & 0xC0) == 0x80; }

// Le o proximo caractere UTF-8 de s a partir de pos. Devolve o glifo e avanca pos.
// Rejeita overlong, surrogate, fora de faixa e C0/C1/CONTROLE, trocando por "?".
std::string nextGlyph(const std::string& s, size_t& pos) {
    if (pos >= s.size()) return std::string();
    unsigned char c = static_cast<unsigned char>(s[pos]);
    if (c < 0x80) {
        pos += 1;
        if (c < 0x20 || c == 0x7F) return "?";
        return std::string(1, static_cast<char>(c));
    }
    size_t len = utf8SeqLen(c);
    if (len == 1 || pos + len > s.size()) {
        pos += 1;
        return "?";
    }
    for (size_t i = 1; i < len; ++i) {
        if (!validCont(static_cast<unsigned char>(s[pos + i]))) {
            pos += 1;
            return "?";
        }
    }
    unsigned int cp = 0;
    if (len == 2) {
        cp = ((c & 0x1Fu) << 6) | (static_cast<unsigned char>(s[pos + 1]) & 0x3Fu);
        if (cp < 0x80) {
            pos += 1;
            return "?";
        }
    } else if (len == 3) {
        cp = ((c & 0x0Fu) << 12) |
             ((static_cast<unsigned char>(s[pos + 1]) & 0x3Fu) << 6) |
             (static_cast<unsigned char>(s[pos + 2]) & 0x3Fu);
        if (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF)) {
            pos += 1;
            return "?";
        }
    } else {
        cp = ((c & 0x07u) << 18) |
             ((static_cast<unsigned char>(s[pos + 1]) & 0x3Fu) << 12) |
             ((static_cast<unsigned char>(s[pos + 2]) & 0x3Fu) << 6) |
             (static_cast<unsigned char>(s[pos + 3]) & 0x3Fu);
        if (cp < 0x10000 || cp > 0x10FFFF) {
            pos += 1;
            return "?";
        }
    }
    if (cp >= 0x80 && cp <= 0x9F) {
        pos += len;
        return "?";
    }
    std::string out = s.substr(pos, len);
    pos += len;
    return out;
}

void appendStyle(std::string& out, uint8_t st, bool color) {
    out += "\x1b[0";
    if (st & ST_BOLD) out += ";1";
    else if (st & ST_DIM) out += ";2";
    if (st & ST_INVERSE) out += ";7";
    if (color) {
        if (st & ST_RED) out += ";31";
        if (st & ST_GREEN) out += ";32";
        if (st & ST_YELLOW) out += ";33";
        if (st & ST_CYAN) out += ";36";
    }
    out += "m";
}

}  // namespace

Canvas::Canvas(int w, int h) : w_(w < 1 ? 1 : w), h_(h < 1 ? 1 : h) {
    cells_.resize(static_cast<size_t>(w_) * static_cast<size_t>(h_));
    clear();
}

void Canvas::clear() {
    for (auto& c : cells_) {
        c.ch = " ";
        c.style = 0;
    }
}

Canvas::Cell& Canvas::at(int x, int y) {
    return cells_[static_cast<size_t>(y) * static_cast<size_t>(w_) + static_cast<size_t>(x)];
}

const Canvas::Cell& Canvas::at(int x, int y) const {
    return cells_[static_cast<size_t>(y) * static_cast<size_t>(w_) + static_cast<size_t>(x)];
}

void Canvas::putGlyph(int x, int y, const std::string& glyph, uint8_t style) {
    if (x < 0 || y < 0 || x >= w_ || y >= h_) return;
    Cell& c = at(x, y);
    c.ch = glyph.empty() ? " " : glyph;
    c.style = style;
}

void Canvas::set(int x, int y, const std::string& glyph, uint8_t style) {
    putGlyph(x, y, glyph, style);
}

void Canvas::set(int x, int y, char c, uint8_t style) {
    putGlyph(x, y, std::string(1, c), style);
}

void Canvas::text(int x, int y, const std::string& s, uint8_t style, int maxW) {
    int col = 0;
    size_t pos = 0;
    while (pos < s.size()) {
        if (maxW >= 0 && col >= maxW) break;
        std::string glyph = nextGlyph(s, pos);
        if (glyph.empty()) break;
        putGlyph(x + col, y, glyph, style);
        ++col;
    }
}

void Canvas::fillRect(int x, int y, int w, int h, char c, uint8_t style) {
    if (w <= 0 || h <= 0) return;
    std::string glyph(1, c);
    for (int yy = y; yy < y + h; ++yy) {
        for (int xx = x; xx < x + w; ++xx) {
            putGlyph(xx, yy, glyph, style);
        }
    }
}

std::string Canvas::render(bool color) const {
    std::string out;
    out.reserve(static_cast<size_t>(w_) * static_cast<size_t>(h_) * 3 + static_cast<size_t>(h_) * 12);
    out += "\x1b[H";
    for (int y = 0; y < h_; ++y) {
        char pos[24];
        std::snprintf(pos, sizeof(pos), "\x1b[%d;1H", y + 1);
        out += pos;
        uint8_t cur = 255;
        for (int x = 0; x < w_; ++x) {
            const Cell& c = at(x, y);
            if (c.style != cur) {
                appendStyle(out, c.style, color);
                cur = c.style;
            }
            out += c.ch;
        }
    }
    out += "\x1b[0m";
    return out;
}

std::vector<std::string> Canvas::plain() const {
    std::vector<std::string> lines;
    lines.reserve(static_cast<size_t>(h_));
    for (int y = 0; y < h_; ++y) {
        std::string line;
        for (int x = 0; x < w_; ++x) {
            line += at(x, y).ch;
        }
        lines.push_back(line);
    }
    return lines;
}
