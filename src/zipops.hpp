// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 Guilherme de Menezes Furtado

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "fsops.hpp"
#include "i18n.hpp"

struct ZipEntry {
    std::string name;     // caminho normalizado, sem '/' final
    std::string rawName;  // nome exato do diretorio central
    bool isDir = false;
    bool isSymlink = false;
    uint16_t method = 0;
    uint32_t crc32 = 0;
    uint64_t compressedSize = 0;
    uint64_t uncompressedSize = 0;
    uint32_t externalAttr = 0;
    uint64_t localHeaderOffset = 0;
};

// Le e valida o diretorio central sem extrair nada.
bool listZip(const std::string& zipPath, std::vector<ZipEntry>& out, std::string& error,
             Lang lang = Lang::Pt);

// Extrai um ZIP (stored ou Deflate) para destDir. Nunca sobrescreve: se algum
// item de destino ja existir, recusa antes de gravar. Em erro ou cancelamento,
// remove o que criou. Suporta progresso e cancelamento via OpCallbacks.
FsResult extractZip(const std::string& zipPath, const std::string& destDir,
                    const OpCallbacks& cb = OpCallbacks(), Lang lang = Lang::Pt);

// Cria um ZIP de src (arquivo ou pasta) em dst. O maior arquivo comprimido usa
// Deflate com Huffman fixo; se nao reduzir, guarda stored. Recusa symlinks e
// tipos especiais dentro da arvore. O ZIP final so aparece por rename atomico.
FsResult createZip(const std::string& src, const std::string& dst,
                   const OpCallbacks& cb = OpCallbacks(), Lang lang = Lang::Pt);

namespace zipops_test {
// Ponto de injecao usado apenas pelos testes para simular cartao removido.
using MountHook = std::string (*)(const char* path);
void setMountIdentityHook(MountHook hook);
}  // namespace zipops_test
