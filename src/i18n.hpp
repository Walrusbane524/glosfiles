// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 Guilherme de Menezes Furtado

#pragma once

#include <string>

// Interface em portugues ou ingles. As duas tabelas moram no mesmo binario
// estatico; a troca em tempo de execucao so escolhe ponteiros para literais.
enum class Lang { Pt, En };

namespace i18n {

inline const char* tr(Lang lang, const char* pt, const char* en) {
    return lang == Lang::En ? en : pt;
}

inline std::string tr(Lang lang, const std::string& pt, const std::string& en) {
    return lang == Lang::En ? en : pt;
}

inline const char* code(Lang lang) { return lang == Lang::En ? "en" : "pt"; }

inline bool parse(const std::string& raw, Lang& out) {
    std::string s;
    for (char c : raw) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        s.push_back(c);
    }
    if (s.rfind("en", 0) == 0) {
        out = Lang::En;
        return true;
    }
    if (s.rfind("pt", 0) == 0) {
        out = Lang::Pt;
        return true;
    }
    return false;
}

}  // namespace i18n
