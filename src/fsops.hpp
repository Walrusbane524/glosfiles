// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 Guilherme de Menezes Furtado

#pragma once

#include <cstdint>
#include <ctime>
#include <functional>
#include <string>
#include <sys/types.h>
#include <vector>

#include "i18n.hpp"

struct DirEntry {
    std::string name;
    bool isDir = false;
    bool isSymlink = false;
    bool isRegular = false;
    bool isOther = false;
    uint64_t size = 0;
    time_t mtime = 0;
    mode_t mode = 0;
    unsigned char typeChar() const {
        if (isDir) return 'D';
        if (isSymlink) return 'L';
        if (isRegular) return 'F';
        return '?';
    }
};

struct VolumeInfo {
    bool ok = false;
    uint64_t total = 0;
    uint64_t freeAvail = 0;
    uint64_t freeTotal = 0;
};

struct FsResult {
    bool ok = false;
    bool cancelled = false;
    std::string error;
};

struct OpCallbacks {
    // bytesDone, bytesTotal, arquivo atual
    std::function<void(uint64_t, uint64_t, const std::string&)> progress;
    // Se retornar true, a operacao e cancelada com seguranca.
    std::function<bool()> cancelled;
};

// Lista uma pasta. Ordena pastas primeiro, depois nome sem diferenciar maiusculas.
bool listDirectory(const std::string& path, std::vector<DirEntry>& out, std::string& error,
                   bool showHidden, Lang lang = Lang::Pt);
bool statEntry(const std::string& path, DirEntry& out, std::string& error,
               Lang lang = Lang::Pt);
bool statVolume(const std::string& path, VolumeInfo& out, std::string& error,
                Lang lang = Lang::Pt);

// Soma o tamanho dos arquivos (sem seguir symlinks). Retorna UINT64_MAX em erro.
uint64_t treeSize(const std::string& path, std::string& error, int maxDepth = 64,
                  Lang lang = Lang::Pt);

// Tipo do sistema de arquivos que contem o caminho (ex.: "vfat", "exfat").
std::string fsTypeAt(const std::string& path);

// Identidade da montagem que contem o caminho. Vazia se nao foi possivel ler.
std::string mountIdentityAt(const std::string& path);

// Valida um nome de arquivo/pasta. Em FAT/exFAT tambem recusa caracteres proibidos.
bool validateName(const std::string& name, bool fatLike, std::string& error,
                  Lang lang = Lang::Pt);

FsResult copyPath(const std::string& src, const std::string& dst, bool overwrite,
                  const OpCallbacks& cb = OpCallbacks(), Lang lang = Lang::Pt);
// forceCopyFallback=true forca o caminho copiar+apagar (usado em testes).
FsResult movePath(const std::string& src, const std::string& dst, bool overwrite,
                  const OpCallbacks& cb = OpCallbacks(), bool forceCopyFallback = false,
                  Lang lang = Lang::Pt);
FsResult removePath(const std::string& path, Lang lang = Lang::Pt);
FsResult renamePath(const std::string& src, const std::string& dst, Lang lang = Lang::Pt);
FsResult createDirectory(const std::string& path, Lang lang = Lang::Pt);

// Verifica se o ponto de montagem aparece em /proc/self/mountinfo.
bool mountTableContains(const std::string& mountPoint);

// Ponto de injecao de falha usado apenas pelos testes. O hook recebe o caminho
// da pasta e o numero da chamada a readdir (0, 1, 2...) e devolve 0 para seguir
// normalmente ou um errno (ex.: EIO) para simular falha de leitura. Em producao
// o ponteiro fica nulo.
namespace fsops_test {
using ReaddirErrorHook = int (*)(const char* path, int callIndex);
using MountIdentityHook = std::string (*)(const char* path);
void setReaddirErrorHook(ReaddirErrorHook hook);
void setMountIdentityHook(MountIdentityHook hook);
}  // namespace fsops_test
