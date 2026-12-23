// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 Guilherme de Menezes Furtado

#include "textview.hpp"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "pathutil.hpp"

namespace {

bool suspiciousControl(unsigned char c) {
    if (c == '\t' || c == '\n' || c == '\r') return false;
    return c < 0x20 || c == 0x7F;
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
        case EISDIR:
            msg = i18n::tr(lang, "E uma pasta", "Is a directory");
            break;
        case ENAMETOOLONG:
            msg = i18n::tr(lang, "Nome ou caminho longo demais", "File name too long");
            break;
        case ELOOP:
            msg = i18n::tr(lang, "Muitos links simbolicos", "Too many symbolic links");
            break;
        case EIO:
            msg = i18n::tr(lang, "Erro de leitura/escrita", "Input/output error");
            break;
        default: {
            std::string generic = std::string(i18n::tr(lang, "Erro do sistema", "System error")) +
                                  " (" + std::to_string(err) + ")";
            return what + ": " + generic;
        }
    }
    return what + ": " + msg;
}

void appendUtf8(std::string& out, uint32_t cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

bool validContinuation(unsigned char c) { return (c & 0xC0) == 0x80; }

// Valida UTF-8 estrito: sem overlong, surrogates, fora de faixa ou C0/C1 crus.
bool validUtf8Sequence(const std::string& s, size_t pos, size_t& len, uint32_t& cp) {
    unsigned char c = static_cast<unsigned char>(s[pos]);
    if (c < 0x80) {
        len = 1;
        cp = c;
        return true;
    }
    if (c >= 0xC2 && c <= 0xDF) len = 2;
    else if (c >= 0xE0 && c <= 0xEF) len = 3;
    else if (c >= 0xF0 && c <= 0xF4) len = 4;
    else return false;
    if (pos + len > s.size()) return false;
    for (size_t i = 1; i < len; ++i) {
        if (!validContinuation(static_cast<unsigned char>(s[pos + i]))) return false;
    }
    if (len == 2) {
        cp = ((c & 0x1Fu) << 6) | (static_cast<unsigned char>(s[pos + 1]) & 0x3Fu);
        return cp >= 0x80;
    }
    if (len == 3) {
        cp = ((c & 0x0Fu) << 12) |
             ((static_cast<unsigned char>(s[pos + 1]) & 0x3Fu) << 6) |
             (static_cast<unsigned char>(s[pos + 2]) & 0x3Fu);
        return cp >= 0x800 && !(cp >= 0xD800 && cp <= 0xDFFF);
    }
    cp = ((c & 0x07u) << 18) |
         ((static_cast<unsigned char>(s[pos + 1]) & 0x3Fu) << 12) |
         ((static_cast<unsigned char>(s[pos + 2]) & 0x3Fu) << 6) |
         (static_cast<unsigned char>(s[pos + 3]) & 0x3Fu);
    return cp >= 0x10000 && cp <= 0x10FFFF;
}

bool isValidUtf8(const std::string& s, size_t start) {
    size_t pos = start;
    while (pos < s.size()) {
        size_t len = 0;
        uint32_t cp = 0;
        if (!validUtf8Sequence(s, pos, len, cp)) return false;
        pos += len;
    }
    return true;
}

bool hasBinaryBytes8(const std::string& raw, size_t start) {
    size_t len = raw.size() - start;
    if (len == 0) return false;
    size_t bad = 0;
    for (size_t i = start; i < raw.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(raw[i]);
        if (c == '\0') return true;
        if (suspiciousControl(c)) ++bad;
    }
    return bad * 10 > len;
}

// Controles C1 codificados como UTF-8 valido (C2 80..C2 9F) tambem sao
// binarios quando passam de 10% dos caracteres.
bool hasBinaryUtf8C1(const std::string& raw, size_t start) {
    size_t chars = 0, controls = 0, pos = start;
    while (pos < raw.size()) {
        size_t len = 0;
        uint32_t cp = 0;
        if (!validUtf8Sequence(raw, pos, len, cp)) {
            ++pos;
            ++chars;
            continue;
        }
        if (cp >= 0x80 && cp <= 0x9F) ++controls;
        ++chars;
        pos += len;
    }
    return chars > 0 && controls * 10 > chars;
}

TextReadResult binaryError(Lang lang, uint64_t bytes) {
    TextReadResult r;
    r.ok = false;
    r.error = TextReadError::Binary;
    r.doc.bytes = bytes;
    r.message = i18n::tr(lang,
                         "Este arquivo parece binario e nao pode ser lido como texto.",
                         "This file looks binary and cannot be read as text.");
    return r;
}

TextReadResult decodeError(Lang lang, TextReadError err, uint64_t bytes, const std::string& msg) {
    (void)lang;
    TextReadResult r;
    r.ok = false;
    r.error = err;
    r.doc.bytes = bytes;
    r.message = msg;
    return r;
}

// Codigos 0x80..0x9F do Windows-1252 (0 = nao definido, vira '?').
uint32_t cp1252High(unsigned char c) {
    static const uint16_t table[32] = {
        0x20AC, 0,      0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
        0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0,      0x017D, 0,
        0,      0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
        0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0,      0x017E, 0x0178
    };
    return table[c - 0x80];
}

void append8BitGlyph(std::string& out, uint32_t cp) {
    if (cp == 0 || (cp < 0x20 && cp != '\n') || cp == 0x7F || (cp >= 0x80 && cp <= 0x9F)) {
        out.push_back('?');
    } else {
        appendUtf8(out, cp);
    }
}

TextReadResult decode8Bit(const std::string& raw, size_t start, bool cp1252, TextEncoding enc,
                          Lang lang) {
    TextReadResult r;
    r.doc.bytes = raw.size();
    r.doc.encoding = enc;
    std::string& out = r.doc.text;
    out.reserve(raw.size());
    for (size_t i = start; i < raw.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(raw[i]);
        if (c == '\r') {
            out.push_back('\n');
            if (i + 1 < raw.size() && raw[i + 1] == '\n') ++i;
            continue;
        }
        if (c == '\n') {
            out.push_back('\n');
            continue;
        }
        if (c == '\t') {
            out += "    ";
            continue;
        }
        if (c < 0x80) {
            append8BitGlyph(out, c);
            continue;
        }
        if (cp1252) {
            uint32_t cp = (c < 0xA0) ? cp1252High(c) : static_cast<uint32_t>(c);
            append8BitGlyph(out, cp);
        } else {
            // UTF-8 valido: preserva a sequencia original, neutralizando C1.
            size_t len = 0;
            uint32_t cp = 0;
            if (validUtf8Sequence(raw, i, len, cp)) {
                if (cp >= 0x80 && cp <= 0x9F) out.push_back('?');
                else out.append(raw, i, len);
                i += len - 1;
            } else {
                out.push_back('?');
            }
        }
    }
    (void)lang;
    r.ok = true;
    r.error = TextReadError::None;
    return r;
}

TextReadResult decodeUtf16(const std::string& raw, size_t start, bool little, TextEncoding enc,
                           Lang lang) {
    std::string out;
    out.reserve(raw.size() / 2);
    bool binaryNul = false;
    size_t count = 0;
    size_t controls = 0;
    auto readUnit = [&](size_t pos) -> uint16_t {
        unsigned char a = static_cast<unsigned char>(raw[pos]);
        unsigned char b = static_cast<unsigned char>(raw[pos + 1]);
        return little ? static_cast<uint16_t>(a | (b << 8)) : static_cast<uint16_t>((a << 8) | b);
    };
    size_t i = start;
    while (i + 1 < raw.size()) {
        uint16_t u = readUnit(i);
        i += 2;
        uint32_t cp = 0;
        if (u >= 0xD800 && u <= 0xDBFF) {
            if (i + 1 < raw.size()) {
                uint16_t u2 = readUnit(i);
                if (u2 >= 0xDC00 && u2 <= 0xDFFF) {
                    cp = 0x10000u + ((static_cast<uint32_t>(u) - 0xD800u) << 10) +
                         (static_cast<uint32_t>(u2) - 0xDC00u);
                    i += 2;
                } else {
                    cp = '?';
                }
            } else {
                cp = '?';
            }
        } else if (u >= 0xDC00 && u <= 0xDFFF) {
            cp = '?';
        } else {
            cp = u;
        }
        if (cp == 0) {
            binaryNul = true;
            continue;
        }
        ++count;
        if (cp == '\r') {
            if (i + 1 < raw.size() && readUnit(i) == '\n') i += 2;
            out.push_back('\n');
        } else if (cp == '\n') {
            out.push_back('\n');
        } else if (cp == '\t') {
            out += "    ";
        } else if (cp < 0x20 || cp == 0x7F || (cp >= 0x80 && cp <= 0x9F)) {
            out.push_back('?');
            ++controls;
        } else {
            appendUtf8(out, cp);
        }
    }
    if (i < raw.size()) out.push_back('?');
    if (binaryNul || (count > 0 && controls * 10 > count)) return binaryError(lang, raw.size());
    TextReadResult r;
    r.ok = true;
    r.error = TextReadError::None;
    r.doc.bytes = raw.size();
    r.doc.encoding = enc;
    r.doc.text = std::move(out);
    return r;
}

bool looksUtf16NoBom(const std::string& raw, bool& little) {
    if (raw.size() < 4) return false;
    size_t n = raw.size() < 4096 ? raw.size() : 4096;
    size_t pairs = n / 2;
    size_t evenNul = 0, oddNul = 0;
    for (size_t i = 0; i + 1 < n; i += 2) {
        if (raw[i] == '\0') ++evenNul;
        if (raw[i + 1] == '\0') ++oddNul;
    }
    if (oddNul >= 2 && oddNul * 2 >= pairs && evenNul == 0) {
        little = true;
        return true;
    }
    if (evenNul >= 2 && evenNul * 2 >= pairs && oddNul == 0) {
        little = false;
        return true;
    }
    return false;
}

}  // namespace

TextReadResult decodeTextBuffer(const std::string& raw, Lang lang) {
    if (raw.empty()) {
        TextReadResult r;
        r.ok = true;
        r.doc.bytes = 0;
        r.doc.encoding = TextEncoding::Utf8;
        return r;
    }
    if (raw.size() >= 3 && static_cast<unsigned char>(raw[0]) == 0xEF &&
        static_cast<unsigned char>(raw[1]) == 0xBB &&
        static_cast<unsigned char>(raw[2]) == 0xBF) {
        if (hasBinaryBytes8(raw, 3) || hasBinaryUtf8C1(raw, 3)) {
            return binaryError(lang, raw.size());
        }
        return decode8Bit(raw, 3, false, TextEncoding::Utf8Bom, lang);
    }
    if (raw.size() >= 2 && static_cast<unsigned char>(raw[0]) == 0xFF &&
        static_cast<unsigned char>(raw[1]) == 0xFE) {
        return decodeUtf16(raw, 2, true, TextEncoding::Utf16Le, lang);
    }
    if (raw.size() >= 2 && static_cast<unsigned char>(raw[0]) == 0xFE &&
        static_cast<unsigned char>(raw[1]) == 0xFF) {
        return decodeUtf16(raw, 2, false, TextEncoding::Utf16Be, lang);
    }

    bool little = true;
    if (looksUtf16NoBom(raw, little)) {
        return decodeUtf16(raw, 0, little,
                           little ? TextEncoding::Utf16Le : TextEncoding::Utf16Be, lang);
    }

    if (hasBinaryBytes8(raw, 0)) return binaryError(lang, raw.size());

    if (isValidUtf8(raw, 0)) {
        if (hasBinaryUtf8C1(raw, 0)) return binaryError(lang, raw.size());
        return decode8Bit(raw, 0, false, TextEncoding::Utf8, lang);
    }
    return decode8Bit(raw, 0, true, TextEncoding::Latin1, lang);
}

TextReadResult loadTextDocument(const std::string& path, Lang lang) {
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) {
        int err = errno;
        return decodeError(lang, TextReadError::Open, 0,
                           sysErr(lang, i18n::tr(lang, "Nao foi possivel abrir o arquivo",
                                                 "Could not open file"),
                                  err));
    }
    struct stat st;
    if (fstat(fd, &st) != 0) {
        int err = errno;
        close(fd);
        return decodeError(lang, TextReadError::Read, 0,
                           sysErr(lang, i18n::tr(lang, "Nao foi possivel ler o arquivo",
                                                 "Could not read file"),
                                  err));
    }
    if (!S_ISREG(st.st_mode)) {
        close(fd);
        return decodeError(lang, TextReadError::NotRegular, 0,
                           i18n::tr(lang, "Nao e um arquivo regular.",
                                    "Not a regular file."));
    }
    if (st.st_size > 0 &&
        static_cast<uint64_t>(st.st_size) > kMaxTextViewBytes) {
        close(fd);
        return decodeError(lang, TextReadError::TooLarge,
                           static_cast<uint64_t>(st.st_size),
                           i18n::tr(lang, "Arquivo grande demais para o leitor (limite de 16 MB).",
                                    "File too large for the viewer (16 MB limit)."));
    }
    std::string raw;
    if (st.st_size > 0) raw.reserve(static_cast<size_t>(st.st_size));
    char buf[65536];
    bool tooLarge = false;
    bool readError = false;
    int readErrno = 0;
    for (;;) {
        ssize_t n = read(fd, buf, sizeof(buf));
        if (n < 0) {
            if (errno == EINTR) continue;
            readError = true;
            readErrno = errno;
            break;
        }
        if (n == 0) break;
        raw.append(buf, static_cast<size_t>(n));
        if (raw.size() > kMaxTextViewBytes) {
            tooLarge = true;
            break;
        }
    }
    close(fd);
    if (tooLarge) {
        return decodeError(lang, TextReadError::TooLarge, raw.size(),
                           i18n::tr(lang, "Arquivo grande demais para o leitor (limite de 16 MB).",
                                    "File too large for the viewer (16 MB limit)."));
    }
    if (readError) {
        return decodeError(lang, TextReadError::Read, raw.size(),
                           sysErr(lang, i18n::tr(lang, "Nao foi possivel ler o arquivo",
                                                 "Could not read file"),
                                  readErrno));
    }
    return decodeTextBuffer(raw, lang);
}

std::vector<std::string> wrapTextDocument(const std::string& text, size_t width,
                                          bool* tooMany, size_t maxLines) {
    if (width < 1) width = 1;
    if (maxLines < 1) maxLines = 1;
    if (tooMany) *tooMany = false;
    std::vector<std::string> out;
    out.reserve(maxLines < 256 ? maxLines : 256);
    std::string line;
    size_t lineW = 0;
    bool truncated = false;
    auto pushLine = [&]() -> bool {
        if (out.size() >= maxLines) {
            truncated = true;
            return false;
        }
        out.push_back(line);
        line.clear();
        lineW = 0;
        return true;
    };
    size_t pos = 0;
    while (pos < text.size() && !truncated) {
        size_t next = pathutil::nextCharPos(text, pos);
        std::string glyph = text.substr(pos, next - pos);
        pos = next;
        if (glyph == "\n") {
            if (!pushLine()) break;
            continue;
        }
        if (lineW >= width) {
            if (glyph == " ") {
                if (!pushLine()) break;
                continue;
            }
            size_t sp = line.rfind(' ');
            if (sp != std::string::npos && sp > 0) {
                std::string rest = line.substr(sp + 1);
                line = line.substr(0, sp);
                if (!pushLine()) break;
                line = rest;
                lineW = pathutil::displayWidth(line);
            } else {
                if (!pushLine()) break;
            }
        }
        line += glyph;
        ++lineW;
    }
    if (!truncated) {
        if (!line.empty() || text.empty()) {
            if (out.size() >= maxLines) truncated = true;
            else out.push_back(line);
        }
        if (out.empty()) out.push_back(std::string());
    }
    if (tooMany) *tooMany = truncated;
    if (out.empty()) out.push_back(std::string());
    return out;
}
