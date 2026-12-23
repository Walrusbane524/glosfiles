// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 Guilherme de Menezes Furtado

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "i18n.hpp"

enum class TextEncoding { Utf8, Utf8Bom, Utf16Le, Utf16Be, Latin1 };

enum class TextReadError { None, Open, NotRegular, Read, TooLarge, Binary };

struct TextDocument {
    std::string text;  // UTF-8, LF, TAB expandido para 4 espacos, controles neutralizados
    TextEncoding encoding = TextEncoding::Utf8;
    uint64_t bytes = 0;
};

struct TextReadResult {
    bool ok = false;
    TextReadError error = TextReadError::None;
    std::string message;
    TextDocument doc;
};

// Limite de seguranca para leitura em memoria no console.
constexpr uint64_t kMaxTextViewBytes = 16ULL * 1024ULL * 1024ULL;
// Limite de linhas visuais para nao estourar memoria com arquivos patologicos.
constexpr size_t kMaxViewLines = 100000;

// Decodifica bytes ja lidos. Aceita UTF-8 (com ou sem BOM), UTF-16 LE/BE
// (com BOM ou texto ASCII sem BOM) e ANSI/Windows-1252; recusa binarios.
TextReadResult decodeTextBuffer(const std::string& raw, Lang lang = Lang::Pt);

// Le um arquivo regular (inclui destino de symlink) e devolve o texto decodificado.
TextReadResult loadTextDocument(const std::string& path, Lang lang = Lang::Pt);

// Quebra o texto em linhas visuais de ate `width` caracteres, preservando
// paragrafos vazios e quebrando palavras longas. Se passar de maxLines, para e
// marca *tooMany=true (quando fornecido).
std::vector<std::string> wrapTextDocument(const std::string& text, size_t width,
                                          bool* tooMany = nullptr,
                                          size_t maxLines = kMaxViewLines);
