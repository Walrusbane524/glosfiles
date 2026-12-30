// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 Guilherme de Menezes Furtado

#include "zipops.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <limits>
#include <map>
#include <set>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

#include "pathutil.hpp"

namespace {

constexpr size_t kMaxZipEntries = 100000;
constexpr uint64_t kMaxZip32 = 0xFFFFFFFEULL;
constexpr size_t kMaxNameBytes = 255;
constexpr size_t kMaxPathBytes = 4096;
constexpr size_t kDeflateMaxInput = 8 * 1024 * 1024;

zipops_test::MountHook g_zipMountHook = nullptr;

std::string zipMount(const std::string& path) {
    if (g_zipMountHook) return g_zipMountHook(path.c_str());
    return mountIdentityAt(path);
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
        case ELOOP:
            msg = i18n::tr(lang, "Muitos links simbolicos", "Too many symbolic links");
            break;
        case ENOTDIR:
            msg = i18n::tr(lang, "Nao e uma pasta", "Not a directory");
            break;
        case EISDIR:
            msg = i18n::tr(lang, "E uma pasta", "Is a directory");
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

uint16_t rd16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t rd32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

void wr16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
}

void wr32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
}

bool writeAllFd(int fd, const uint8_t* data, size_t len) {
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

bool preadFull(int fd, uint8_t* data, size_t len, uint64_t offset) {
    size_t off = 0;
    while (off < len) {
        ssize_t n = pread(fd, data + off, len - off, static_cast<off_t>(offset + off));
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) {
            errno = EIO;
            return false;
        }
        off += static_cast<size_t>(n);
    }
    return true;
}

bool pwriteFull(int fd, const uint8_t* data, size_t len, uint64_t offset) {
    size_t off = 0;
    while (off < len) {
        ssize_t n = pwrite(fd, data + off, len - off, static_cast<off_t>(offset + off));
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) {
            errno = ENOSPC;
            return false;
        }
        off += static_cast<size_t>(n);
    }
    return true;
}

uint32_t crc32Update(uint32_t crc, const uint8_t* data, size_t len) {
    static const std::array<uint32_t, 256> table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            t[i] = c;
        }
        return t;
    }();
    crc = ~crc;
    for (size_t i = 0; i < len; ++i) crc = table[(crc ^ data[i]) & 0xFFu] ^ (crc >> 8);
    return ~crc;
}

std::string tempSibling(const std::string& dst, const char* tag, int seq) {
    return pathutil::join(pathutil::parent(dst), std::string(".glosfiles-") + tag + "-" +
                          std::to_string(static_cast<long long>(getpid())) + "-" +
                          std::to_string(seq));
}

bool openZipFile(const std::string& zipPath, int& fd, uint64_t& size, std::string& error,
                 Lang lang) {
    fd = open(zipPath.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) {
        error = sysErr(lang, i18n::tr(lang, "Nao foi possivel abrir '" + zipPath + "'",
                                     "Could not open '" + zipPath + "'"),
                       errno);
        return false;
    }
    struct stat st;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
        error = i18n::tr(lang, "ZIP nao e um arquivo regular: " + zipPath,
                         "ZIP is not a regular file: " + zipPath);
        close(fd);
        fd = -1;
        return false;
    }
    size = static_cast<uint64_t>(st.st_size);
    return true;
}

bool validateZipRawName(const std::string& raw, bool& isDir, std::string& norm,
                        std::string& error, Lang lang) {
    if (raw.empty() || raw.size() > kMaxPathBytes) {
        error = i18n::tr(lang, "Nome de entrada do ZIP invalido.", "Invalid ZIP entry name.");
        return false;
    }
    if (raw.front() == '/') {
        error = i18n::tr(lang, "ZIP com caminho absoluto nao e permitido: " + raw,
                         "ZIP with an absolute path is not allowed: " + raw);
        return false;
    }
    if (raw.find('\\') != std::string::npos) {
        error = i18n::tr(lang, "ZIP com barra invertida no nome nao e permitido: " + raw,
                         "ZIP with a backslash in the name is not allowed: " + raw);
        return false;
    }
    isDir = raw.back() == '/';
    std::string s = isDir ? raw.substr(0, raw.size() - 1) : raw;
    if (s.empty()) {
        error = i18n::tr(lang, "Nome de entrada do ZIP invalido.", "Invalid ZIP entry name.");
        return false;
    }
    size_t pos = 0;
    while (pos <= s.size()) {
        size_t slash = s.find('/', pos);
        size_t end = slash == std::string::npos ? s.size() : slash;
        std::string part = s.substr(pos, end - pos);
        if (part.empty() || part == "." || part == "..") {
            error = i18n::tr(lang, "Caminho inseguro no ZIP: " + raw,
                             "Unsafe path in ZIP: " + raw);
            return false;
        }
        if (part.size() > kMaxNameBytes) {
            error = i18n::tr(lang, "Nome longo demais no ZIP: " + part,
                             "Name too long in ZIP: " + part);
            return false;
        }
        if (part.find(':') != std::string::npos) {
            error = i18n::tr(lang, "Nome invalido no ZIP: " + raw,
                             "Invalid name in ZIP: " + raw);
            return false;
        }
        for (unsigned char c : part) {
            if (c < 0x20 || c == 0x7F) {
                error = i18n::tr(lang, "Nome com caractere de controle no ZIP.",
                                 "Name with a control character in ZIP.");
                return false;
            }
        }
        if (slash == std::string::npos) break;
        pos = slash + 1;
    }
    norm = s;
    return true;
}

bool parseCentral(int fd, uint64_t fileSize, std::vector<ZipEntry>& out, std::string& error,
                  Lang lang) {
    out.clear();
    if (fileSize < 22) {
        error = i18n::tr(lang, "ZIP invalido ou pequeno demais.", "Invalid ZIP or too small.");
        return false;
    }
    uint64_t tailLen = std::min<uint64_t>(fileSize, 22 + 0xFFFF);
    std::vector<uint8_t> tail(static_cast<size_t>(tailLen));
    if (!preadFull(fd, tail.data(), tail.size(), fileSize - tailLen)) {
        error = sysErr(lang, i18n::tr(lang, "Nao foi possivel ler o ZIP", "Could not read ZIP"),
                       errno);
        return false;
    }
    int64_t eocdRel = -1;
    for (int64_t i = static_cast<int64_t>(tail.size()) - 22; i >= 0; --i) {
        if (rd32(tail.data() + i) == 0x06054b50u) {
            uint16_t commentLen = rd16(tail.data() + i + 20);
            if (static_cast<uint64_t>(i) + 22 + commentLen == tail.size()) {
                eocdRel = i;
                break;
            }
        }
    }
    if (eocdRel < 0) {
        error = i18n::tr(lang, "ZIP invalido: registro final nao encontrado.",
                         "Invalid ZIP: end record not found.");
        return false;
    }
    uint64_t eocdOff = fileSize - tailLen + static_cast<uint64_t>(eocdRel);
    const uint8_t* e = tail.data() + eocdRel;
    uint16_t disk = rd16(e + 4);
    uint16_t cdDisk = rd16(e + 6);
    uint16_t nDisk = rd16(e + 8);
    uint16_t count = rd16(e + 10);
    uint32_t cdSize = rd32(e + 12);
    uint32_t cdOffset = rd32(e + 16);
    if (disk != 0 || cdDisk != 0 || nDisk != count) {
        error = i18n::tr(lang, "ZIP multipartes nao e suportado.",
                         "Multi-part ZIP is not supported.");
        return false;
    }
    if (count == 0xFFFF || cdSize == 0xFFFFFFFFu || cdOffset == 0xFFFFFFFFu) {
        error = i18n::tr(lang, "ZIP64 nao e suportado (limite de 4 GB / 65535 entradas).",
                         "ZIP64 is not supported (4 GB / 65535 entries limit).");
        return false;
    }
    if (count > kMaxZipEntries) {
        error = i18n::tr(lang, "ZIP com entradas demais.", "ZIP has too many entries.");
        return false;
    }
    if (static_cast<uint64_t>(cdOffset) + cdSize > eocdOff ||
        static_cast<uint64_t>(cdOffset) + cdSize > fileSize) {
        error = i18n::tr(lang, "ZIP invalido: diretorio central fora do arquivo.",
                         "Invalid ZIP: central directory outside the file.");
        return false;
    }
    uint64_t p = cdOffset;
    uint64_t cdEnd = static_cast<uint64_t>(cdOffset) + cdSize;
    for (uint32_t idx = 0; idx < count; ++idx) {
        if (p + 46 > cdEnd) {
            error = i18n::tr(lang, "ZIP invalido: diretorio central truncado.",
                             "Invalid ZIP: truncated central directory.");
            return false;
        }
        uint8_t c[46];
        if (!preadFull(fd, c, sizeof(c), p)) {
            error = sysErr(lang, i18n::tr(lang, "Nao foi possivel ler o ZIP", "Could not read ZIP"),
                           errno);
            return false;
        }
        if (rd32(c) != 0x02014b50u) {
            error = i18n::tr(lang, "ZIP invalido: entrada central invalida.",
                             "Invalid ZIP: bad central entry.");
            return false;
        }
        uint16_t madeBy = rd16(c + 4);
        uint16_t flags = rd16(c + 8);
        uint16_t method = rd16(c + 10);
        uint32_t crc = rd32(c + 16);
        uint32_t csize = rd32(c + 20);
        uint32_t usize = rd32(c + 24);
        uint16_t nlen = rd16(c + 28);
        uint16_t elen = rd16(c + 30);
        uint16_t clen = rd16(c + 32);
        uint16_t diskStart = rd16(c + 34);
        uint32_t eattr = rd32(c + 38);
        uint32_t loff = rd32(c + 42);
        (void)madeBy;
        if (diskStart != 0) {
            error = i18n::tr(lang, "ZIP multipartes nao e suportado.",
                             "Multi-part ZIP is not supported.");
            return false;
        }
        if (flags & 1u) {
            error = i18n::tr(lang, "ZIP protegido por senha nao e suportado.",
                             "Password-protected ZIP is not supported.");
            return false;
        }
        if (method != 0 && method != 8) {
            error = i18n::tr(lang, "Metodo de compressao do ZIP nao suportado.",
                             "Unsupported ZIP compression method.");
            return false;
        }
        if (csize == 0xFFFFFFFFu || usize == 0xFFFFFFFFu || loff == 0xFFFFFFFFu) {
            error = i18n::tr(lang, "ZIP64 nao e suportado (limite de 4 GB / 65535 entradas).",
                             "ZIP64 is not supported (4 GB / 65535 entries limit).");
            return false;
        }
        uint64_t next = p + 46 + nlen + elen + clen;
        if (next > cdEnd) {
            error = i18n::tr(lang, "ZIP invalido: diretorio central truncado.",
                             "Invalid ZIP: truncated central directory.");
            return false;
        }
        std::vector<uint8_t> nameBuf(nlen);
        std::vector<uint8_t> extra(elen);
        if ((nlen && !preadFull(fd, nameBuf.data(), nlen, p + 46)) ||
            (elen && !preadFull(fd, extra.data(), elen, p + 46 + nlen))) {
            error = sysErr(lang, i18n::tr(lang, "Nao foi possivel ler o ZIP", "Could not read ZIP"),
                           errno);
            return false;
        }
        for (size_t x = 0; x + 4 <= extra.size();) {
            uint16_t id = rd16(extra.data() + x);
            uint16_t sz = rd16(extra.data() + x + 2);
            if (x + 4 + sz > extra.size()) break;
            if (id == 0x0001u) {
                error = i18n::tr(lang, "ZIP64 nao e suportado (limite de 4 GB / 65535 entradas).",
                                 "ZIP64 is not supported (4 GB / 65535 entries limit).");
                return false;
            }
            x += 4 + sz;
        }
        ZipEntry ze;
        ze.rawName.assign(reinterpret_cast<const char*>(nameBuf.data()), nameBuf.size());
        ze.isDir = false;
        if (!validateZipRawName(ze.rawName, ze.isDir, ze.name, error, lang)) return false;
        uint32_t unixMode = (eattr >> 16) & 0xFFFFu;
        uint32_t fmt = unixMode & 0170000u;
        if (fmt == 0120000u) ze.isSymlink = true;
        if (fmt == 0040000u) ze.isDir = true;
        if (ze.isDir && usize != 0) {
            error = i18n::tr(lang, "ZIP invalido: pasta com conteudo.",
                             "Invalid ZIP: folder entry with data.");
            return false;
        }
        if (ze.isDir && csize > 64) {
            error = i18n::tr(lang, "ZIP invalido: pasta com dados demais.",
                             "Invalid ZIP: folder entry with too much data.");
            return false;
        }
        ze.method = method;
        ze.crc32 = crc;
        ze.compressedSize = csize;
        ze.uncompressedSize = usize;
        ze.externalAttr = eattr;
        ze.localHeaderOffset = loff;
        if (ze.localHeaderOffset + 30 > fileSize) {
            error = i18n::tr(lang, "ZIP invalido: cabecalho local fora do arquivo.",
                             "Invalid ZIP: local header outside the file.");
            return false;
        }
        out.push_back(std::move(ze));
        p = next;
    }
    if (p != cdEnd) {
        error = i18n::tr(lang, "ZIP invalido: tamanho do diretorio central difere.",
                         "Invalid ZIP: central directory size mismatch.");
        return false;
    }

    std::map<std::string, bool> seen;
    std::set<std::string> needDir;
    for (const auto& ze : out) {
        std::string lname = lowerAscii(ze.name);
        if (seen.count(lname)) {
            error = i18n::tr(lang, "ZIP com caminho duplicado: " + ze.name,
                             "ZIP with duplicate path: " + ze.name);
            return false;
        }
        seen[lname] = ze.isDir;
        size_t slash = ze.name.find('/');
        while (slash != std::string::npos) {
            needDir.insert(lowerAscii(ze.name.substr(0, slash)));
            slash = ze.name.find('/', slash + 1);
        }
    }
    for (const auto& ze : out) {
        std::string lname = lowerAscii(ze.name);
        if (!ze.isDir && needDir.count(lname)) {
            error = i18n::tr(lang, "ZIP com arquivo e pasta no mesmo caminho: " + ze.name,
                             "ZIP with file and folder at the same path: " + ze.name);
            return false;
        }
        size_t slash = ze.name.find('/');
        while (slash != std::string::npos) {
            std::string anc = lowerAscii(ze.name.substr(0, slash));
            auto it = seen.find(anc);
            if (it != seen.end() && !it->second) {
                error = i18n::tr(lang, "ZIP com arquivo e pasta no mesmo caminho: " + ze.name,
                                 "ZIP with file and folder at the same path: " + ze.name);
                return false;
            }
            slash = ze.name.find('/', slash + 1);
        }
    }
    return true;
}

// ---------------------------------------------------------------- Deflate

struct BitReader {
    int fd = -1;
    uint64_t remaining = 0;
    uint64_t offset = 0;
    uint8_t buf[65536];
    size_t pos = 0;
    size_t len = 0;
    uint64_t bitbuf = 0;
    int bitcnt = 0;
    bool ioError = false;

    bool nextByte(uint8_t& out) {
        if (pos == len) {
            if (remaining == 0) return false;
            size_t want = static_cast<size_t>(std::min<uint64_t>(sizeof(buf), remaining));
            ssize_t n = pread(fd, buf, want, static_cast<off_t>(offset));
            if (n < 0) {
                if (errno == EINTR) return nextByte(out);
                ioError = true;
                return false;
            }
            if (n <= 0) {
                ioError = true;
                return false;
            }
            len = static_cast<size_t>(n);
            pos = 0;
            offset += static_cast<uint64_t>(n);
            remaining -= static_cast<uint64_t>(n);
        }
        out = buf[pos++];
        return true;
    }

    bool ensureBits(int n) {
        while (bitcnt < n) {
            uint8_t b = 0;
            if (!nextByte(b)) return false;
            bitbuf |= static_cast<uint64_t>(b) << bitcnt;
            bitcnt += 8;
        }
        return true;
    }

    bool readBits(int n, uint32_t& out) {
        if (n == 0) {
            out = 0;
            return true;
        }
        if (!ensureBits(n)) return false;
        out = static_cast<uint32_t>(bitbuf & ((1ULL << n) - 1ULL));
        bitbuf >>= n;
        bitcnt -= n;
        return true;
    }

    int peekBits(int n) {
        while (bitcnt < n) {
            uint8_t b = 0;
            if (!nextByte(b)) break;
            bitbuf |= static_cast<uint64_t>(b) << bitcnt;
            bitcnt += 8;
        }
        if (n <= 0) return 0;
        if (n > 31) n = 31;
        return static_cast<int>(bitbuf & ((1ULL << n) - 1ULL));
    }

    void dropBits(int n) {
        bitbuf >>= n;
        bitcnt -= n;
    }

    void alignByte() {
        int drop = bitcnt % 8;
        if (drop > 0) {
            bitbuf >>= drop;
            bitcnt -= drop;
        }
    }
};

struct HuffTable {
    int maxbits = 0;
    std::vector<uint16_t> table;
};

bool buildHuff(const std::vector<uint8_t>& lens, int maxAllowed, HuffTable& t,
               std::string& error, Lang lang) {
    int counts[16] = {0};
    int maxb = 0;
    for (uint8_t len : lens) {
        if (len > maxAllowed || len > 15) {
            error = i18n::tr(lang, "ZIP corrompido: codigo Huffman invalido.",
                             "Corrupted ZIP: invalid Huffman code.");
            return false;
        }
        if (len > 0) {
            counts[len]++;
            if (len > maxb) maxb = len;
        }
    }
    t.maxbits = maxb;
    t.table.clear();
    if (maxb == 0) return true;
    int left = 1;
    for (int bits = 1; bits <= maxb; ++bits) {
        left <<= 1;
        left -= counts[bits];
        if (left < 0) {
            error = i18n::tr(lang, "ZIP corrompido: Huffman superlotado.",
                             "Corrupted ZIP: oversubscribed Huffman tree.");
            return false;
        }
    }
    uint32_t nextCode[16] = {0};
    uint32_t code = 0;
    for (int bits = 1; bits <= maxb; ++bits) {
        code = (code + static_cast<uint32_t>(counts[bits - 1])) << 1;
        nextCode[bits] = code;
    }
    size_t tableSize = static_cast<size_t>(1) << maxb;
    t.table.assign(tableSize, 0);
    for (size_t sym = 0; sym < lens.size(); ++sym) {
        int len = lens[sym];
        if (len == 0) continue;
        uint32_t c = nextCode[len]++;
        uint32_t rc = 0;
        for (int i = 0; i < len; ++i) rc = (rc << 1) | ((c >> i) & 1u);
        uint16_t val = static_cast<uint16_t>(((sym & 0xFFFu) << 4) | static_cast<uint32_t>(len));
        for (uint32_t i = rc; i < tableSize; i += (1u << len)) {
            t.table[i] = val;
        }
    }
    return true;
}

bool decodeHuff(BitReader& br, const HuffTable& t, int& sym) {
    if (t.maxbits == 0 || t.table.empty()) return false;
    int idx = br.peekBits(t.maxbits);
    if (idx < 0 || static_cast<size_t>(idx) >= t.table.size()) return false;
    uint16_t val = t.table[static_cast<size_t>(idx)];
    int len = val & 0x0F;
    if (len == 0 || len > br.bitcnt) return false;
    sym = (val >> 4) & 0x0FFF;
    br.dropBits(len);
    return true;
}

struct ZipState {
    const OpCallbacks* cb = nullptr;
    Lang lang = Lang::Pt;
    uint64_t total = 0;
    uint64_t done = 0;
    bool cancelled = false;
    bool mountChanged = false;
    std::string error;
    std::string current;
    std::string srcPath;
    std::string dstPath;
    std::string srcMount;
    std::string dstMount;

    bool cancelledNow() {
        if (cb && cb->cancelled && cb->cancelled()) {
            cancelled = true;
            error = i18n::tr(lang, "Operacao cancelada.", "Operation cancelled.");
            return true;
        }
        return false;
    }

    bool mountsChanged() {
        if (mountChanged) return true;
        bool changed = (!srcMount.empty() && zipMount(srcPath) != srcMount) ||
                       (!dstMount.empty() && zipMount(dstPath) != dstMount);
        if (changed) {
            mountChanged = true;
            error = i18n::tr(lang,
                             "Cartao TF-2 alterado durante a operacao. Operacao interrompida por seguranca.",
                             "TF-2 changed during the operation. Operation stopped for safety.");
        }
        return changed;
    }

    bool interrupted() {
        if (mountsChanged()) return true;
        return cancelledNow();
    }

    bool emit() {
        if (cb && cb->progress) {
            cb->progress(done, total, current);
            return true;
        }
        return true;
    }
};

const int kLenBase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
                          35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
const int kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
                           3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
const int kDistBase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
                           257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193,
                           12289, 16385, 24577};
const int kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
                            7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

bool inflateEntry(int fd, uint64_t dataOff, uint64_t csize, uint64_t usize, uint32_t expectedCrc,
                  int outFd, ZipState& st) {
    BitReader br;
    br.fd = fd;
    br.offset = dataOff;
    br.remaining = csize;
    std::array<uint8_t, 32768> win{};
    uint64_t produced = 0;
    uint32_t crc = 0;
    std::vector<uint8_t> outBuf;
    outBuf.reserve(65536);

    auto flushOut = [&]() -> bool {
        if (outBuf.empty()) return true;
        crc = crc32Update(crc, outBuf.data(), outBuf.size());
        if (!writeAllFd(outFd, outBuf.data(), outBuf.size())) {
            st.error = sysErr(st.lang, i18n::tr(st.lang, "Erro ao escrever no arquivo extraido",
                                                "Error writing extracted file"), errno);
            return false;
        }
        st.done += outBuf.size();
        outBuf.clear();
        if (st.interrupted()) return false;
        st.emit();
        return true;
    };

    auto emitByte = [&](uint8_t b) -> bool {
        if (produced >= usize) {
            st.error = i18n::tr(st.lang, "ZIP corrompido: arquivo maior que o declarado.",
                                "Corrupted ZIP: file larger than declared.");
            return false;
        }
        outBuf.push_back(b);
        win[produced & 32767u] = b;
        produced++;
        if (outBuf.size() >= 65536) return flushOut();
        return true;
    };

    std::vector<uint8_t> litFixed(288);
    for (int i = 0; i <= 143; ++i) litFixed[i] = 8;
    for (int i = 144; i <= 255; ++i) litFixed[i] = 9;
    for (int i = 256; i <= 279; ++i) litFixed[i] = 7;
    for (int i = 280; i <= 287; ++i) litFixed[i] = 8;
    std::vector<uint8_t> distFixed(32, 5);
    HuffTable fixedLit, fixedDist;
    std::string terr;
    if (!buildHuff(litFixed, 15, fixedLit, terr, st.lang) ||
        !buildHuff(distFixed, 15, fixedDist, terr, st.lang)) {
        st.error = terr;
        return false;
    }

    auto inflateBlock = [&](const HuffTable& litTable, const HuffTable& distTable) -> bool {
        for (;;) {
            int sym = 0;
            if (!decodeHuff(br, litTable, sym)) {
                st.error = br.ioError
                               ? sysErr(st.lang, i18n::tr(st.lang, "Erro ao ler o ZIP", "Error reading ZIP"), errno)
                               : i18n::tr(st.lang, "ZIP corrompido: codigo invalido.",
                                          "Corrupted ZIP: invalid code.");
                return false;
            }
            if (sym < 256) {
                if (!emitByte(static_cast<uint8_t>(sym))) return false;
                continue;
            }
            if (sym == 256) return true;
            if (sym < 257 || sym > 285) {
                st.error = i18n::tr(st.lang, "ZIP corrompido: comprimento invalido.",
                                    "Corrupted ZIP: invalid length.");
                return false;
            }
            int li = sym - 257;
            uint32_t extra = 0;
            if (!br.readBits(kLenExtra[li], extra)) {
                st.error = i18n::tr(st.lang, "ZIP corrompido: fluxo Deflate truncado.",
                                    "Corrupted ZIP: truncated Deflate stream.");
                return false;
            }
            uint32_t length = static_cast<uint32_t>(kLenBase[li]) + extra;
            int dsym = 0;
            if (!decodeHuff(br, distTable, dsym) || dsym < 0 || dsym > 29) {
                st.error = i18n::tr(st.lang, "ZIP corrompido: distancia invalida.",
                                    "Corrupted ZIP: invalid distance.");
                return false;
            }
            extra = 0;
            if (!br.readBits(kDistExtra[dsym], extra)) {
                st.error = i18n::tr(st.lang, "ZIP corrompido: fluxo Deflate truncado.",
                                    "Corrupted ZIP: truncated Deflate stream.");
                return false;
            }
            uint32_t dist = static_cast<uint32_t>(kDistBase[dsym]) + extra;
            if (dist == 0 || dist > produced || dist > 32768u) {
                st.error = i18n::tr(st.lang, "ZIP corrompido: distancia fora da janela.",
                                    "Corrupted ZIP: distance outside window.");
                return false;
            }
            for (uint32_t k = 0; k < length; ++k) {
                uint8_t b = win[(produced - dist) & 32767u];
                if (!emitByte(b)) return false;
            }
        }
    };

    for (;;) {
        if (st.interrupted()) return false;
        uint32_t final = 0, type = 0;
        if (!br.readBits(1, final) || !br.readBits(2, type)) {
            st.error = i18n::tr(st.lang, "ZIP corrompido: fluxo Deflate truncado.",
                                "Corrupted ZIP: truncated Deflate stream.");
            return false;
        }
        if (type == 0) {
            br.alignByte();
            uint32_t len = 0, nlen = 0;
            if (!br.readBits(16, len) || !br.readBits(16, nlen)) {
                st.error = i18n::tr(st.lang, "ZIP corrompido: bloco stored truncado.",
                                    "Corrupted ZIP: truncated stored block.");
                return false;
            }
            if ((len ^ 0xFFFFu) != nlen) {
                st.error = i18n::tr(st.lang, "ZIP corrompido: bloco stored invalido.",
                                    "Corrupted ZIP: invalid stored block.");
                return false;
            }
            for (uint32_t i = 0; i < len; ++i) {
                uint8_t b = 0;
                if (!br.nextByte(b)) {
                    st.error = i18n::tr(st.lang, "ZIP corrompido: fluxo Deflate truncado.",
                                        "Corrupted ZIP: truncated Deflate stream.");
                    return false;
                }
                if (!emitByte(b)) return false;
            }
        } else if (type == 1) {
            if (!inflateBlock(fixedLit, fixedDist)) return false;
        } else if (type == 2) {
            uint32_t hlit = 0, hdist = 0, hclen = 0;
            if (!br.readBits(5, hlit) || !br.readBits(5, hdist) || !br.readBits(4, hclen)) {
                st.error = i18n::tr(st.lang, "ZIP corrompido: cabecalho dinamico truncado.",
                                    "Corrupted ZIP: truncated dynamic header.");
                return false;
            }
            int nlit = static_cast<int>(hlit) + 257;
            int ndist = static_cast<int>(hdist) + 1;
            int nclen = static_cast<int>(hclen) + 4;
            if (nlit > 286 || ndist > 32) {
                st.error = i18n::tr(st.lang, "ZIP corrompido: tabela dinamica invalida.",
                                    "Corrupted ZIP: invalid dynamic table.");
                return false;
            }
            static const int order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5,
                                          11, 4, 12, 3, 13, 2, 14, 1, 15};
            std::vector<uint8_t> clLens(19, 0);
            for (int i = 0; i < nclen; ++i) {
                uint32_t v = 0;
                if (!br.readBits(3, v)) {
                    st.error = i18n::tr(st.lang, "ZIP corrompido: tabela dinamica truncada.",
                                        "Corrupted ZIP: truncated dynamic table.");
                    return false;
                }
                clLens[order[i]] = static_cast<uint8_t>(v);
            }
            HuffTable clTable;
            if (!buildHuff(clLens, 7, clTable, st.error, st.lang)) return false;
            std::vector<uint8_t> lens;
            lens.reserve(static_cast<size_t>(nlit + ndist));
            while (static_cast<int>(lens.size()) < nlit + ndist) {
                int sym = 0;
                if (!decodeHuff(br, clTable, sym)) {
                    st.error = i18n::tr(st.lang, "ZIP corrompido: tabela dinamica invalida.",
                                        "Corrupted ZIP: invalid dynamic table.");
                    return false;
                }
                if (sym <= 15) {
                    lens.push_back(static_cast<uint8_t>(sym));
                } else if (sym == 16) {
                    if (lens.empty()) {
                        st.error = i18n::tr(st.lang, "ZIP corrompido: repeticao sem valor.",
                                            "Corrupted ZIP: repeat without value.");
                        return false;
                    }
                    uint32_t rep = 0;
                    if (!br.readBits(2, rep)) {
                        st.error = i18n::tr(st.lang, "ZIP corrompido: fluxo Deflate truncado.",
                                            "Corrupted ZIP: truncated Deflate stream.");
                        return false;
                    }
                    int count = static_cast<int>(rep) + 3;
                    if (static_cast<int>(lens.size()) + count > nlit + ndist) {
                        st.error = i18n::tr(st.lang, "ZIP corrompido: tabela dinamica longa.",
                                            "Corrupted ZIP: dynamic table too long.");
                        return false;
                    }
                    uint8_t prev = lens.back();
                    lens.insert(lens.end(), static_cast<size_t>(count), prev);
                } else if (sym == 17 || sym == 18) {
                    uint32_t rep = 0;
                    if (!br.readBits(sym == 17 ? 3 : 7, rep)) {
                        st.error = i18n::tr(st.lang, "ZIP corrompido: fluxo Deflate truncado.",
                                            "Corrupted ZIP: truncated Deflate stream.");
                        return false;
                    }
                    int count = static_cast<int>(rep) + (sym == 17 ? 3 : 11);
                    if (static_cast<int>(lens.size()) + count > nlit + ndist) {
                        st.error = i18n::tr(st.lang, "ZIP corrompido: tabela dinamica longa.",
                                            "Corrupted ZIP: dynamic table too long.");
                        return false;
                    }
                    lens.insert(lens.end(), static_cast<size_t>(count), 0);
                } else {
                    st.error = i18n::tr(st.lang, "ZIP corrompido: codigo de comprimento invalido.",
                                        "Corrupted ZIP: invalid code length code.");
                    return false;
                }
            }
            if (lens[256] == 0) {
                st.error = i18n::tr(st.lang, "ZIP corrompido: falta codigo de fim.",
                                    "Corrupted ZIP: missing end-of-block code.");
                return false;
            }
            std::vector<uint8_t> litLens(lens.begin(), lens.begin() + nlit);
            std::vector<uint8_t> distLens(lens.begin() + nlit, lens.end());
            HuffTable litTable, distTable;
            if (!buildHuff(litLens, 15, litTable, st.error, st.lang)) return false;
            if (!buildHuff(distLens, 15, distTable, st.error, st.lang)) return false;
            if (!inflateBlock(litTable, distTable)) return false;
        } else {
            st.error = i18n::tr(st.lang, "ZIP corrompido: tipo de bloco Deflate invalido.",
                                "Corrupted ZIP: invalid Deflate block type.");
            return false;
        }
        if (final) break;
    }
    if (!flushOut()) return false;
    if (produced != usize) {
        st.error = i18n::tr(st.lang, "ZIP corrompido: tamanho extraido difere do declarado.",
                            "Corrupted ZIP: extracted size differs from declared.");
        return false;
    }
    if (crc != expectedCrc) {
        st.error = i18n::tr(st.lang, "ZIP corrompido: CRC nao confere.",
                            "Corrupted ZIP: CRC mismatch.");
        return false;
    }
    return true;
}

bool inflateToFile(int fd, const ZipEntry& ze, int outFd, ZipState& st, uint64_t dataOff) {
    if (ze.method == 0) {
        if (ze.compressedSize != ze.uncompressedSize) {
            st.error = i18n::tr(st.lang, "ZIP corrompido: tamanho stored difere.",
                                "Corrupted ZIP: stored size mismatch.");
            return false;
        }
        uint32_t crc = 0;
        uint64_t left = ze.compressedSize;
        uint64_t off = dataOff;
        std::vector<uint8_t> buf(65536);
        while (left > 0) {
            size_t want = static_cast<size_t>(std::min<uint64_t>(buf.size(), left));
            if (!preadFull(fd, buf.data(), want, off)) {
                st.error = sysErr(st.lang, i18n::tr(st.lang, "Erro ao ler o ZIP", "Error reading ZIP"), errno);
                return false;
            }
            crc = crc32Update(crc, buf.data(), want);
            if (!writeAllFd(outFd, buf.data(), want)) {
                st.error = sysErr(st.lang, i18n::tr(st.lang, "Erro ao escrever no arquivo extraido",
                                                    "Error writing extracted file"), errno);
                return false;
            }
            st.done += want;
            off += want;
            left -= want;
            if (st.interrupted()) return false;
            st.emit();
        }
        if (crc != ze.crc32) {
            st.error = i18n::tr(st.lang, "ZIP corrompido: CRC nao confere em " + ze.name,
                                "Corrupted ZIP: CRC mismatch in " + ze.name);
            return false;
        }
        return true;
    }
    return inflateEntry(fd, dataOff, ze.compressedSize, ze.uncompressedSize, ze.crc32, outFd, st);
}

}  // namespace

namespace {

struct PlanEntry {
    std::string fullPath;
    std::string zipName;
    bool isDir = false;
    uint64_t size = 0;
    time_t mtime = 0;
    mode_t mode = 0644;
};

bool collectPlan(const std::string& full, const std::string& zipName, int depth,
                 std::vector<PlanEntry>& out, uint64_t& total, std::string& error,
                 Lang lang) {
    if (depth > 64) {
        error = i18n::tr(lang, "Arvore de pastas profunda demais (mais de 64 niveis).",
                         "Folder tree too deep (more than 64 levels).");
        return false;
    }
    if (zipName.size() > kMaxPathBytes) {
        error = i18n::tr(lang, "Caminho longo demais para o ZIP: " + zipName,
                         "Path too long for ZIP: " + zipName);
        return false;
    }
    struct stat st;
    if (lstat(full.c_str(), &st) != 0) {
        error = sysErr(lang, i18n::tr(lang, "Nao foi possivel ler '" + full + "'",
                                     "Could not read '" + full + "'"), errno);
        return false;
    }
    if (S_ISLNK(st.st_mode)) {
        error = i18n::tr(lang, "Links simbolicos nao sao incluidos no ZIP: " + zipName,
                         "Symbolic links are not included in ZIP: " + zipName);
        return false;
    }
    if (!S_ISREG(st.st_mode) && !S_ISDIR(st.st_mode)) {
        error = i18n::tr(lang, "Tipo de arquivo nao suportado no ZIP: " + zipName,
                         "Unsupported file type in ZIP: " + zipName);
        return false;
    }
    if (out.size() >= 65535) {
        error = i18n::tr(lang, "ZIP com entradas demais (limite 65535).",
                         "ZIP has too many entries (65535 limit).");
        return false;
    }
    PlanEntry pe;
    pe.fullPath = full;
    pe.zipName = zipName;
    pe.isDir = S_ISDIR(st.st_mode);
    pe.size = pe.isDir ? 0 : static_cast<uint64_t>(st.st_size);
    pe.mtime = st.st_mtime;
    pe.mode = st.st_mode & 07777;
    if (pe.size > kMaxZip32) {
        error = i18n::tr(lang, "Arquivo grande demais para ZIP (limite 4 GB): " + zipName,
                         "File too large for ZIP (4 GB limit): " + zipName);
        return false;
    }
    if (!pe.isDir) {
        if (total > kMaxZip32 - pe.size) {
            error = i18n::tr(lang, "Conteudo grande demais para ZIP (limite 4 GB).",
                             "Content too large for ZIP (4 GB limit).");
            return false;
        }
        total += pe.size;
    }
    out.push_back(pe);
    if (!pe.isDir) return true;

    DIR* d = opendir(full.c_str());
    if (!d) {
        error = sysErr(lang, i18n::tr(lang, "Nao foi possivel abrir a pasta '" + full + "'",
                                     "Could not open folder '" + full + "'"), errno);
        return false;
    }
    std::vector<std::string> names;
    bool ok = true;
    for (;;) {
        errno = 0;
        struct dirent* de = readdir(d);
        if (!de) {
            if (errno != 0) {
                error = sysErr(lang, i18n::tr(lang, "Nao foi possivel ler a pasta '" + full + "'",
                                             "Could not read folder '" + full + "'"), errno);
                ok = false;
            }
            break;
        }
        std::string n = de->d_name;
        if (n == "." || n == "..") continue;
        names.push_back(n);
    }
    closedir(d);
    if (!ok) return false;
    std::sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) {
        std::string la = lowerAscii(a);
        std::string lb = lowerAscii(b);
        if (la != lb) return la < lb;
        return a < b;
    });
    for (const auto& n : names) {
        if (!collectPlan(pathutil::join(full, n), zipName + "/" + n, depth + 1, out, total,
                         error, lang)) {
            return false;
        }
    }
    return true;
}

void dosDateTime(time_t t, uint16_t& dtime, uint16_t& ddate) {
    struct tm tmv;
    if (!localtime_r(&t, &tmv)) {
        dtime = 0;
        ddate = (1u << 5) | 1u;
        return;
    }
    int year = tmv.tm_year + 1900;
    if (year < 1980) year = 1980;
    if (year > 2107) year = 2107;
    int mon = tmv.tm_mon + 1;
    if (mon < 1) mon = 1;
    if (mon > 12) mon = 12;
    int day = tmv.tm_mday;
    if (day < 1) day = 1;
    if (day > 31) day = 31;
    ddate = static_cast<uint16_t>(((year - 1980) << 9) | (mon << 5) | day);
    dtime = static_cast<uint16_t>(((tmv.tm_hour & 0x1F) << 11) |
                                  ((tmv.tm_min & 0x3F) << 5) | ((tmv.tm_sec / 2) & 0x1F));
}

struct OffsetWriter {
    int fd = -1;
    uint64_t offset = 0;
    bool write(const uint8_t* data, size_t len) {
        if (!pwriteFull(fd, data, len, offset)) return false;
        offset += len;
        return true;
    }
};

struct BitWriter {
    OffsetWriter* out = nullptr;
    uint8_t buf[32768];
    size_t len = 0;
    uint64_t bitbuf = 0;
    int bitcnt = 0;
    uint64_t bytesWritten = 0;
    bool ok = true;

    void flush() {
        if (len == 0) return;
        if (ok && !out->write(buf, len)) ok = false;
        bytesWritten += len;
        len = 0;
    }
    void writeBits(uint32_t value, int n) {
        bitbuf |= static_cast<uint64_t>(value) << bitcnt;
        bitcnt += n;
        while (bitcnt >= 8) {
            buf[len++] = static_cast<uint8_t>(bitbuf & 0xFFu);
            bitbuf >>= 8;
            bitcnt -= 8;
            if (len == sizeof(buf)) flush();
        }
    }
    bool finish() {
        if (bitcnt > 0) {
            buf[len++] = static_cast<uint8_t>(bitbuf & 0xFFu);
            bitbuf = 0;
            bitcnt = 0;
            if (len == sizeof(buf)) flush();
        }
        flush();
        return ok;
    }
};

uint32_t reverseBits(uint32_t v, int n) {
    uint32_t r = 0;
    for (int i = 0; i < n; ++i) r = (r << 1) | ((v >> i) & 1u);
    return r;
}

void putFixedLit(BitWriter& bw, int sym) {
    uint32_t code = 0;
    int len = 0;
    if (sym <= 143) {
        code = 0x30u + static_cast<uint32_t>(sym);
        len = 8;
    } else if (sym <= 255) {
        code = 0x190u + static_cast<uint32_t>(sym - 144);
        len = 9;
    } else if (sym <= 279) {
        code = static_cast<uint32_t>(sym - 256);
        len = 7;
    } else {
        code = 0xC0u + static_cast<uint32_t>(sym - 280);
        len = 8;
    }
    bw.writeBits(reverseBits(code, len), len);
}

bool deflateFixed(const std::vector<uint8_t>& data, OffsetWriter& out, ZipState& st) {
    BitWriter bw;
    bw.out = &out;
    bw.writeBits(1, 1);
    bw.writeBits(1, 2);
    std::vector<int32_t> head(32768, -1);
    std::vector<int32_t> prev(32768, -1);
    auto hash3 = [&](size_t p) -> int {
        uint32_t v = static_cast<uint32_t>(data[p]) |
                     (static_cast<uint32_t>(data[p + 1]) << 8) |
                     (static_cast<uint32_t>(data[p + 2]) << 16);
        return static_cast<int>((v * 2654435761u) >> (32 - 15)) & 32767;
    };
    auto insert = [&](size_t p) {
        if (p + 2 >= data.size()) return;
        int h = hash3(p);
        prev[p & 32767u] = head[h];
        head[h] = static_cast<int32_t>(p);
    };
    size_t pos = 0;
    while (pos < data.size()) {
        if ((pos & 0x1FFFu) == 0 && st.interrupted()) return false;
        size_t bestLen = 0;
        size_t bestDist = 0;
        if (pos + 3 <= data.size()) {
            int h = hash3(pos);
            int32_t cur = head[h];
            int chain = 0;
            size_t maxLen = std::min<size_t>(258, data.size() - pos);
            while (cur >= 0 && chain < 64) {
                size_t cand = static_cast<size_t>(cur);
                if (cand >= pos) {
                    cur = prev[cand & 32767u];
                    continue;
                }
                size_t dist = pos - cand;
                if (dist > 32768) break;
                if (bestLen < maxLen && data[cand + bestLen] == data[pos + bestLen]) {
                    size_t l = 0;
                    while (l < maxLen && data[cand + l] == data[pos + l]) ++l;
                    if (l > bestLen) {
                        bestLen = l;
                        bestDist = dist;
                        if (l >= maxLen) break;
                    }
                }
                cur = prev[cand & 32767u];
                ++chain;
            }
        }
        if (bestLen >= 3) {
            int lc = 28;
            for (int i = 0; i < 29; ++i) {
                if (bestLen >= static_cast<size_t>(kLenBase[i])) lc = i;
            }
            putFixedLit(bw, 257 + lc);
            int lextra = kLenExtra[lc];
            if (lextra > 0) {
                bw.writeBits(static_cast<uint32_t>(bestLen - static_cast<size_t>(kLenBase[lc])),
                             lextra);
            }
            int dc = 29;
            for (int i = 0; i < 30; ++i) {
                if (bestDist >= static_cast<size_t>(kDistBase[i])) dc = i;
            }
            bw.writeBits(reverseBits(static_cast<uint32_t>(dc), 5), 5);
            int dextra = kDistExtra[dc];
            if (dextra > 0) {
                bw.writeBits(static_cast<uint32_t>(bestDist - static_cast<size_t>(kDistBase[dc])),
                             dextra);
            }
            for (size_t k = 0; k < bestLen; ++k) insert(pos + k);
            pos += bestLen;
        } else {
            putFixedLit(bw, data[pos]);
            insert(pos);
            ++pos;
        }
        if (!bw.ok) {
            st.error = sysErr(st.lang, i18n::tr(st.lang, "Erro ao escrever no ZIP", "Error writing ZIP"),
                              errno);
            return false;
        }
    }
    putFixedLit(bw, 256);
    if (!bw.finish()) {
        st.error = sysErr(st.lang, i18n::tr(st.lang, "Erro ao escrever no ZIP", "Error writing ZIP"),
                          errno);
        return false;
    }
    return true;
}

bool writeStoredFile(int inFd, OffsetWriter& out, uint64_t expectedSize, uint32_t& crc,
                     ZipState& st, const std::string& current) {
    crc = 0;
    std::vector<uint8_t> buf(65536);
    uint64_t left = expectedSize;
    while (left > 0) {
        size_t want = static_cast<size_t>(std::min<uint64_t>(buf.size(), left));
        ssize_t n = read(inFd, buf.data(), want);
        if (n < 0) {
            if (errno == EINTR) continue;
            st.error = sysErr(st.lang, i18n::tr(st.lang, "Erro ao ler '" + current + "'",
                                                "Error reading '" + current + "'"), errno);
            return false;
        }
        if (n == 0) {
            st.error = i18n::tr(st.lang, "Arquivo mudou durante a compactacao: " + current,
                                "File changed while zipping: " + current);
            return false;
        }
        crc = crc32Update(crc, buf.data(), static_cast<size_t>(n));
        if (!out.write(buf.data(), static_cast<size_t>(n))) {
            st.error = sysErr(st.lang, i18n::tr(st.lang, "Erro ao escrever no ZIP", "Error writing ZIP"),
                              errno);
            return false;
        }
        left -= static_cast<uint64_t>(n);
        st.done += static_cast<uint64_t>(n);
        if (st.interrupted()) return false;
        st.emit();
    }
    uint8_t extra = 0;
    ssize_t n = read(inFd, &extra, 1);
    if (n != 0) {
        st.error = i18n::tr(st.lang, "Arquivo mudou durante a compactacao: " + current,
                            "File changed while zipping: " + current);
        return false;
    }
    return true;
}

bool readExactFile(int fd, uint64_t size, std::vector<uint8_t>& out, std::string& error,
                   Lang lang) {
    out.resize(static_cast<size_t>(size));
    size_t off = 0;
    while (off < out.size()) {
        ssize_t n = read(fd, out.data() + off, out.size() - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            error = sysErr(lang, i18n::tr(lang, "Erro ao ler o arquivo", "Error reading file"),
                           errno);
            return false;
        }
        if (n == 0) {
            error = i18n::tr(lang, "Arquivo mudou durante a compactacao.",
                             "File changed while zipping.");
            return false;
        }
        off += static_cast<size_t>(n);
    }
    uint8_t extra = 0;
    ssize_t n = read(fd, &extra, 1);
    if (n != 0) {
        error = i18n::tr(lang, "Arquivo mudou durante a compactacao.",
                         "File changed while zipping.");
        return false;
    }
    return true;
}

bool makeStagingPath(const std::string& root, const std::string& rel, bool wantDir,
                     std::string& fullOut, std::string& error, Lang lang) {
    std::string full = root;
    size_t pos = 0;
    while (pos <= rel.size()) {
        size_t slash = rel.find('/', pos);
        size_t end = slash == std::string::npos ? rel.size() : slash;
        std::string part = rel.substr(pos, end - pos);
        if (part.empty()) {
            error = i18n::tr(lang, "Caminho invalido no ZIP: " + rel,
                             "Invalid path in ZIP: " + rel);
            return false;
        }
        full = pathutil::join(full, part);
        bool last = slash == std::string::npos;
        struct stat st;
        if (lstat(full.c_str(), &st) == 0) {
            if (!S_ISDIR(st.st_mode)) {
                error = i18n::tr(lang, "Conflito de arquivo e pasta no ZIP: " + rel,
                                 "File/folder conflict in ZIP: " + rel);
                return false;
            }
            if (last && !wantDir) {
                error = i18n::tr(lang, "Ja existe uma pasta no lugar do arquivo: " + rel,
                                 "A folder already exists where the file should be: " + rel);
                return false;
            }
        } else if (errno == ENOENT) {
            if (last && !wantDir) {
                fullOut = full;
                return true;
            }
            if (mkdir(full.c_str(), 0755) != 0 && errno != EEXIST) {
                error = sysErr(lang, i18n::tr(lang, "Nao foi possivel criar a pasta '" + full + "'",
                                             "Could not create folder '" + full + "'"), errno);
                return false;
            }
        } else {
            error = sysErr(lang, i18n::tr(lang, "Nao foi possivel verificar '" + full + "'",
                                         "Could not check '" + full + "'"), errno);
            return false;
        }
        if (last) {
            fullOut = full;
            return true;
        }
        pos = slash + 1;
    }
    fullOut = full;
    return true;
}

bool validateExtractedNames(const std::vector<ZipEntry>& entries, bool fatLike, std::string& error,
                            Lang lang) {
    for (const auto& ze : entries) {
        if (ze.isSymlink) {
            error = i18n::tr(lang, "ZIP com link simbolico nao e suportado: " + ze.name,
                             "ZIP with symbolic link is not supported: " + ze.name);
            return false;
        }
        size_t pos = 0;
        while (pos <= ze.name.size()) {
            size_t slash = ze.name.find('/', pos);
            size_t end = slash == std::string::npos ? ze.name.size() : slash;
            std::string part = ze.name.substr(pos, end - pos);
            std::string verr;
            if (!validateName(part, fatLike, verr, lang)) {
                error = i18n::tr(lang, "Nome invalido no ZIP: " + ze.name + " (" + verr + ")",
                                 "Invalid name in ZIP: " + ze.name + " (" + verr + ")");
                return false;
            }
            if (slash == std::string::npos) break;
            pos = slash + 1;
        }
    }
    return true;
}

bool validateLocalHeader(int fd, uint64_t fileSize, const ZipEntry& ze, uint64_t& dataOff,
                         std::string& error, Lang lang) {
    if (ze.localHeaderOffset + 30 > fileSize) {
        error = i18n::tr(lang, "ZIP invalido: cabecalho local fora do arquivo.",
                         "Invalid ZIP: local header outside the file.");
        return false;
    }
    uint8_t lh[30];
    if (!preadFull(fd, lh, sizeof(lh), ze.localHeaderOffset)) {
        error = sysErr(lang, i18n::tr(lang, "Nao foi possivel ler o ZIP", "Could not read ZIP"), errno);
        return false;
    }
    if (rd32(lh) != 0x04034b50u) {
        error = i18n::tr(lang, "ZIP invalido: assinatura local invalida.",
                         "Invalid ZIP: bad local header signature.");
        return false;
    }
    uint16_t flags = rd16(lh + 6);
    uint16_t method = rd16(lh + 8);
    uint16_t nlen = rd16(lh + 26);
    uint16_t elen = rd16(lh + 28);
    if (flags & 1u) {
        error = i18n::tr(lang, "ZIP protegido por senha nao e suportado.",
                         "Password-protected ZIP is not supported.");
        return false;
    }
    if (method != ze.method) {
        error = i18n::tr(lang, "ZIP invalido: metodo difere do diretorio central.",
                         "Invalid ZIP: method differs from central directory.");
        return false;
    }
    uint64_t nameOff = ze.localHeaderOffset + 30;
    if (nameOff + nlen > fileSize || nlen != ze.rawName.size()) {
        error = i18n::tr(lang, "ZIP invalido: nome local difere do diretorio central.",
                         "Invalid ZIP: local name differs from central directory.");
        return false;
    }
    std::vector<uint8_t> localName(nlen);
    if (nlen && !preadFull(fd, localName.data(), nlen, nameOff)) {
        error = sysErr(lang, i18n::tr(lang, "Nao foi possivel ler o ZIP", "Could not read ZIP"), errno);
        return false;
    }
    if (std::string(reinterpret_cast<const char*>(localName.data()), localName.size()) !=
        ze.rawName) {
        error = i18n::tr(lang, "ZIP invalido: nome local difere do diretorio central.",
                         "Invalid ZIP: local name differs from central directory.");
        return false;
    }
    dataOff = nameOff + nlen + elen;
    if (dataOff > fileSize || ze.compressedSize > fileSize - dataOff) {
        error = i18n::tr(lang, "ZIP invalido: dados da entrada fora do arquivo.",
                         "Invalid ZIP: entry data outside the file.");
        return false;
    }
    return true;
}

}  // namespace

bool listZip(const std::string& zipPath, std::vector<ZipEntry>& out, std::string& error,
             Lang lang) {
    std::string p = pathutil::normalizeAbsolute(zipPath, "/");
    int fd = -1;
    uint64_t size = 0;
    if (!openZipFile(p, fd, size, error, lang)) return false;
    bool ok = parseCentral(fd, size, out, error, lang);
    close(fd);
    return ok;
}

FsResult extractZip(const std::string& zipPath, const std::string& destDir,
                    const OpCallbacks& cb, Lang lang) {
    FsResult res;
    std::string zpath = pathutil::normalizeAbsolute(zipPath, "/");
    std::string dest = pathutil::normalizeAbsolute(destDir, "/");
    struct stat dstSt;
    if (stat(dest.c_str(), &dstSt) != 0 || !S_ISDIR(dstSt.st_mode)) {
        res.error = i18n::tr(lang, "Pasta de destino nao encontrada: " + dest,
                             "Destination folder not found: " + dest);
        return res;
    }
    int fd = -1;
    uint64_t fileSize = 0;
    std::string err;
    if (!openZipFile(zpath, fd, fileSize, err, lang)) {
        res.error = err;
        return res;
    }
    std::vector<ZipEntry> entries;
    if (!parseCentral(fd, fileSize, entries, err, lang)) {
        close(fd);
        res.error = err;
        return res;
    }
    std::string ftype = fsTypeAt(dest);
    bool fatLike = (ftype == "vfat" || ftype == "exfat" || ftype == "msdos" || ftype == "fat" ||
                    ftype == "umsdos");
    if (!validateExtractedNames(entries, fatLike, err, lang)) {
        close(fd);
        res.error = err;
        return res;
    }
    uint64_t total = 0;
    for (const auto& ze : entries) {
        if (ze.uncompressedSize > kMaxZip32 - total) {
            res.error = i18n::tr(lang, "Conteudo grande demais para extrair (limite 4 GB).",
                                 "Content too large to extract (4 GB limit).");
            close(fd);
            return res;
        }
        total += ze.uncompressedSize;
    }
    VolumeInfo vol;
    if (!statVolume(dest, vol, err, lang)) {
        close(fd);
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
        close(fd);
        return res;
    }
    std::set<std::string> tops;
    for (const auto& ze : entries) {
        size_t slash = ze.name.find('/');
        tops.insert(slash == std::string::npos ? ze.name : ze.name.substr(0, slash));
    }
    for (const auto& top : tops) {
        std::string full = pathutil::join(dest, top);
        struct stat st;
        if (lstat(full.c_str(), &st) == 0) {
            res.error = i18n::tr(lang, "Destino ja existe: " + top,
                                 "Destination already exists: " + top);
            close(fd);
            return res;
        }
        if (errno != ENOENT) {
            res.error = sysErr(lang, i18n::tr(lang, "Nao foi possivel verificar '" + full + "'",
                                             "Could not check '" + full + "'"), errno);
            close(fd);
            return res;
        }
    }

    std::string staging;
    for (int attempt = 0; attempt < 100; ++attempt) {
        std::string cand = pathutil::join(
            dest, ".glosfiles-zip-" + std::to_string(static_cast<long long>(getpid())) + "-" +
                      std::to_string(attempt + 1));
        if (mkdir(cand.c_str(), 0700) == 0) {
            staging = cand;
            break;
        }
        if (errno != EEXIST) {
            res.error = sysErr(lang, i18n::tr(lang, "Nao foi possivel criar temporario em '" + dest + "'",
                                             "Could not create temporary in '" + dest + "'"), errno);
            close(fd);
            return res;
        }
    }
    if (staging.empty()) {
        res.error = i18n::tr(lang, "Nao foi possivel criar um nome temporario em '" + dest + "'.",
                             "Could not create a temporary name in '" + dest + "'.");
        close(fd);
        return res;
    }

    ZipState st;
    st.cb = &cb;
    st.lang = lang;
    st.total = total;
    st.srcPath = zpath;
    st.dstPath = dest;
    st.srcMount = zipMount(zpath);
    st.dstMount = zipMount(dest);
    auto canCleanup = [&]() { return !st.mountChanged && zipMount(dest) == st.dstMount; };
    auto cleanupStaging = [&]() {
        if (canCleanup()) removePath(staging, lang);
    };
    auto fail = [&](const std::string& msg) -> FsResult {
        close(fd);
        cleanupStaging();
        res.cancelled = st.cancelled;
        res.error = msg.empty() ? i18n::tr(lang, "Falha ao extrair ZIP.", "Failed to extract ZIP.") : msg;
        return res;
    };

    std::vector<std::string> moved;
    bool ok = true;
    for (const auto& ze : entries) {
        if (st.interrupted()) {
            ok = false;
            break;
        }
        st.current = ze.name;
        uint64_t dataOff = 0;
        if (!validateLocalHeader(fd, fileSize, ze, dataOff, st.error, lang)) {
            ok = false;
            break;
        }
        std::string full;
        if (!makeStagingPath(staging, ze.name, ze.isDir, full, st.error, lang)) {
            ok = false;
            break;
        }
        if (ze.isDir) {
            continue;
        }
        int outFd = open(full.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (outFd < 0) {
            st.error = sysErr(lang, i18n::tr(lang, "Nao foi possivel criar '" + ze.name + "'",
                                             "Could not create '" + ze.name + "'"), errno);
            ok = false;
            break;
        }
        bool inflated = inflateToFile(fd, ze, outFd, st, dataOff);
        if (inflated && fsync(outFd) != 0) {
            st.error = sysErr(lang, i18n::tr(lang, "Erro ao gravar '" + ze.name + "'",
                                             "Error saving '" + ze.name + "'"), errno);
            inflated = false;
        }
        if (inflated) {
            mode_t mode = static_cast<mode_t>((ze.externalAttr >> 16) & 0777u);
            if (mode == 0) mode = 0644;
            (void)fchmod(outFd, mode);
        }
        if (close(outFd) != 0 && inflated) {
            st.error = sysErr(lang, i18n::tr(lang, "Erro ao finalizar '" + ze.name + "'",
                                             "Error finishing '" + ze.name + "'"), errno);
            inflated = false;
        }
        if (!inflated) {
            ok = false;
            break;
        }
    }
    if (ok && st.done < st.total) st.done = st.total;
    if (ok && st.interrupted()) ok = false;
    if (ok) st.emit();
    for (const auto& top : tops) {
        if (!ok) break;
        if (st.interrupted()) {
            ok = false;
            break;
        }
        std::string src = pathutil::join(staging, top);
        std::string dst = pathutil::join(dest, top);
        struct stat existing;
        if (lstat(dst.c_str(), &existing) == 0) {
            st.error = i18n::tr(lang, "Destino ja existe: " + top,
                                "Destination already exists: " + top);
            ok = false;
            break;
        }
        if (errno != ENOENT) {
            st.error = sysErr(lang, i18n::tr(lang, "Nao foi possivel verificar '" + dst + "'",
                                             "Could not check '" + dst + "'"), errno);
            ok = false;
            break;
        }
        if (rename(src.c_str(), dst.c_str()) != 0) {
            st.error = sysErr(lang, i18n::tr(lang, "Nao foi possivel gravar '" + dst + "'",
                                             "Could not save '" + dst + "'"), errno);
            ok = false;
            break;
        }
        moved.push_back(dst);
    }
    if (ok) {
        (void)rmdir(staging.c_str());
        close(fd);
        res.ok = true;
        return res;
    }
    if (canCleanup()) {
        for (auto it = moved.rbegin(); it != moved.rend(); ++it) {
            removePath(*it, lang);
        }
    }
    return fail(st.error);
}

FsResult createZip(const std::string& src, const std::string& dst, const OpCallbacks& cb,
                   Lang lang) {
    FsResult res;
    std::string s = pathutil::normalizeAbsolute(src, "/");
    std::string d = pathutil::normalizeAbsolute(dst, "/");
    if (s == d) {
        res.error = i18n::tr(lang, "Origem e destino iguais.", "Source and destination are the same.");
        return res;
    }
    struct stat sst;
    if (lstat(s.c_str(), &sst) != 0) {
        res.error = sysErr(lang, i18n::tr(lang, "Nao foi possivel acessar '" + s + "'",
                                         "Could not access '" + s + "'"), errno);
        return res;
    }
    if (S_ISLNK(sst.st_mode)) {
        res.error = i18n::tr(lang, "Links simbolicos nao sao incluidos no ZIP.",
                             "Symbolic links are not included in ZIP.");
        return res;
    }
    if (S_ISDIR(sst.st_mode) && pathutil::isUnder(d, s)) {
        res.error = i18n::tr(lang, "O destino esta dentro da origem.",
                             "Destination is inside source.");
        return res;
    }
    struct stat dstSt;
    if (lstat(d.c_str(), &dstSt) == 0) {
        res.error = i18n::tr(lang, "Destino ja existe: " + d,
                             "Destination already exists: " + d);
        return res;
    }
    if (errno != ENOENT) {
        res.error = sysErr(lang, i18n::tr(lang, "Nao foi possivel verificar '" + d + "'",
                                         "Could not check '" + d + "'"), errno);
        return res;
    }
    std::vector<PlanEntry> plan;
    uint64_t total = 0;
    std::string err;
    std::string base = pathutil::base(s);
    if (!collectPlan(s, base, 0, plan, total, err, lang)) {
        res.error = err;
        return res;
    }
    {
        std::set<std::string> seenLower;
        for (const auto& pe : plan) {
            std::string ln = lowerAscii(pe.zipName);
            if (!seenLower.insert(ln).second) {
                res.error = i18n::tr(lang, "Nomes que diferem so por maiusculas nao sao suportados no ZIP.",
                                     "Names that differ only by case are not supported in ZIP.");
                return res;
            }
        }
    }
    uint64_t overhead = 22;
    for (const auto& pe : plan) {
        size_t nlen = pe.zipName.size() + (pe.isDir ? 1 : 0);
        if (nlen > 65535) {
            res.error = i18n::tr(lang, "Nome longo demais para ZIP.", "Name too long for ZIP.");
            return res;
        }
        overhead += 30 + nlen + 46 + nlen;
        if (overhead > kMaxZip32) {
            res.error = i18n::tr(lang, "ZIP grande demais (limite 4 GB).", "ZIP too large (4 GB limit).");
            return res;
        }
    }
    std::string parent = pathutil::parent(d);
    VolumeInfo vol;
    if (!statVolume(parent, vol, err, lang)) {
        res.error = err;
        return res;
    }
    if (total + overhead > vol.freeAvail) {
        res.error = i18n::tr(lang,
                             "Espaco insuficiente no destino: precisa " +
                                 pathutil::formatSize(total + overhead) + ", livre " +
                                 pathutil::formatSize(vol.freeAvail) + ".",
                             "Not enough space at destination: need " +
                                 pathutil::formatSize(total + overhead) + ", free " +
                                 pathutil::formatSize(vol.freeAvail) + ".");
        return res;
    }

    ZipState st;
    st.cb = &cb;
    st.lang = lang;
    st.total = total;
    st.srcPath = s;
    st.dstPath = parent;
    st.srcMount = zipMount(s);
    st.dstMount = zipMount(parent);
    if (st.interrupted()) {
        res.cancelled = st.cancelled;
        res.error = st.error;
        return res;
    }
    int fd = -1;
    std::string tmp;
    for (int attempt = 0; attempt < 100 && fd < 0; ++attempt) {
        tmp = tempSibling(d, "zip", attempt + 1);
        fd = open(tmp.c_str(), O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        if (fd < 0 && errno != EEXIST) {
            res.error = sysErr(lang, i18n::tr(lang, "Nao foi possivel criar temporario em '" + parent + "'",
                                             "Could not create temporary in '" + parent + "'"), errno);
            return res;
        }
    }
    if (fd < 0) {
        res.error = i18n::tr(lang, "Nao foi possivel criar um nome temporario em '" + parent + "'.",
                             "Could not create a temporary name in '" + parent + "'.");
        return res;
    }
    auto cleanup = [&]() {
        if (zipMount(parent) == st.dstMount) unlink(tmp.c_str());
    };

    struct CentralRec {
        PlanEntry pe;
        uint16_t method = 0;
        uint16_t dtime = 0;
        uint16_t ddate = 0;
        uint32_t crc = 0;
        uint64_t csize = 0;
        uint64_t usize = 0;
        uint64_t off = 0;
        uint32_t attr = 0;
    };
    std::vector<CentralRec> recs;
    OffsetWriter out;
    out.fd = fd;
    out.offset = 0;
    bool ok = true;

    for (const auto& pe : plan) {
        if (st.interrupted()) {
            ok = false;
            break;
        }
        st.current = pe.zipName;
        std::string storedName = pe.zipName + (pe.isDir ? "/" : "");
        CentralRec rec;
        rec.pe = pe;
        rec.usize = pe.isDir ? 0 : pe.size;
        dosDateTime(pe.mtime, rec.dtime, rec.ddate);
        rec.off = out.offset;
        std::vector<uint8_t> hdr;
        hdr.reserve(30 + storedName.size());
        wr32(hdr, 0x04034b50u);
        wr16(hdr, 20);
        wr16(hdr, 0x0800);
        wr16(hdr, 0);
        wr16(hdr, rec.dtime);
        wr16(hdr, rec.ddate);
        wr32(hdr, 0);
        wr32(hdr, 0);
        wr32(hdr, 0);
        wr16(hdr, static_cast<uint16_t>(storedName.size()));
        wr16(hdr, 0);
        hdr.insert(hdr.end(), storedName.begin(), storedName.end());
        if (!out.write(hdr.data(), hdr.size())) {
            st.error = sysErr(lang, i18n::tr(lang, "Erro ao escrever no ZIP", "Error writing ZIP"), errno);
            ok = false;
            break;
        }
        if (pe.isDir) {
            rec.method = 0;
            rec.crc = 0;
            rec.csize = 0;
            rec.attr = ((0040755u) << 16) | 0x10u;
            recs.push_back(rec);
            continue;
        }
        int inFd = open(pe.fullPath.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        if (inFd < 0) {
            st.error = sysErr(lang, i18n::tr(lang, "Nao foi possivel abrir '" + pe.fullPath + "'",
                                             "Could not open '" + pe.fullPath + "'"), errno);
            ok = false;
            break;
        }
        struct stat fst;
        if (fstat(inFd, &fst) != 0 || !S_ISREG(fst.st_mode) ||
            static_cast<uint64_t>(fst.st_size) != pe.size) {
            st.error = i18n::tr(lang, "Arquivo mudou durante a compactacao: " + pe.zipName,
                                "File changed while zipping: " + pe.zipName);
            close(inFd);
            ok = false;
            break;
        }
        uint64_t dataStart = out.offset;
        bool usedDeflate = false;
        if (pe.size > 0 && pe.size <= kDeflateMaxInput) {
            std::vector<uint8_t> data;
            if (!readExactFile(inFd, pe.size, data, st.error, lang)) {
                close(inFd);
                ok = false;
                break;
            }
            rec.crc = crc32Update(0, data.data(), data.size());
            OffsetWriter testOut;
            testOut.fd = fd;
            testOut.offset = dataStart;
            if (!deflateFixed(data, testOut, st)) {
                close(inFd);
                ok = false;
                break;
            }
            uint64_t compressed = testOut.offset - dataStart;
            if (compressed > 0 && compressed < pe.size && compressed <= kMaxZip32) {
                out.offset = testOut.offset;
                rec.method = 8;
                rec.csize = compressed;
                usedDeflate = true;
                st.done += pe.size;
                if (st.interrupted()) {
                    close(inFd);
                    ok = false;
                    break;
                }
                st.emit();
            } else {
                if (ftruncate(fd, static_cast<off_t>(dataStart)) != 0) {
                    st.error = sysErr(lang, i18n::tr(lang, "Erro ao escrever no ZIP", "Error writing ZIP"),
                                      errno);
                    close(inFd);
                    ok = false;
                    break;
                }
                out.offset = dataStart;
                rec.method = 0;
                rec.crc = crc32Update(0, data.data(), data.size());
                if (!out.write(data.data(), data.size())) {
                    st.error = sysErr(lang, i18n::tr(lang, "Erro ao escrever no ZIP", "Error writing ZIP"),
                                      errno);
                    close(inFd);
                    ok = false;
                    break;
                }
                rec.csize = data.size();
                st.done += pe.size;
                if (st.interrupted()) {
                    close(inFd);
                    ok = false;
                    break;
                }
                st.emit();
            }
        } else {
            out.offset = dataStart;
            rec.method = 0;
            uint32_t crc = 0;
            if (!writeStoredFile(inFd, out, pe.size, crc, st, pe.zipName)) {
                close(inFd);
                ok = false;
                break;
            }
            rec.crc = crc;
            rec.csize = pe.size;
        }
        close(inFd);
        if (!ok) break;
        rec.attr = (static_cast<uint32_t>(0100000u | (pe.mode & 07777u))) << 16;
        // Corrige o cabecalho local com metodo, CRC e tamanhos reais.
        std::vector<uint8_t> ph;
        ph.reserve(30);
        wr32(ph, 0x04034b50u);
        wr16(ph, 20);
        wr16(ph, 0x0800);
        wr16(ph, usedDeflate ? 8 : 0);
        wr16(ph, rec.dtime);
        wr16(ph, rec.ddate);
        wr32(ph, rec.crc);
        wr32(ph, static_cast<uint32_t>(rec.csize));
        wr32(ph, static_cast<uint32_t>(rec.usize));
        wr16(ph, static_cast<uint16_t>(storedName.size()));
        wr16(ph, 0);
        if (!pwriteFull(fd, ph.data(), ph.size(), rec.off)) {
            st.error = sysErr(lang, i18n::tr(lang, "Erro ao escrever no ZIP", "Error writing ZIP"), errno);
            ok = false;
            break;
        }
        recs.push_back(rec);
    }
    if (ok && st.interrupted()) ok = false;
    if (ok) {
        uint64_t cdOff = out.offset;
        for (const auto& rec : recs) {
            std::string storedName = rec.pe.zipName + (rec.pe.isDir ? "/" : "");
            std::vector<uint8_t> c;
            c.reserve(46 + storedName.size());
            wr32(c, 0x02014b50u);
            wr16(c, (3u << 8) | 20u);
            wr16(c, 20);
            wr16(c, 0x0800);
            wr16(c, rec.method);
            wr16(c, rec.dtime);
            wr16(c, rec.ddate);
            wr32(c, rec.crc);
            wr32(c, static_cast<uint32_t>(rec.csize));
            wr32(c, static_cast<uint32_t>(rec.usize));
            wr16(c, static_cast<uint16_t>(storedName.size()));
            wr16(c, 0);
            wr16(c, 0);
            wr16(c, 0);
            wr16(c, 0);
            wr32(c, rec.attr);
            wr32(c, static_cast<uint32_t>(rec.off));
            c.insert(c.end(), storedName.begin(), storedName.end());
            if (!out.write(c.data(), c.size())) {
                st.error = sysErr(lang, i18n::tr(lang, "Erro ao escrever no ZIP", "Error writing ZIP"),
                                  errno);
                ok = false;
                break;
            }
        }
        if (ok) {
            uint64_t cdSize = out.offset - cdOff;
            std::vector<uint8_t> e;
            wr32(e, 0x06054b50u);
            wr16(e, 0);
            wr16(e, 0);
            wr16(e, static_cast<uint16_t>(recs.size()));
            wr16(e, static_cast<uint16_t>(recs.size()));
            wr32(e, static_cast<uint32_t>(cdSize));
            wr32(e, static_cast<uint32_t>(cdOff));
            wr16(e, 0);
            if (!out.write(e.data(), e.size())) {
                st.error = sysErr(lang, i18n::tr(lang, "Erro ao escrever no ZIP", "Error writing ZIP"),
                                  errno);
                ok = false;
            }
        }
    }
    if (ok && fsync(fd) != 0) {
        st.error = sysErr(lang, i18n::tr(lang, "Erro ao gravar o ZIP", "Error saving ZIP"), errno);
        ok = false;
    }
    if (close(fd) != 0 && ok) {
        st.error = sysErr(lang, i18n::tr(lang, "Erro ao finalizar o ZIP", "Error finishing ZIP"), errno);
        ok = false;
    }
    if (!ok) {
        cleanup();
        res.cancelled = st.cancelled;
        res.error = st.error.empty() ? i18n::tr(lang, "Falha ao criar ZIP.", "Failed to create ZIP.")
                                     : st.error;
        return res;
    }
    if (zipMount(parent) != st.dstMount) {
        res.error = i18n::tr(lang,
                             "Cartao TF-2 alterado durante a operacao. Operacao interrompida por seguranca.",
                             "TF-2 changed during the operation. Operation stopped for safety.");
        return res;
    }
    if (rename(tmp.c_str(), d.c_str()) != 0) {
        res.error = sysErr(lang, i18n::tr(lang, "Nao foi possivel gravar '" + d + "'",
                                         "Could not save '" + d + "'"), errno);
        cleanup();
        return res;
    }
    res.ok = true;
    return res;
}

namespace zipops_test {
void setMountIdentityHook(MountHook hook) { g_zipMountHook = hook; }
}  // namespace zipops_test
