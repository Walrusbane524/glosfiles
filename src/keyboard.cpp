// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 Guilherme de Menezes Furtado

#include "keyboard.hpp"

#include <algorithm>
#include <cstdlib>
#include <limits>

namespace {

VKey makeChar(char ch) {
    VKey k;
    k.label = std::string(1, ch);
    k.kind = KeyKind::Char;
    k.ch = ch;
    k.width = 5;
    return k;
}

VKey makeSpecial(const std::string& label, KeyKind kind) {
    VKey k;
    k.label = label;
    k.kind = kind;
    k.ch = 0;
    k.width = std::max(5, static_cast<int>(label.size()) + 4);
    return k;
}

bool isCont(unsigned char c) { return (c & 0xC0) == 0x80; }

}  // namespace

VirtualKeyboard::VirtualKeyboard(std::string initial, Lang lang)
    : lang_(lang), text_(std::move(initial)) {
    caret_ = text_.size();
    rebuild();
}

void VirtualKeyboard::rebuild() {
    rows_.clear();
    std::vector<std::string> charRows;
    if (page_ == 0) {
        charRows = {"1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm_./"};
        if (shift_) {
            for (auto& r : charRows) {
                for (char& c : r) {
                    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
                }
            }
        }
    } else {
        charRows = {"!@#$%&*()?", "=+-_.,;:'\"", "/\\|^[]{}<>"};
    }
    for (const auto& r : charRows) {
        std::vector<VKey> row;
        for (char c : r) row.push_back(makeChar(c));
        rows_.push_back(std::move(row));
    }

    std::vector<VKey> specials;
    specials.push_back(makeSpecial("SHIFT", KeyKind::Shift));
    specials.push_back(makeSpecial(page_ == 0 ? "123" : "ABC", KeyKind::Symbols));
    specials.push_back(makeSpecial(i18n::tr(lang_, "ESPACO", "SPACE"), KeyKind::Space));
    specials.push_back(makeSpecial(i18n::tr(lang_, "APAGAR", "DELETE"), KeyKind::Backspace));
    rows_.push_back(std::move(specials));

    std::vector<VKey> actions;
    actions.push_back(makeSpecial("<", KeyKind::CursorLeft));
    actions.push_back(makeSpecial(">", KeyKind::CursorRight));
    actions.push_back(makeSpecial(i18n::tr(lang_, "LIMPAR", "CLEAR"), KeyKind::Clear));
    actions.push_back(makeSpecial("OK", KeyKind::Ok));
    actions.push_back(makeSpecial(i18n::tr(lang_, "CANCELAR", "CANCEL"), KeyKind::Cancel));
    rows_.push_back(std::move(actions));

    clampSelection();
}

void VirtualKeyboard::clampSelection() {
    if (rows_.empty()) {
        row_ = col_ = 0;
        return;
    }
    row_ = std::max(0, std::min(row_, static_cast<int>(rows_.size()) - 1));
    int maxCol = static_cast<int>(rows_[row_].size()) - 1;
    col_ = std::max(0, std::min(col_, maxCol));
}

int VirtualKeyboard::keyCenter(int r, int c) const {
    int x = 0;
    for (int i = 0; i < c; ++i) x += rows_[r][i].width;
    return x + rows_[r][c].width / 2;
}

void VirtualKeyboard::moveLeft() {
    if (rows_.empty()) return;
    if (col_ > 0) --col_;
}

void VirtualKeyboard::moveRight() {
    if (rows_.empty()) return;
    if (col_ + 1 < static_cast<int>(rows_[row_].size())) ++col_;
}

void VirtualKeyboard::moveUp() {
    if (rows_.empty() || row_ <= 0) return;
    int center = keyCenter(row_, col_);
    --row_;
    int best = 0;
    int bestDiff = std::numeric_limits<int>::max();
    for (int c = 0; c < static_cast<int>(rows_[row_].size()); ++c) {
        int diff = std::abs(keyCenter(row_, c) - center);
        if (diff < bestDiff) {
            bestDiff = diff;
            best = c;
        }
    }
    col_ = best;
}

void VirtualKeyboard::moveDown() {
    if (rows_.empty() || row_ + 1 >= static_cast<int>(rows_.size())) return;
    int center = keyCenter(row_, col_);
    ++row_;
    int best = 0;
    int bestDiff = std::numeric_limits<int>::max();
    for (int c = 0; c < static_cast<int>(rows_[row_].size()); ++c) {
        int diff = std::abs(keyCenter(row_, c) - center);
        if (diff < bestDiff) {
            bestDiff = diff;
            best = c;
        }
    }
    col_ = best;
}

void VirtualKeyboard::caretLeft() {
    if (caret_ == 0) return;
    --caret_;
    while (caret_ > 0 && isCont(static_cast<unsigned char>(text_[caret_]))) --caret_;
}

void VirtualKeyboard::caretRight() {
    if (caret_ >= text_.size()) return;
    ++caret_;
    while (caret_ < text_.size() && isCont(static_cast<unsigned char>(text_[caret_]))) ++caret_;
}

void VirtualKeyboard::insertChar(char ch) {
    if (text_.size() >= 255) return;
    text_.insert(text_.begin() + static_cast<long>(caret_), ch);
    ++caret_;
}

void VirtualKeyboard::backspace() {
    if (caret_ == 0) return;
    size_t start = caret_ - 1;
    while (start > 0 && isCont(static_cast<unsigned char>(text_[start]))) --start;
    text_.erase(start, caret_ - start);
    caret_ = start;
}

KbResult VirtualKeyboard::activate() {
    if (rows_.empty()) return KbResult::None;
    const VKey& k = rows_[row_][col_];
    switch (k.kind) {
        case KeyKind::Char:
            insertChar(k.ch);
            return KbResult::None;
        case KeyKind::Shift:
            shift_ = !shift_;
            rebuild();
            return KbResult::None;
        case KeyKind::Symbols:
            page_ = 1 - page_;
            rebuild();
            return KbResult::None;
        case KeyKind::Space:
            insertChar(' ');
            return KbResult::None;
        case KeyKind::Backspace:
            backspace();
            return KbResult::None;
        case KeyKind::Clear:
            text_.clear();
            caret_ = 0;
            return KbResult::None;
        case KeyKind::CursorLeft:
            caretLeft();
            return KbResult::None;
        case KeyKind::CursorRight:
            caretRight();
            return KbResult::None;
        case KeyKind::Ok:
            return KbResult::Submit;
        case KeyKind::Cancel:
            return KbResult::Cancel;
    }
    return KbResult::None;
}
