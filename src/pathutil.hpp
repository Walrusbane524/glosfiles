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
std::string fitRight(const std::string& s, size_t width, const char* ellipsis = "~");
std::string fitLeft(const std::string& s, size_t width, const char* ellipsis = "...");
std::string padRight(const std::string& s, size_t width);
std::string padLeft(const std::string& s, size_t width);

}  // namespace pathutil
