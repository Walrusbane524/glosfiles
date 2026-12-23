// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 Guilherme de Menezes Furtado

#include "fsops.hpp"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <fstream>
#include <limits>
#include <sstream>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include "pathutil.hpp"

namespace {

bool destinationInsideSource(const std::string& src, const std::string& dst) {
    if (pathutil::isUnder(dst, src)) return true;
    char srcBuf[PATH_MAX];
    char parentBuf[PATH_MAX];
    std::string srcReal = realpath(src.c_str(), srcBuf) ? std::string(srcBuf) : src;
    std::string dstParent = pathutil::parent(dst);
    if (realpath(dstParent.c_str(), parentBuf) != nullptr) {
        if (pathutil::isUnder(std::string(parentBuf), srcReal)) return true;
    }
    return false;
}

std::string sysErr(Lang lang, const std::string& what, int err) {
    const char* msg = nullptr;
    switch (err) {
        case ENOENT:
            msg = i18n::tr(lang, "Arquivo ou pasta nao encontrado", "File or folder not found");
            break;
        case EACCES:
        case EPERM:
            msg = i18n::tr(lang, "Permissao negada", "Permission denied");
            break;
        case ENOSPC:
            msg = i18n::tr(lang, "Sem espaco no destino", "No space left on destination");
            break;
        case EROFS:
            msg = i18n::tr(lang, "Sistema de arquivos somente leitura", "Read-only file system");
            break;
        case EIO:
            msg = i18n::tr(lang, "Erro de leitura/escrita", "Input/output error");
            break;
        case EEXIST:
            msg = i18n::tr(lang, "Ja existe", "Already exists");
            break;
        case ENAMETOOLONG:
            msg = i18n::tr(lang, "Nome ou caminho longo demais", "File name too long");
            break;
        case EXDEV:
            msg = i18n::tr(lang, "Volumes diferentes", "Cross-device link");
            break;
        case ELOOP:
            msg = i18n::tr(lang, "Muitos links simbolicos", "Too many symbolic links");
            break;
        case ENOTDIR:
            msg = i18n::tr(lang, "Nao e uma pasta", "Not a directory");
            break;
        case EISDIR:
            msg = i18n::tr(lang, "E uma pasta", "Is a directory");
            break;
        case ENOTEMPTY:
            msg = i18n::tr(lang, "Pasta nao esta vazia", "Directory not empty");
            break;
        case EBUSY:
            msg = i18n::tr(lang, "Recurso ocupado", "Resource busy");
            break;
        default:
            msg = std::strerror(err);
            break;
    }
    return what + ": " + msg;
}

std::string lowerAscii(const std::string& s) {
    std::string out = s;
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return out;
}

std::string unescapeMount(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 3 < s.size() && s[i + 1] >= '0' && s[i + 1] <= '7' &&
            s[i + 2] >= '0' && s[i + 2] <= '7' && s[i + 3] >= '0' && s[i + 3] <= '7') {
            int v = (s[i + 1] - '0') * 64 + (s[i + 2] - '0') * 8 + (s[i + 3] - '0');
            out.push_back(static_cast<char>(v));
            i += 3;
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

// Nome curto de temporario no mesmo diretorio do destino. Nao usa o nome final
// como prefixo porque no FAT/exFAT um nome valido pode ja estar perto do limite
// de 255 e o sufixo faria a copia falhar com ENAMETOOLONG.
std::string tempSibling(const std::string& dst, const char* tag, int seq) {
    return pathutil::join(pathutil::parent(dst), std::string(".glosfiles-") + tag + "-" +
                          std::to_string(static_cast<long long>(getpid())) + "-" +
                          std::to_string(seq));
}

struct CopyState {
    const OpCallbacks* cb = nullptr;
    Lang lang = Lang::Pt;
    uint64_t total = 0;
    uint64_t done = 0;
    bool cancelled = false;
    bool mountChanged = false;
    std::string error;
    std::string srcMount;
    std::string dstMount;
    std::vector<std::string> createdDirs;
    int tempSeq = 0;
};

bool mountIdentityChanged(const std::string& path, const std::string& expected) {
    if (expected.empty()) return false;
    return mountIdentityAt(path) != expected;
}

const char* mountChangedError(Lang lang) {
    return i18n::tr(lang,
                    "TF-2 alterado durante a operacao. Operacao interrompida por seguranca.",
                    "TF-2 changed during the operation. Operation stopped for safety.");
}

bool checkMounts(CopyState& st, const std::string& src, const std::string& dst) {
    if (st.mountChanged) return true;
    if (mountIdentityChanged(src, st.srcMount) ||
        mountIdentityChanged(pathutil::parent(dst), st.dstMount)) {
        st.mountChanged = true;
        st.error = mountChangedError(st.lang);
        return true;
    }
    return false;
}

bool emitProgress(CopyState& st, const std::string& current) {
    if (st.cb && st.cb->progress) {
        st.cb->progress(st.done, st.total, current);
    }
    return true;
}

bool checkCancel(CopyState& st) {
    if (st.cb && st.cb->cancelled && st.cb->cancelled()) {
        st.cancelled = true;
        st.error = i18n::tr(st.lang, "Operacao cancelada.", "Operation cancelled.");
        return true;
    }
    return false;
}

bool checkInterrupted(CopyState& st, const std::string& src, const std::string& dst) {
    if (checkCancel(st)) return true;
    return checkMounts(st, src, dst);
}

bool syncFilesystemOf(const std::string& path) {
    int fd = open(path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return false;
    int rc;
    do {
        rc = syncfs(fd);
    } while (rc != 0 && errno == EINTR);
    int err = errno;
    close(fd);
    errno = err;
    return rc == 0;
}

const char* tooDeepError(Lang lang) {
    return i18n::tr(lang, "Arvore de pastas profunda demais (mais de 64 niveis).",
                    "Folder tree too deep (more than 64 levels).");
}

fsops_test::ReaddirErrorHook g_readdirErrorHook = nullptr;
fsops_test::MountIdentityHook g_mountIdentityHook = nullptr;

// Le uma entrada da pasta passando pelo ponto de injecao de falha dos testes.
// Devolve true quando veio uma entrada; false no fim (readErr == 0) ou em erro.
bool nextDirEntry(DIR* d, const std::string& path, int& callIndex, struct dirent*& entry,
                  int& readErr) {
    entry = nullptr;
    readErr = 0;
    if (g_readdirErrorHook) {
        int injected = g_readdirErrorHook(path.c_str(), callIndex);
        if (injected != 0) {
            readErr = injected;
            ++callIndex;
            return false;
        }
    }
    ++callIndex;
    errno = 0;
    entry = readdir(d);
    if (!entry) {
        readErr = errno;
        return false;
    }
    return true;
}

uint64_t treeSizeRec(const std::string& path, std::string& error, int depth, int maxDepth,
                     bool& failed, Lang lang) {
    if (failed) return 0;
    if (depth > maxDepth) {
        failed = true;
        error = tooDeepError(lang);
        return 0;
    }
    struct stat st;
    if (lstat(path.c_str(), &st) != 0) {
        failed = true;
        error = sysErr(lang, i18n::tr(lang, "Nao foi possivel ler '" + path + "'",
                                "Could not read '" + path + "'"), errno);
        return 0;
    }
    if (S_ISREG(st.st_mode)) return static_cast<uint64_t>(st.st_size);
    if (S_ISLNK(st.st_mode)) return 0;
    if (!S_ISDIR(st.st_mode)) {
        failed = true;
        error = i18n::tr(lang, "Tipo de arquivo nao suportado: " + path,
                         "Unsupported file type: " + path);
        return 0;
    }
    DIR* d = opendir(path.c_str());
    if (!d) {
        failed = true;
        error = sysErr(lang, i18n::tr(lang, "Nao foi possivel abrir '" + path + "'",
                                "Could not open '" + path + "'"), errno);
        return 0;
    }
    uint64_t total = 0;
    int callIndex = 0;
    for (;;) {
        struct dirent* de = nullptr;
        int readErr = 0;
        if (!nextDirEntry(d, path, callIndex, de, readErr)) {
            if (readErr != 0) {
                failed = true;
                error = sysErr(lang, i18n::tr(lang, "Nao foi possivel ler a pasta '" + path + "'",
                                        "Could not read folder '" + path + "'"), readErr);
            }
            break;
        }
        if (std::strcmp(de->d_name, ".") == 0 || std::strcmp(de->d_name, "..") == 0) continue;
        std::string child = pathutil::join(path, de->d_name);
        uint64_t n = treeSizeRec(child, error, depth + 1, maxDepth, failed, lang);
        if (failed) break;
        if (total > std::numeric_limits<uint64_t>::max() - n) {
            total = std::numeric_limits<uint64_t>::max();
        } else {
            total += n;
        }
    }
    closedir(d);
    return total;
}

bool writeAll(int fd, const char* data, size_t len) {
    size_t off = 0;
    while (off < len) {
        ssize_t w = write(fd, data + off, len - off);
        if (w < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (w == 0) {
            errno = ENOSPC;
            return false;
        }
        off += static_cast<size_t>(w);
    }
    return true;
}

bool copyRegular(const std::string& src, const std::string& dst, const struct stat& sst,
                 bool overwrite, CopyState& st) {
    if (checkInterrupted(st, src, dst)) return false;
    struct stat dstSt;
    if (lstat(dst.c_str(), &dstSt) == 0) {
        if (S_ISDIR(dstSt.st_mode)) {
            st.error = i18n::tr(st.lang, "Destino ja existe e e uma pasta: " + dst,
                                "Destination already exists and is a folder: " + dst);
            return false;
        }
        if (!overwrite) {
            st.error = i18n::tr(st.lang, "Destino ja existe: " + dst,
                                "Destination already exists: " + dst);
            return false;
        }
    } else if (errno != ENOENT) {
        st.error = sysErr(st.lang, i18n::tr(st.lang, "Nao foi possivel verificar o destino '" + dst + "'",
                                   "Could not check destination '" + dst + "'"), errno);
        return false;
    }

    int in = open(src.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (in < 0) {
        st.error = sysErr(st.lang, i18n::tr(st.lang, "Nao foi possivel abrir '" + src + "'",
                                   "Could not open '" + src + "'"), errno);
        return false;
    }
    struct stat fst;
    if (fstat(in, &fst) != 0 || !S_ISREG(fst.st_mode)) {
        st.error = i18n::tr(st.lang, "Origem nao e um arquivo regular: " + src,
                            "Source is not a regular file: " + src);
        close(in);
        return false;
    }

    int out = -1;
    std::string tmp;
    int openErrno = 0;
    for (int attempt = 0; attempt < 100 && out < 0; ++attempt) {
        st.tempSeq += 1;
        tmp = tempSibling(dst, "part", st.tempSeq);
        out = open(tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        if (out < 0) {
            openErrno = errno;
            if (openErrno != EEXIST) break;
        }
    }
    if (out < 0) {
        st.error = sysErr(st.lang, i18n::tr(st.lang,
                                   "Nao foi possivel criar temporario em '" + pathutil::parent(dst) + "'",
                                   "Could not create temporary file in '" + pathutil::parent(dst) + "'"),
                          openErrno);
        close(in);
        return false;
    }

    bool ok = true;
    char buf[65536];
    for (;;) {
        if (checkInterrupted(st, src, dst)) {
            ok = false;
            break;
        }
        ssize_t n = read(in, buf, sizeof(buf));
        if (n < 0) {
            if (errno == EINTR) continue;
            st.error = sysErr(st.lang, i18n::tr(st.lang, "Erro ao ler '" + src + "'",
                                       "Error reading '" + src + "'"), errno);
            ok = false;
            break;
        }
        if (n == 0) break;
        if (!writeAll(out, buf, static_cast<size_t>(n))) {
            int e = errno;
            st.error = sysErr(st.lang, i18n::tr(st.lang, "Erro ao escrever em '" + dst + "'",
                                       "Error writing to '" + dst + "'"), e);
            ok = false;
            break;
        }
        st.done += static_cast<uint64_t>(n);
        emitProgress(st, src);
    }
    close(in);

    if (ok) {
        if (fsync(out) != 0) {
            st.error = sysErr(st.lang, i18n::tr(st.lang, "Erro ao gravar '" + dst + "'",
                                       "Error saving '" + dst + "'"), errno);
            ok = false;
        }
    }
    if (ok) {
        // Em FAT/exFAT fchmod pode falhar; permissao nao e essencial la.
        // Em ext4 preserva o modo do arquivo original.
        (void)fchmod(out, sst.st_mode & 07777);
    }
    if (ok) {
        struct timespec times[2];
        times[0] = sst.st_atim;
        times[1] = sst.st_mtim;
        (void)futimens(out, times);
    }
    if (close(out) != 0 && ok) {
        st.error = sysErr(st.lang, i18n::tr(st.lang, "Erro ao finalizar '" + dst + "'",
                                   "Error finishing '" + dst + "'"), errno);
        ok = false;
    }
    if (ok && checkMounts(st, src, dst)) ok = false;
    if (ok) {
        if (rename(tmp.c_str(), dst.c_str()) != 0) {
            st.error = sysErr(st.lang, i18n::tr(st.lang, "Nao foi possivel gravar '" + dst + "'",
                                       "Could not save '" + dst + "'"), errno);
            ok = false;
        }
    }
    if (!ok) {
        // Se o cartao de destino foi trocado, nao mexe em caminho no cartao novo.
        if (!mountIdentityChanged(pathutil::parent(dst), st.dstMount)) {
            unlink(tmp.c_str());
        }
    }
    return ok;
}

bool copySymlink(const std::string& src, const std::string& dst, const struct stat& sst,
                 bool overwrite, CopyState& st) {
    if (checkInterrupted(st, src, dst)) return false;
    struct stat dstSt;
    if (lstat(dst.c_str(), &dstSt) == 0) {
        if (S_ISDIR(dstSt.st_mode)) {
            st.error = i18n::tr(st.lang, "Destino ja existe e e uma pasta: " + dst,
                                "Destination already exists and is a folder: " + dst);
            return false;
        }
        if (!overwrite) {
            st.error = i18n::tr(st.lang, "Destino ja existe: " + dst,
                                "Destination already exists: " + dst);
            return false;
        }
    }
    size_t cap = (sst.st_size > 0) ? static_cast<size_t>(sst.st_size) + 2 : 256;
    for (int tries = 0; tries < 5; ++tries) {
        std::vector<char> buf(cap);
        ssize_t n = readlink(src.c_str(), buf.data(), buf.size());
        if (n < 0) {
            st.error = sysErr(st.lang, i18n::tr(st.lang, "Nao foi possivel ler o link '" + src + "'",
                                       "Could not read link '" + src + "'"), errno);
            return false;
        }
        if (static_cast<size_t>(n) < buf.size()) {
            std::string target(buf.data(), static_cast<size_t>(n));
            if (checkInterrupted(st, src, dst)) return false;
            std::string tmp;
            bool created = false;
            int linkErrno = 0;
            for (int attempt = 0; attempt < 100 && !created; ++attempt) {
                st.tempSeq += 1;
                tmp = tempSibling(dst, "link", st.tempSeq);
                if (symlink(target.c_str(), tmp.c_str()) == 0) {
                    created = true;
                } else {
                    linkErrno = errno;
                    if (linkErrno != EEXIST) break;
                }
            }
            if (!created) {
                st.error = sysErr(st.lang, i18n::tr(st.lang,
                                           "Nao foi possivel criar o link em '" + dst + "'",
                                           "Could not create link at '" + dst + "'"), linkErrno);
                return false;
            }
            if (checkMounts(st, src, dst)) {
                if (!mountIdentityChanged(pathutil::parent(dst), st.dstMount)) unlink(tmp.c_str());
                return false;
            }
            if (rename(tmp.c_str(), dst.c_str()) != 0) {
                st.error = sysErr(st.lang, i18n::tr(st.lang, "Nao foi possivel gravar o link '" + dst + "'",
                                           "Could not save link '" + dst + "'"), errno);
                if (!mountIdentityChanged(pathutil::parent(dst), st.dstMount)) unlink(tmp.c_str());
                return false;
            }
            struct timespec times[2];
            times[0] = sst.st_atim;
            times[1] = sst.st_mtim;
            utimensat(AT_FDCWD, dst.c_str(), times, AT_SYMLINK_NOFOLLOW);
            st.done += static_cast<uint64_t>(target.size());
            emitProgress(st, src);
            return true;
        }
        cap = static_cast<size_t>(n) + 16;
    }
    st.error = i18n::tr(st.lang, "Link simbolico grande demais: " + src,
                        "Symbolic link too large: " + src);
    return false;
}

bool copyOne(const std::string& src, const std::string& dst, bool overwrite, CopyState& st,
             int depth) {
    if (checkInterrupted(st, src, dst)) return false;
    if (depth > 64) {
        st.error = tooDeepError(st.lang);
        return false;
    }
    struct stat sst;
    if (lstat(src.c_str(), &sst) != 0) {
        st.error = sysErr(st.lang, i18n::tr(st.lang, "Nao foi possivel ler '" + src + "'",
                                   "Could not read '" + src + "'"), errno);
        return false;
    }
    if (S_ISREG(sst.st_mode)) {
        return copyRegular(src, dst, sst, overwrite, st);
    }
    if (S_ISLNK(sst.st_mode)) {
        return copySymlink(src, dst, sst, overwrite, st);
    }
    if (!S_ISDIR(sst.st_mode)) {
        st.error = i18n::tr(st.lang, "Tipo de arquivo nao suportado: " + src,
                            "Unsupported file type: " + src);
        return false;
    }

    // Diretorio: nunca sobrescreve o que ja existe.
    struct stat dstSt;
    if (lstat(dst.c_str(), &dstSt) == 0) {
        st.error = i18n::tr(st.lang, "Destino ja existe: " + dst,
                            "Destination already exists: " + dst);
        return false;
    } else if (errno != ENOENT) {
        st.error = sysErr(st.lang, i18n::tr(st.lang, "Nao foi possivel verificar o destino '" + dst + "'",
                                   "Could not check destination '" + dst + "'"), errno);
        return false;
    }
    mode_t finalMode = sst.st_mode & 07777;
    if (checkInterrupted(st, src, dst)) return false;
    if (mkdir(dst.c_str(), finalMode | S_IRWXU) != 0) {
        st.error = sysErr(st.lang, i18n::tr(st.lang, "Nao foi possivel criar a pasta '" + dst + "'",
                                   "Could not create folder '" + dst + "'"), errno);
        return false;
    }
    st.createdDirs.push_back(dst);
    emitProgress(st, src);

    DIR* d = opendir(src.c_str());
    if (!d) {
        st.error = sysErr(st.lang, i18n::tr(st.lang, "Nao foi possivel abrir '" + src + "'",
                                   "Could not open '" + src + "'"), errno);
        return false;
    }
    bool ok = true;
    int callIndex = 0;
    for (;;) {
        struct dirent* de = nullptr;
        int readErr = 0;
        if (!nextDirEntry(d, src, callIndex, de, readErr)) {
            if (readErr != 0) {
                st.error = sysErr(st.lang, i18n::tr(st.lang, "Nao foi possivel ler a pasta '" + src + "'",
                                           "Could not read folder '" + src + "'"), readErr);
                ok = false;
            }
            break;
        }
        if (std::strcmp(de->d_name, ".") == 0 || std::strcmp(de->d_name, "..") == 0) continue;
        if (checkInterrupted(st, src, dst)) {
            ok = false;
            break;
        }
        std::string sChild = pathutil::join(src, de->d_name);
        std::string dChild = pathutil::join(dst, de->d_name);
        if (!copyOne(sChild, dChild, false, st, depth + 1)) {
            ok = false;
            break;
        }
    }
    closedir(d);
    if (!ok) return false;

    // Em FAT/exFAT chmod/chown nao funcionam como no ext4; ignorar falha.
    (void)chmod(dst.c_str(), finalMode);
    struct timespec times[2];
    times[0] = sst.st_atim;
    times[1] = sst.st_mtim;
    utimensat(AT_FDCWD, dst.c_str(), times, AT_SYMLINK_NOFOLLOW);
    return true;
}

// Verifica a profundidade antes de apagar: uma recusa nao pode deixar a pasta
// parcialmente removida.
bool checkTreeDepth(const std::string& path, int depth, int maxDepth, std::string& error,
                    Lang lang) {
    if (depth > maxDepth) {
        error = tooDeepError(lang);
        return false;
    }
    struct stat st;
    if (lstat(path.c_str(), &st) != 0) {
        error = sysErr(lang, i18n::tr(lang, "Nao foi possivel acessar '" + path + "'",
                                "Could not access '" + path + "'"), errno);
        return false;
    }
    if (!S_ISDIR(st.st_mode)) return true;
    DIR* d = opendir(path.c_str());
    if (!d) {
        error = sysErr(lang, i18n::tr(lang, "Nao foi possivel abrir '" + path + "'",
                                "Could not open '" + path + "'"), errno);
        return false;
    }
    bool ok = true;
    int callIndex = 0;
    for (;;) {
        struct dirent* de = nullptr;
        int readErr = 0;
        if (!nextDirEntry(d, path, callIndex, de, readErr)) {
            if (readErr != 0) {
                error = sysErr(lang, i18n::tr(lang, "Nao foi possivel ler a pasta '" + path + "'",
                                        "Could not read folder '" + path + "'"), readErr);
                ok = false;
            }
            break;
        }
        if (std::strcmp(de->d_name, ".") == 0 || std::strcmp(de->d_name, "..") == 0) continue;
        if (!checkTreeDepth(pathutil::join(path, de->d_name), depth + 1, maxDepth, error, lang)) {
            ok = false;
            break;
        }
    }
    closedir(d);
    return ok;
}

FsResult removeRec(const std::string& path, int depth, Lang lang) {
    FsResult r;
    if (depth > 64) {
        r.error = tooDeepError(lang);
        return r;
    }
    struct stat st;
    if (lstat(path.c_str(), &st) != 0) {
        r.error = sysErr(lang, i18n::tr(lang, "Nao foi possivel acessar '" + path + "'",
                                  "Could not access '" + path + "'"), errno);
        return r;
    }
    if (S_ISDIR(st.st_mode)) {
        DIR* d = opendir(path.c_str());
        if (!d) {
            r.error = sysErr(lang, i18n::tr(lang, "Nao foi possivel abrir '" + path + "'",
                                      "Could not open '" + path + "'"), errno);
            return r;
        }
        bool ok = true;
        int callIndex = 0;
        for (;;) {
            struct dirent* de = nullptr;
            int readErr = 0;
            if (!nextDirEntry(d, path, callIndex, de, readErr)) {
                if (readErr != 0) {
                    r.error = sysErr(lang, i18n::tr(lang, "Nao foi possivel ler a pasta '" + path + "'",
                                              "Could not read folder '" + path + "'"), readErr);
                    ok = false;
                }
                break;
            }
            if (std::strcmp(de->d_name, ".") == 0 || std::strcmp(de->d_name, "..") == 0) continue;
            FsResult child = removeRec(pathutil::join(path, de->d_name), depth + 1, lang);
            if (!child.ok) {
                r.error = child.error;
                ok = false;
                break;
            }
        }
        closedir(d);
        if (!ok) return r;
        if (rmdir(path.c_str()) != 0) {
            r.error = sysErr(lang, i18n::tr(lang, "Nao foi possivel apagar a pasta '" + path + "'",
                                      "Could not remove folder '" + path + "'"), errno);
            return r;
        }
        r.ok = true;
        return r;
    }
    if (unlink(path.c_str()) != 0) {
        r.error = sysErr(lang, i18n::tr(lang, "Nao foi possivel apagar '" + path + "'",
                                  "Could not remove '" + path + "'"), errno);
        return r;
    }
    r.ok = true;
    return r;
}

// Diz se o diretorio contem uma entrada com esse nome exato (diferencia maiusculas).
bool directoryHasExactName(const std::string& dir, const std::string& name) {
    DIR* d = opendir(dir.c_str());
    if (!d) return true;  // conservador: na duvida, trata como existente
    bool found = false;
    int callIndex = 0;
    for (;;) {
        struct dirent* de = nullptr;
        int readErr = 0;
        if (!nextDirEntry(d, dir, callIndex, de, readErr)) {
            if (readErr != 0) found = true;
            break;
        }
        if (name == de->d_name) {
            found = true;
            break;
        }
    }
    closedir(d);
    return found;
}

}  // namespace

namespace fsops_test {
void setReaddirErrorHook(ReaddirErrorHook hook) { g_readdirErrorHook = hook; }
void setMountIdentityHook(MountIdentityHook hook) { g_mountIdentityHook = hook; }
}  // namespace fsops_test

bool listDirectory(const std::string& path, std::vector<DirEntry>& out, std::string& error,
                   bool showHidden, Lang lang) {
    out.clear();
    DIR* d = opendir(path.c_str());
    if (!d) {
        error = sysErr(lang, i18n::tr(lang, "Nao foi possivel abrir a pasta '" + path + "'",
                                "Could not open folder '" + path + "'"), errno);
        return false;
    }
    int callIndex = 0;
    for (;;) {
        struct dirent* de = nullptr;
        int readErr = 0;
        if (!nextDirEntry(d, path, callIndex, de, readErr)) {
            if (readErr != 0) {
                error = sysErr(lang, i18n::tr(lang, "Nao foi possivel ler a pasta '" + path + "'",
                                        "Could not read folder '" + path + "'"), readErr);
                closedir(d);
                out.clear();
                return false;
            }
            break;
        }
        std::string name = de->d_name;
        if (name == "." || name == "..") continue;
        if (!showHidden && !name.empty() && name[0] == '.') continue;
        std::string full = pathutil::join(path, name);
        struct stat st;
        if (lstat(full.c_str(), &st) != 0) {
            // Arquivo removido entre a listagem e o lstat: simplesmente ignora.
            // Outros erros tambem sao ignorados para nao esconder o resto da pasta.
            continue;
        }
        DirEntry e;
        e.name = name;
        e.isDir = S_ISDIR(st.st_mode);
        e.isSymlink = S_ISLNK(st.st_mode);
        e.isRegular = S_ISREG(st.st_mode);
        e.isOther = !e.isDir && !e.isSymlink && !e.isRegular;
        e.size = static_cast<uint64_t>(st.st_size);
        e.mtime = st.st_mtime;
        e.mode = st.st_mode;
        out.push_back(std::move(e));
    }
    closedir(d);

    std::sort(out.begin(), out.end(), [](const DirEntry& a, const DirEntry& b) {
        if (a.isDir != b.isDir) return a.isDir;
        std::string la = lowerAscii(a.name);
        std::string lb = lowerAscii(b.name);
        if (la != lb) return la < lb;
        return a.name < b.name;
    });
    return true;
}

bool statEntry(const std::string& path, DirEntry& out, std::string& error, Lang lang) {
    struct stat st;
    if (lstat(path.c_str(), &st) != 0) {
        error = sysErr(lang, i18n::tr(lang, "Nao foi possivel acessar '" + path + "'",
                                "Could not access '" + path + "'"), errno);
        return false;
    }
    out = DirEntry();
    out.name = pathutil::base(path);
    out.isDir = S_ISDIR(st.st_mode);
    out.isSymlink = S_ISLNK(st.st_mode);
    out.isRegular = S_ISREG(st.st_mode);
    out.isOther = !out.isDir && !out.isSymlink && !out.isRegular;
    out.size = static_cast<uint64_t>(st.st_size);
    out.mtime = st.st_mtime;
    out.mode = st.st_mode;
    return true;
}

bool statVolume(const std::string& path, VolumeInfo& out, std::string& error, Lang lang) {
    struct statvfs sv;
    if (statvfs(path.c_str(), &sv) != 0) {
        error = sysErr(lang, i18n::tr(lang, "Nao foi possivel ler o espaco livre de '" + path + "'",
                                "Could not read free space of '" + path + "'"), errno);
        return false;
    }
    out.total = 0;
    out.freeTotal = 0;
    out.freeAvail = 0;
    out.ok = true;
    uint64_t frsize = (sv.f_frsize > 0) ? static_cast<uint64_t>(sv.f_frsize)
                                        : static_cast<uint64_t>(sv.f_bsize);
    out.total = static_cast<uint64_t>(sv.f_blocks) * frsize;
    out.freeTotal = static_cast<uint64_t>(sv.f_bfree) * frsize;
    out.freeAvail = static_cast<uint64_t>(sv.f_bavail) * frsize;
    return true;
}

uint64_t treeSize(const std::string& path, std::string& error, int maxDepth, Lang lang) {
    bool failed = false;
    uint64_t n = treeSizeRec(path, error, 0, maxDepth < 0 ? 64 : maxDepth, failed, lang);
    if (failed) return std::numeric_limits<uint64_t>::max();
    return n;
}

std::string fsTypeAt(const std::string& path) {
    std::ifstream in("/proc/self/mountinfo");
    std::string line;
    std::string bestMount;
    std::string bestType;
    std::string norm = pathutil::normalizeAbsolute(path, "/");
    while (std::getline(in, line)) {
        size_t sep = line.find(" - ");
        if (sep == std::string::npos) continue;
        std::string left = line.substr(0, sep);
        std::string right = line.substr(sep + 3);
        std::vector<std::string> lf;
        {
            std::istringstream ss(left);
            std::string tok;
            while (ss >> tok) lf.push_back(tok);
        }
        std::vector<std::string> rf;
        {
            std::istringstream ss(right);
            std::string tok;
            while (ss >> tok) rf.push_back(tok);
        }
        if (lf.size() < 5 || rf.empty()) continue;
        std::string mp = unescapeMount(lf[4]);
        if (!pathutil::isUnder(norm, mp)) continue;
        if (mp.size() > bestMount.size()) {
            bestMount = mp;
            bestType = rf[0];
        }
    }
    return bestType;
}

std::string mountIdentityAt(const std::string& path) {
    if (g_mountIdentityHook) return g_mountIdentityHook(path.c_str());
    std::ifstream in("/proc/self/mountinfo");
    std::string line;
    std::string bestMount;
    std::string bestId;
    std::string norm = pathutil::normalizeAbsolute(path, "/");
    while (std::getline(in, line)) {
        size_t sep = line.find(" - ");
        if (sep == std::string::npos) continue;
        std::string left = line.substr(0, sep);
        std::string right = line.substr(sep + 3);
        std::vector<std::string> lf;
        {
            std::istringstream ss(left);
            std::string tok;
            while (ss >> tok) lf.push_back(tok);
        }
        std::vector<std::string> rf;
        {
            std::istringstream ss(right);
            std::string tok;
            while (ss >> tok) rf.push_back(tok);
        }
        if (lf.size() < 5 || rf.size() < 2) continue;
        std::string mp = unescapeMount(lf[4]);
        if (!pathutil::isUnder(norm, mp)) continue;
        if (mp.size() > bestMount.size()) {
            bestMount = mp;
            // ID da montagem + origem + tipo: muda quando o cartao e desmontado,
            // remontado ou trocado.
            bestId = lf[0] + "|" + rf[1] + "|" + rf[0];
        }
    }
    return bestId;
}

bool validateName(const std::string& name, bool fatLike, std::string& error, Lang lang) {
    if (name.empty()) {
        error = i18n::tr(lang, "O nome nao pode ficar vazio.", "The name cannot be empty.");
        return false;
    }
    if (name.size() > 255) {
        error = i18n::tr(lang, "Nome longo demais (maximo de 255 bytes).",
                         "Name too long (maximum 255 bytes).");
        return false;
    }
    if (name == "." || name == "..") {
        error = i18n::tr(lang, "Nome reservado.", "Reserved name.");
        return false;
    }
    if (name.front() == ' ' || name.back() == ' ') {
        error = i18n::tr(lang, "O nome nao pode comecar ou terminar com espaco.",
                         "The name cannot start or end with a space.");
        return false;
    }
    for (unsigned char c : name) {
        if (c < 0x20 || c == 0x7F) {
            error = i18n::tr(lang, "O nome contem caractere de controle.",
                             "The name contains a control character.");
            return false;
        }
    }
    if (name.find('/') != std::string::npos) {
        error = i18n::tr(lang, "O nome nao pode conter '/'.", "The name cannot contain '/'.");
        return false;
    }
    if (fatLike) {
        static const std::string bad = "<>:\"/\\|?*";
        for (char c : name) {
            if (bad.find(c) != std::string::npos) {
                error = i18n::tr(lang,
                                 std::string("Caractere invalido para FAT/exFAT: '") + c + "'.",
                                 std::string("Invalid character for FAT/exFAT: '") + c + "'.");
                return false;
            }
        }
        if (name.back() == '.') {
            error = i18n::tr(lang, "Nome nao pode terminar com ponto no FAT/exFAT.",
                             "Name cannot end with a dot on FAT/exFAT.");
            return false;
        }
    }
    return true;
}

FsResult copyPath(const std::string& src, const std::string& dst, bool overwrite,
                  const OpCallbacks& cb, Lang lang) {
    FsResult res;
    std::string s = pathutil::normalizeAbsolute(src, "/");
    std::string d = pathutil::normalizeAbsolute(dst, "/");
    if (s == d) {
        res.error = i18n::tr(lang, "Origem e destino iguais.",
                             "Source and destination are the same.");
        return res;
    }
    if (destinationInsideSource(s, d)) {
        res.error = i18n::tr(lang, "O destino esta dentro da origem.",
                             "Destination is inside source.");
        return res;
    }
    std::string err;
    uint64_t total = treeSize(s, err, 64, lang);
    if (total == std::numeric_limits<uint64_t>::max()) {
        res.error = err.empty()
                        ? i18n::tr(lang, "Nao foi possivel calcular o tamanho da origem.",
                                   "Could not calculate source size.")
                        : err;
        return res;
    }
    VolumeInfo vol;
    if (!statVolume(pathutil::parent(d), vol, err, lang)) {
        res.error = err;
        return res;
    }
    if (total > vol.freeAvail) {
        res.error = i18n::tr(lang,
                             "Espaco insuficiente no destino: precisa " +
                                 pathutil::formatSize(total) + ", livre " +
                                 pathutil::formatSize(vol.freeAvail) + ".",
                             "Not enough space at destination: need " +
                                 pathutil::formatSize(total) + ", free " +
                                 pathutil::formatSize(vol.freeAvail) + ".");
        return res;
    }

    CopyState st;
    st.cb = &cb;
    st.lang = lang;
    st.total = total;
    st.srcMount = mountIdentityAt(s);
    st.dstMount = mountIdentityAt(pathutil::parent(d));
    if (checkInterrupted(st, s, d)) {
        res.cancelled = st.cancelled;
        res.error = st.error;
        return res;
    }
    bool ok = copyOne(s, d, overwrite, st, 0);
    if (ok && !st.createdDirs.empty()) {
        // Confere de novo depois da copia: se o cartao mudou durante a escrita,
        // o rename final em copyRegular ja checou; pastas sao validadas aqui.
        if (checkMounts(st, s, d)) ok = false;
    }
    if (ok && checkCancel(st)) ok = false;
    if (ok) {
        if (st.done < st.total) st.done = st.total;
        emitProgress(st, s);
        if (checkMounts(st, s, d) || checkCancel(st)) ok = false;
    }
    if (!ok) {
        if (!st.createdDirs.empty()) {
            if (mountIdentityChanged(pathutil::parent(d), st.dstMount)) {
                st.mountChanged = true;
                if (st.error.empty()) st.error = mountChangedError(lang);
            } else {
                removeRec(st.createdDirs.front(), 0, lang);
            }
        }
        res.cancelled = st.cancelled;
        res.error = st.error.empty() ? i18n::tr(lang, "Falha ao copiar.", "Copy failed.")
                                     : st.error;
        return res;
    }
    res.ok = true;
    return res;
}

FsResult movePath(const std::string& src, const std::string& dst, bool overwrite,
                  const OpCallbacks& cb, bool forceCopyFallback, Lang lang) {
    FsResult res;
    std::string s = pathutil::normalizeAbsolute(src, "/");
    std::string d = pathutil::normalizeAbsolute(dst, "/");
    if (s == d) {
        res.error = i18n::tr(lang, "Origem e destino iguais.",
                             "Source and destination are the same.");
        return res;
    }
    if (destinationInsideSource(s, d)) {
        res.error = i18n::tr(lang, "O destino esta dentro da origem.",
                             "Destination is inside source.");
        return res;
    }
    struct stat sst;
    if (lstat(s.c_str(), &sst) != 0) {
        res.error = sysErr(lang, i18n::tr(lang, "Nao foi possivel acessar '" + s + "'",
                                    "Could not access '" + s + "'"), errno);
        return res;
    }
    struct stat dstSt;
    bool dstExists = (lstat(d.c_str(), &dstSt) == 0);
    if (dstExists) {
        if (dstSt.st_dev == sst.st_dev && dstSt.st_ino == sst.st_ino) {
            res.error = i18n::tr(lang, "Destino ja existe.", "Destination already exists.");
            return res;
        }
        if (!overwrite) {
            res.error = i18n::tr(lang, "Destino ja existe: " + d,
                                 "Destination already exists: " + d);
            return res;
        }
        if (S_ISDIR(sst.st_mode) || S_ISDIR(dstSt.st_mode)) {
            res.error = i18n::tr(lang, "Nao e possivel substituir uma pasta automaticamente.",
                                 "A folder cannot be replaced automatically.");
            return res;
        }
    }

    std::string srcMount = mountIdentityAt(s);
    std::string dstMount = mountIdentityAt(pathutil::parent(d));
    auto mountChangedNow = [&]() {
        return mountIdentityChanged(s, srcMount) ||
               mountIdentityChanged(pathutil::parent(d), dstMount);
    };
    if (mountChangedNow()) {
        res.error = mountChangedError(lang);
        return res;
    }

    bool fallback = forceCopyFallback;
    if (!fallback) {
        if (rename(s.c_str(), d.c_str()) == 0) {
            if (cb.progress) cb.progress(1, 1, s);
            res.ok = true;
            return res;
        }
        if (errno == EXDEV) {
            fallback = true;
        } else {
            res.error = sysErr(lang, i18n::tr(lang, "Nao foi possivel mover '" + s + "' para '" + d + "'",
                                        "Could not move '" + s + "' to '" + d + "'"), errno);
            return res;
        }
    }
    if (fallback) {
        // Se o destino ja existe, ele fica guardado num temporario no mesmo
        // diretorio ate a copia e a remocao da origem terminarem. Cancelar,
        // SIGTERM ou falha de sync restauram o destino antigo em vez de apagar
        // o unico exemplar que sobrou.
        std::string backup;
        bool hasBackup = false;
        if (dstExists) {
            for (int attempt = 0; attempt < 100 && !hasBackup; ++attempt) {
                std::string cand = tempSibling(d, "old", attempt + 1);
                struct stat bst;
                if (lstat(cand.c_str(), &bst) == 0) continue;
                if (errno != ENOENT) {
                    res.error = sysErr(lang, i18n::tr(lang, "Nao foi possivel verificar o temporario do destino",
                                                "Could not check destination temporary"), errno);
                    return res;
                }
                if (mountChangedNow()) {
                    res.error = mountChangedError(lang);
                    return res;
                }
                if (rename(d.c_str(), cand.c_str()) == 0) {
                    backup = cand;
                    hasBackup = true;
                    break;
                }
                int e = errno;
                if (e == ENOENT) continue;
                res.error = sysErr(lang, i18n::tr(lang, "Nao foi possivel preservar o destino '" + d + "'",
                                            "Could not preserve destination '" + d + "'"), e);
                return res;
            }
            if (!hasBackup) {
                res.error = i18n::tr(lang, "Nao foi possivel criar um nome temporario para o destino.",
                                     "Could not create a temporary name for the destination.");
                return res;
            }
        }
        auto rollback = [&]() -> bool {
            if (mountIdentityChanged(pathutil::parent(d), dstMount)) return false;
            struct stat dstNow;
            if (lstat(d.c_str(), &dstNow) == 0) {
                if (!removeRec(d, 0, lang).ok) return false;
            } else if (errno != ENOENT) {
                return false;
            }
            if (hasBackup) {
                if (rename(backup.c_str(), d.c_str()) != 0) return false;
                hasBackup = false;
            }
            return true;
        };
        auto appendBackupNotice = [&]() {
            if (!hasBackup) return;
            res.error += i18n::tr(lang, " O destino anterior ficou guardado em '" + backup + "'.",
                                  " The previous destination is kept at '" + backup + "'.");
        };
        FsResult cp = copyPath(s, d, false, cb, lang);
        if (!cp.ok) {
            bool restored = rollback();
            res.cancelled = cp.cancelled;
            res.error = cp.error;
            if (!restored) appendBackupNotice();
            return res;
        }
        if (cb.cancelled && cb.cancelled()) {
            bool restored = rollback();
            if (!restored) {
                res.error = i18n::tr(lang,
                                     "Operacao cancelada, mas nao foi possivel restaurar o destino com seguranca.",
                                     "Operation cancelled, but destination could not be restored safely.");
                appendBackupNotice();
                return res;
            }
            res.cancelled = true;
            res.error = i18n::tr(lang, "Operacao cancelada.", "Operation cancelled.");
            return res;
        }
        if (mountChangedNow()) {
            bool restored = rollback();
            res.error = mountChangedError(lang);
            if (!restored) appendBackupNotice();
            return res;
        }
        // Antes de apagar a origem, forca a gravacao no cartao de destino.
        // Sem isso, uma queda de energia poderia perder o arquivo novo depois
        // que a origem ja tivesse sido removida.
        if (!syncFilesystemOf(pathutil::parent(d))) {
            int err = errno;
            bool restored = rollback();
            res.error = sysErr(lang, i18n::tr(lang,
                                        "Copia feita, mas nao foi possivel confirmar a gravacao no destino",
                                        "Copy done, but could not confirm destination write"), err);
            if (!restored) appendBackupNotice();
            return res;
        }
        FsResult rm = removePath(s, lang);
        if (!rm.ok) {
            bool restored = rollback();
            res.error = i18n::tr(lang,
                                 "Nao foi possivel remover a origem: " + rm.error,
                                 "Could not remove source: " + rm.error);
            if (!restored) appendBackupNotice();
            return res;
        }
        if (hasBackup) {
            if (mountIdentityChanged(pathutil::parent(d), dstMount)) {
                res.error = mountChangedError(lang);
                appendBackupNotice();
                return res;
            }
            FsResult br = removeRec(backup, 0, lang);
            if (!br.ok) {
                res.error = i18n::tr(lang,
                                     "Movido, mas nao foi possivel apagar o destino anterior: " + br.error,
                                     "Moved, but could not remove previous destination: " + br.error);
                return res;
            }
            hasBackup = false;
        }
        res.ok = true;
        return res;
    }
    res.ok = true;
    return res;
}

FsResult removePath(const std::string& path, Lang lang) {
    FsResult res;
    std::string p = pathutil::normalizeAbsolute(path, "/");
    if (p == "/") {
        res.error = i18n::tr(lang, "Recusado: nao e permitido apagar a raiz.",
                             "Refused: deleting the root is not allowed.");
        return res;
    }
    std::string checkError;
    if (!checkTreeDepth(p, 0, 64, checkError, lang)) {
        res.error = checkError;
        return res;
    }
    return removeRec(p, 0, lang);
}

FsResult renamePath(const std::string& src, const std::string& dst, Lang lang) {
    FsResult res;
    std::string s = pathutil::normalizeAbsolute(src, "/");
    std::string d = pathutil::normalizeAbsolute(dst, "/");
    if (s == d) {
        res.ok = true;
        return res;
    }
    struct stat sst;
    if (lstat(s.c_str(), &sst) != 0) {
        res.error = sysErr(lang, i18n::tr(lang, "Nao foi possivel acessar '" + s + "'",
                                    "Could not access '" + s + "'"), errno);
        return res;
    }
    struct stat dstSt;
    if (lstat(d.c_str(), &dstSt) == 0) {
        if (!(dstSt.st_dev == sst.st_dev && dstSt.st_ino == sst.st_ino)) {
            res.error = i18n::tr(lang, "Ja existe um item com esse nome.",
                                 "An item with that name already exists.");
            return res;
        }
        // Mesmo inode: pode ser um hardlink com outro nome (o rename viraria um
        // no-op silencioso) ou o mesmo arquivo num FS insensivel a caixa, onde
        // renomear so a caixa e valido. So recusa se os dois nomes existirem
        // de fato no diretorio.
        std::string sName = pathutil::base(s);
        std::string dName = pathutil::base(d);
        if (sName != dName &&
            directoryHasExactName(pathutil::parent(s), sName) &&
            directoryHasExactName(pathutil::parent(d), dName)) {
            res.error = i18n::tr(lang, "Ja existe um item com esse nome.",
                                 "An item with that name already exists.");
            return res;
        }
    }
    if (rename(s.c_str(), d.c_str()) != 0) {
        res.error = sysErr(lang, i18n::tr(lang, "Nao foi possivel renomear '" + s + "'",
                                    "Could not rename '" + s + "'"), errno);
        return res;
    }
    res.ok = true;
    return res;
}

FsResult createDirectory(const std::string& path, Lang lang) {
    FsResult res;
    std::string p = pathutil::normalizeAbsolute(path, "/");
    struct stat st;
    if (lstat(p.c_str(), &st) == 0) {
        res.error = i18n::tr(lang, "Ja existe um item com esse nome.",
                             "An item with that name already exists.");
        return res;
    }
    if (mkdir(p.c_str(), 0755) != 0) {
        res.error = sysErr(lang, i18n::tr(lang, "Nao foi possivel criar a pasta '" + p + "'",
                                    "Could not create folder '" + p + "'"), errno);
        return res;
    }
    res.ok = true;
    return res;
}

bool mountTableContains(const std::string& mountPoint) {
    std::string want = pathutil::normalizeAbsolute(mountPoint, "/");
    std::ifstream in("/proc/self/mountinfo");
    std::string line;
    while (std::getline(in, line)) {
        size_t sep = line.find(" - ");
        if (sep == std::string::npos) continue;
        std::string left = line.substr(0, sep);
        std::istringstream ss(left);
        std::string tok;
        std::vector<std::string> fields;
        while (ss >> tok) fields.push_back(tok);
        if (fields.size() < 5) continue;
        std::string mp = pathutil::normalizeAbsolute(unescapeMount(fields[4]), "/");
        if (mp == want) return true;
    }
    return false;
}
