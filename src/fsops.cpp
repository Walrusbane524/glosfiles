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

std::string sysErr(const std::string& what, int err) {
    return what + ": " + std::strerror(err);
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
    uint64_t total = 0;
    uint64_t done = 0;
    bool cancelled = false;
    std::string error;
    std::vector<std::string> createdDirs;
    int tempSeq = 0;
};

bool emitProgress(CopyState& st, const std::string& current) {
    if (st.cb && st.cb->progress) {
        st.cb->progress(st.done, st.total, current);
    }
    return true;
}

bool checkCancel(CopyState& st) {
    if (st.cb && st.cb->cancelled && st.cb->cancelled()) {
        st.cancelled = true;
        st.error = "Operacao cancelada.";
        return true;
    }
    return false;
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

const char* kTooDeepError = "Arvore de pastas profunda demais (mais de 64 niveis).";

fsops_test::ReaddirErrorHook g_readdirErrorHook = nullptr;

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
                     bool& failed) {
    if (failed) return 0;
    if (depth > maxDepth) {
        failed = true;
        error = kTooDeepError;
        return 0;
    }
    struct stat st;
    if (lstat(path.c_str(), &st) != 0) {
        failed = true;
        error = sysErr("Nao foi possivel ler '" + path + "'", errno);
        return 0;
    }
    if (S_ISREG(st.st_mode)) return static_cast<uint64_t>(st.st_size);
    if (S_ISLNK(st.st_mode)) return 0;
    if (!S_ISDIR(st.st_mode)) {
        failed = true;
        error = "Tipo de arquivo nao suportado: " + path;
        return 0;
    }
    DIR* d = opendir(path.c_str());
    if (!d) {
        failed = true;
        error = sysErr("Nao foi possivel abrir '" + path + "'", errno);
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
                error = sysErr("Nao foi possivel ler a pasta '" + path + "'", readErr);
            }
            break;
        }
        if (std::strcmp(de->d_name, ".") == 0 || std::strcmp(de->d_name, "..") == 0) continue;
        std::string child = pathutil::join(path, de->d_name);
        uint64_t n = treeSizeRec(child, error, depth + 1, maxDepth, failed);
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
    struct stat dstSt;
    if (lstat(dst.c_str(), &dstSt) == 0) {
        if (S_ISDIR(dstSt.st_mode)) {
            st.error = "Destino ja existe e e uma pasta: " + dst;
            return false;
        }
        if (!overwrite) {
            st.error = "Destino ja existe: " + dst;
            return false;
        }
    } else if (errno != ENOENT) {
        st.error = sysErr("Nao foi possivel verificar o destino '" + dst + "'", errno);
        return false;
    }

    int in = open(src.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (in < 0) {
        st.error = sysErr("Nao foi possivel abrir '" + src + "'", errno);
        return false;
    }
    struct stat fst;
    if (fstat(in, &fst) != 0 || !S_ISREG(fst.st_mode)) {
        st.error = "Origem nao e um arquivo regular: " + src;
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
        st.error = sysErr("Nao foi possivel criar temporario em '" + pathutil::parent(dst) + "'", openErrno);
        close(in);
        return false;
    }

    bool ok = true;
    char buf[65536];
    for (;;) {
        if (checkCancel(st)) {
            ok = false;
            break;
        }
        ssize_t n = read(in, buf, sizeof(buf));
        if (n < 0) {
            if (errno == EINTR) continue;
            st.error = sysErr("Erro ao ler '" + src + "'", errno);
            ok = false;
            break;
        }
        if (n == 0) break;
        if (!writeAll(out, buf, static_cast<size_t>(n))) {
            int e = errno;
            st.error = sysErr("Erro ao escrever em '" + dst + "'", e);
            ok = false;
            break;
        }
        st.done += static_cast<uint64_t>(n);
        emitProgress(st, src);
    }
    close(in);

    if (ok) {
        if (fsync(out) != 0) {
            st.error = sysErr("Erro ao gravar '" + dst + "'", errno);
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
        st.error = sysErr("Erro ao finalizar '" + dst + "'", errno);
        ok = false;
    }
    if (ok) {
        if (rename(tmp.c_str(), dst.c_str()) != 0) {
            st.error = sysErr("Nao foi possivel gravar '" + dst + "'", errno);
            ok = false;
        }
    }
    if (!ok) {
        unlink(tmp.c_str());
    }
    return ok;
}

bool copySymlink(const std::string& src, const std::string& dst, const struct stat& sst,
                 bool overwrite, CopyState& st) {
    struct stat dstSt;
    if (lstat(dst.c_str(), &dstSt) == 0) {
        if (S_ISDIR(dstSt.st_mode)) {
            st.error = "Destino ja existe e e uma pasta: " + dst;
            return false;
        }
        if (!overwrite) {
            st.error = "Destino ja existe: " + dst;
            return false;
        }
    }
    size_t cap = (sst.st_size > 0) ? static_cast<size_t>(sst.st_size) + 2 : 256;
    for (int tries = 0; tries < 5; ++tries) {
        std::vector<char> buf(cap);
        ssize_t n = readlink(src.c_str(), buf.data(), buf.size());
        if (n < 0) {
            st.error = sysErr("Nao foi possivel ler o link '" + src + "'", errno);
            return false;
        }
        if (static_cast<size_t>(n) < buf.size()) {
            std::string target(buf.data(), static_cast<size_t>(n));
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
                st.error = sysErr("Nao foi possivel criar o link em '" + dst + "'", linkErrno);
                return false;
            }
            if (rename(tmp.c_str(), dst.c_str()) != 0) {
                st.error = sysErr("Nao foi possivel gravar o link '" + dst + "'", errno);
                unlink(tmp.c_str());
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
    st.error = "Link simbolico grande demais: " + src;
    return false;
}

bool copyOne(const std::string& src, const std::string& dst, bool overwrite, CopyState& st,
             int depth) {
    if (checkCancel(st)) return false;
    if (depth > 64) {
        st.error = "Arvore de pastas profunda demais (mais de 64 niveis).";
        return false;
    }
    struct stat sst;
    if (lstat(src.c_str(), &sst) != 0) {
        st.error = sysErr("Nao foi possivel ler '" + src + "'", errno);
        return false;
    }
    if (S_ISREG(sst.st_mode)) {
        return copyRegular(src, dst, sst, overwrite, st);
    }
    if (S_ISLNK(sst.st_mode)) {
        return copySymlink(src, dst, sst, overwrite, st);
    }
    if (!S_ISDIR(sst.st_mode)) {
        st.error = "Tipo de arquivo nao suportado: " + src;
        return false;
    }

    // Diretorio: nunca sobrescreve o que ja existe.
    struct stat dstSt;
    if (lstat(dst.c_str(), &dstSt) == 0) {
        st.error = "Destino ja existe: " + dst;
        return false;
    } else if (errno != ENOENT) {
        st.error = sysErr("Nao foi possivel verificar o destino '" + dst + "'", errno);
        return false;
    }
    mode_t finalMode = sst.st_mode & 07777;
    if (mkdir(dst.c_str(), finalMode | S_IRWXU) != 0) {
        st.error = sysErr("Nao foi possivel criar a pasta '" + dst + "'", errno);
        return false;
    }
    st.createdDirs.push_back(dst);
    emitProgress(st, src);

    DIR* d = opendir(src.c_str());
    if (!d) {
        st.error = sysErr("Nao foi possivel abrir '" + src + "'", errno);
        return false;
    }
    bool ok = true;
    int callIndex = 0;
    for (;;) {
        struct dirent* de = nullptr;
        int readErr = 0;
        if (!nextDirEntry(d, src, callIndex, de, readErr)) {
            if (readErr != 0) {
                st.error = sysErr("Nao foi possivel ler a pasta '" + src + "'", readErr);
                ok = false;
            }
            break;
        }
        if (std::strcmp(de->d_name, ".") == 0 || std::strcmp(de->d_name, "..") == 0) continue;
        if (checkCancel(st)) {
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
bool checkTreeDepth(const std::string& path, int depth, int maxDepth, std::string& error) {
    if (depth > maxDepth) {
        error = kTooDeepError;
        return false;
    }
    struct stat st;
    if (lstat(path.c_str(), &st) != 0) {
        error = sysErr("Nao foi possivel acessar '" + path + "'", errno);
        return false;
    }
    if (!S_ISDIR(st.st_mode)) return true;
    DIR* d = opendir(path.c_str());
    if (!d) {
        error = sysErr("Nao foi possivel abrir '" + path + "'", errno);
        return false;
    }
    bool ok = true;
    int callIndex = 0;
    for (;;) {
        struct dirent* de = nullptr;
        int readErr = 0;
        if (!nextDirEntry(d, path, callIndex, de, readErr)) {
            if (readErr != 0) {
                error = sysErr("Nao foi possivel ler a pasta '" + path + "'", readErr);
                ok = false;
            }
            break;
        }
        if (std::strcmp(de->d_name, ".") == 0 || std::strcmp(de->d_name, "..") == 0) continue;
        if (!checkTreeDepth(pathutil::join(path, de->d_name), depth + 1, maxDepth, error)) {
            ok = false;
            break;
        }
    }
    closedir(d);
    return ok;
}

FsResult removeRec(const std::string& path, int depth) {
    FsResult r;
    if (depth > 64) {
        r.error = kTooDeepError;
        return r;
    }
    struct stat st;
    if (lstat(path.c_str(), &st) != 0) {
        r.error = sysErr("Nao foi possivel acessar '" + path + "'", errno);
        return r;
    }
    if (S_ISDIR(st.st_mode)) {
        DIR* d = opendir(path.c_str());
        if (!d) {
            r.error = sysErr("Nao foi possivel abrir '" + path + "'", errno);
            return r;
        }
        bool ok = true;
        int callIndex = 0;
        for (;;) {
            struct dirent* de = nullptr;
            int readErr = 0;
            if (!nextDirEntry(d, path, callIndex, de, readErr)) {
                if (readErr != 0) {
                    r.error = sysErr("Nao foi possivel ler a pasta '" + path + "'", readErr);
                    ok = false;
                }
                break;
            }
            if (std::strcmp(de->d_name, ".") == 0 || std::strcmp(de->d_name, "..") == 0) continue;
            FsResult child = removeRec(pathutil::join(path, de->d_name), depth + 1);
            if (!child.ok) {
                r.error = child.error;
                ok = false;
                break;
            }
        }
        closedir(d);
        if (!ok) return r;
        if (rmdir(path.c_str()) != 0) {
            r.error = sysErr("Nao foi possivel apagar a pasta '" + path + "'", errno);
            return r;
        }
        r.ok = true;
        return r;
    }
    if (unlink(path.c_str()) != 0) {
        r.error = sysErr("Nao foi possivel apagar '" + path + "'", errno);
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
}  // namespace fsops_test

bool listDirectory(const std::string& path, std::vector<DirEntry>& out, std::string& error,
                   bool showHidden) {
    out.clear();
    DIR* d = opendir(path.c_str());
    if (!d) {
        error = sysErr("Nao foi possivel abrir a pasta '" + path + "'", errno);
        return false;
    }
    int callIndex = 0;
    for (;;) {
        struct dirent* de = nullptr;
        int readErr = 0;
        if (!nextDirEntry(d, path, callIndex, de, readErr)) {
            if (readErr != 0) {
                error = sysErr("Nao foi possivel ler a pasta '" + path + "'", readErr);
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

bool statEntry(const std::string& path, DirEntry& out, std::string& error) {
    struct stat st;
    if (lstat(path.c_str(), &st) != 0) {
        error = sysErr("Nao foi possivel acessar '" + path + "'", errno);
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

bool statVolume(const std::string& path, VolumeInfo& out, std::string& error) {
    struct statvfs sv;
    if (statvfs(path.c_str(), &sv) != 0) {
        error = sysErr("Nao foi possivel ler o espaco livre de '" + path + "'", errno);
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

uint64_t treeSize(const std::string& path, std::string& error, int maxDepth) {
    bool failed = false;
    uint64_t n = treeSizeRec(path, error, 0, maxDepth < 0 ? 64 : maxDepth, failed);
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

bool validateName(const std::string& name, bool fatLike, std::string& error) {
    if (name.empty()) {
        error = "O nome nao pode ficar vazio.";
        return false;
    }
    if (name.size() > 255) {
        error = "Nome longo demais (maximo de 255 bytes).";
        return false;
    }
    if (name == "." || name == "..") {
        error = "Nome reservado.";
        return false;
    }
    if (name.front() == ' ' || name.back() == ' ') {
        error = "O nome nao pode comecar ou terminar com espaco.";
        return false;
    }
    for (unsigned char c : name) {
        if (c < 0x20 || c == 0x7F) {
            error = "O nome contem caractere de controle.";
            return false;
        }
    }
    if (name.find('/') != std::string::npos) {
        error = "O nome nao pode conter '/'.";
        return false;
    }
    if (fatLike) {
        static const std::string bad = "<>:\"/\\|?*";
        for (char c : name) {
            if (bad.find(c) != std::string::npos) {
                error = std::string("Caractere invalido para FAT/exFAT: '") + c + "'.";
                return false;
            }
        }
        if (name.back() == '.') {
            error = "Nome nao pode terminar com ponto no FAT/exFAT.";
            return false;
        }
    }
    return true;
}

FsResult copyPath(const std::string& src, const std::string& dst, bool overwrite,
                  const OpCallbacks& cb) {
    FsResult res;
    std::string s = pathutil::normalizeAbsolute(src, "/");
    std::string d = pathutil::normalizeAbsolute(dst, "/");
    if (s == d) {
        res.error = "Origem e destino iguais.";
        return res;
    }
    if (destinationInsideSource(s, d)) {
        res.error = "O destino esta dentro da origem.";
        return res;
    }
    std::string err;
    uint64_t total = treeSize(s, err);
    if (total == std::numeric_limits<uint64_t>::max()) {
        res.error = err.empty() ? "Nao foi possivel calcular o tamanho da origem." : err;
        return res;
    }
    VolumeInfo vol;
    if (!statVolume(pathutil::parent(d), vol, err)) {
        res.error = err;
        return res;
    }
    if (total > vol.freeAvail) {
        res.error = "Espaco insuficiente no destino: precisa " + pathutil::formatSize(total) +
                    ", livre " + pathutil::formatSize(vol.freeAvail) + ".";
        return res;
    }

    CopyState st;
    st.cb = &cb;
    st.total = total;
    if (checkCancel(st)) {
        res.cancelled = true;
        res.error = st.error;
        return res;
    }
    bool ok = copyOne(s, d, overwrite, st, 0);
    if (!ok) {
        if (!st.createdDirs.empty()) {
            removeRec(st.createdDirs.front(), 0);
        }
        res.cancelled = st.cancelled;
        res.error = st.error.empty() ? "Falha ao copiar." : st.error;
        return res;
    }
    if (st.done < st.total) st.done = st.total;
    emitProgress(st, s);
    res.ok = true;
    return res;
}

FsResult movePath(const std::string& src, const std::string& dst, bool overwrite,
                  const OpCallbacks& cb, bool forceCopyFallback) {
    FsResult res;
    std::string s = pathutil::normalizeAbsolute(src, "/");
    std::string d = pathutil::normalizeAbsolute(dst, "/");
    if (s == d) {
        res.error = "Origem e destino iguais.";
        return res;
    }
    if (destinationInsideSource(s, d)) {
        res.error = "O destino esta dentro da origem.";
        return res;
    }
    struct stat sst;
    if (lstat(s.c_str(), &sst) != 0) {
        res.error = sysErr("Nao foi possivel acessar '" + s + "'", errno);
        return res;
    }
    struct stat dstSt;
    bool dstExists = (lstat(d.c_str(), &dstSt) == 0);
    if (dstExists) {
        if (dstSt.st_dev == sst.st_dev && dstSt.st_ino == sst.st_ino) {
            res.error = "Destino ja existe.";
            return res;
        }
        if (!overwrite) {
            res.error = "Destino ja existe: " + d;
            return res;
        }
        if (S_ISDIR(sst.st_mode) || S_ISDIR(dstSt.st_mode)) {
            res.error = "Nao e possivel substituir uma pasta automaticamente.";
            return res;
        }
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
            res.error = sysErr("Nao foi possivel mover '" + s + "' para '" + d + "'", errno);
            return res;
        }
    }
    if (fallback) {
        FsResult cp = copyPath(s, d, overwrite, cb);
        if (!cp.ok) {
            res.cancelled = cp.cancelled;
            res.error = cp.error;
            return res;
        }
        if (cb.cancelled && cb.cancelled()) {
            removeRec(d, 0);
            res.cancelled = true;
            res.error = "Operacao cancelada.";
            return res;
        }
        // Antes de apagar a origem, forca a gravacao no cartao de destino.
        // Sem isso, uma queda de energia poderia perder o arquivo novo depois
        // que a origem ja tivesse sido removida.
        if (!syncFilesystemOf(pathutil::parent(d))) {
            int err = errno;
            removeRec(d, 0);
            res.error = sysErr("Copia feita, mas nao foi possivel confirmar a gravacao no destino", err);
            return res;
        }
        FsResult rm = removePath(s);
        if (!rm.ok) {
            res.error = "Copia concluida, mas nao foi possivel remover a origem: " + rm.error;
            return res;
        }
        res.ok = true;
        return res;
    }
    res.ok = true;
    return res;
}

FsResult removePath(const std::string& path) {
    FsResult res;
    std::string p = pathutil::normalizeAbsolute(path, "/");
    if (p == "/") {
        res.error = "Recusado: nao e permitido apagar a raiz.";
        return res;
    }
    std::string checkError;
    if (!checkTreeDepth(p, 0, 64, checkError)) {
        res.error = checkError;
        return res;
    }
    return removeRec(p, 0);
}

FsResult renamePath(const std::string& src, const std::string& dst) {
    FsResult res;
    std::string s = pathutil::normalizeAbsolute(src, "/");
    std::string d = pathutil::normalizeAbsolute(dst, "/");
    if (s == d) {
        res.ok = true;
        return res;
    }
    struct stat sst;
    if (lstat(s.c_str(), &sst) != 0) {
        res.error = sysErr("Nao foi possivel acessar '" + s + "'", errno);
        return res;
    }
    struct stat dstSt;
    if (lstat(d.c_str(), &dstSt) == 0) {
        if (!(dstSt.st_dev == sst.st_dev && dstSt.st_ino == sst.st_ino)) {
            res.error = "Ja existe um item com esse nome.";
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
            res.error = "Ja existe um item com esse nome.";
            return res;
        }
    }
    if (rename(s.c_str(), d.c_str()) != 0) {
        res.error = sysErr("Nao foi possivel renomear '" + s + "'", errno);
        return res;
    }
    res.ok = true;
    return res;
}

FsResult createDirectory(const std::string& path) {
    FsResult res;
    std::string p = pathutil::normalizeAbsolute(path, "/");
    struct stat st;
    if (lstat(p.c_str(), &st) == 0) {
        res.error = "Ja existe um item com esse nome.";
        return res;
    }
    if (mkdir(p.c_str(), 0755) != 0) {
        res.error = sysErr("Nao foi possivel criar a pasta '" + p + "'", errno);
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
