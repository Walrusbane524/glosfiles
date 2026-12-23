// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 Guilherme de Menezes Furtado

#pragma once

#include <cstdint>
#include <string>
#include <vector>

// Atributos de celula. Usa apenas as 8 cores basicas do console.
enum Style : uint8_t {
    ST_NONE = 0,
    ST_BOLD = 1,
    ST_INVERSE = 2,
    ST_RED = 4,
    ST_GREEN = 8,
    ST_YELLOW = 16,
    ST_CYAN = 32,
    ST_DIM = 64
};

// Tela virtual 2D. Cada celula guarda um caractere UTF-8 (ou espaco) e estilo.
class Canvas {
public:
    Canvas(int w, int h);

    int width() const { return w_; }
    int height() const { return h_; }

    void clear();
    void set(int x, int y, const std::string& glyph, uint8_t style = 0);
    void set(int x, int y, char c, uint8_t style = 0);
    void text(int x, int y, const std::string& s, uint8_t style = 0, int maxW = -1);
    void fillRect(int x, int y, int w, int h, char c, uint8_t style = 0);

    // Renderiza a tela inteira com sequencias ANSI/VT100. Se color=false,
    // ignora as cores e usa so negrito/inverso (fallback monocromatico).
    std::string render(bool color = true) const;

    // Linhas sem escapes, uteis para testes.
    std::vector<std::string> plain() const;

private:
    struct Cell {
        std::string ch;
        uint8_t style = 0;
    };
    int w_, h_;
    std::vector<Cell> cells_;

    Cell& at(int x, int y);
    const Cell& at(int x, int y) const;
    void putGlyph(int x, int y, const std::string& glyph, uint8_t style);
};
