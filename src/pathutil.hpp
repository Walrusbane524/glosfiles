// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 Guilherme de Menezes Furtado

#pragma once

#include <cstdint>
#include <ctime>
#include <string>
#include <vector>

namespace pathutil {

// Caminho absoluto lexicalmente normalizado (nao resolve symlinks).
std::string normalizeAbsolute(const std::string& input, const std::string& base);
std::string join(const std::string& dir, const std::string& name);
std::string parent(const std::string& path);
std::string base(const std::string& path);
bool isUnder(const std::string& path, const std::string& root);

std::string formatSize(uint64_t bytes);
std::string formatDate(time_t t, bool withTime = false);
std::string formatDateTime(time_t t);

std::vector<std::string> parseColonList(const std::string& text);

// Contagem de caracteres UTF-8 (cada caractere ocupa uma celula na tela).
size_t displayWidth(const std::string& s);
// Avanca/recorta usando a mesma validacao UTF-8 de displayWidth e do Canvas.
size_t nextCharPos(const std::string& s, size_t pos);
std::string sliceColumns(const std::string& s, size_t startCol, size_t count);
std::string fitRight(const std::string& s, size_t width, const char* ellipsis = "~");
std::string fitLeft(const std::string& s, size_t width, const char* ellipsis = "...");
std::string padRight(const std::string& s, size_t width);
std::string padLeft(const std::string& s, size_t width);

}  // namespace pathutil
