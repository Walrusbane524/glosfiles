// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 Guilherme de Menezes Furtado

#pragma once

#include <string>
#include <vector>

#include "i18n.hpp"

enum class KeyKind {
    Char,
    Shift,
    Symbols,
    Space,
    Backspace,
    Clear,
    CursorLeft,
    CursorRight,
    Ok,
    Cancel
};

struct VKey {
    std::string label;
    KeyKind kind = KeyKind::Char;
    char ch = 0;
    int width = 5;
};

enum class KbResult { None, Submit, Cancel };

// Teclado virtual em grade, com pagina de letras/numeros e de simbolos.
class VirtualKeyboard {
public:
    explicit VirtualKeyboard(std::string initial = "", Lang lang = Lang::Pt);

    const std::string& text() const { return text_; }
    size_t caret() const { return caret_; }
    int page() const { return page_; }
    bool shift() const { return shift_; }
    int selRow() const { return row_; }
    int selCol() const { return col_; }

    const std::vector<std::vector<VKey>>& rows() const { return rows_; }

    void moveUp();
    void moveDown();
    void moveLeft();
    void moveRight();
    KbResult activate();

    // Move o cursor de texto uma posicao de caractere UTF-8.
    void caretLeft();
    void caretRight();

private:
    Lang lang_ = Lang::Pt;
    std::string text_;
    size_t caret_ = 0;
    int page_ = 0;  // 0 = letras/numeros, 1 = simbolos
    bool shift_ = false;
    int row_ = 0;
    int col_ = 0;
    std::vector<std::vector<VKey>> rows_;

    void rebuild();
    int keyCenter(int r, int c) const;
    void clampSelection();
    void insertChar(char ch);
    void backspace();
};
