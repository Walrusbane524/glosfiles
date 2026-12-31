// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 Guilherme de Menezes Furtado

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <limits>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <linux/input.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#include "../src/actions.hpp"
#include "../src/app.hpp"
#include "../src/canvas.hpp"
#include "../src/fsops.hpp"
#include "../src/input.hpp"
#include "../src/keyboard.hpp"
#include "../src/pathutil.hpp"
#include "../src/policy.hpp"
#include "../src/textview.hpp"
#include "../src/zipops.hpp"

namespace fs = std::filesystem;

static int g_checks = 0;
static int g_failures = 0;
static std::string g_current;

#define CHECK(cond)                                                                      \
    do {                                                                                 \
        ++g_checks;                                                                      \
        if (!(cond)) {                                                                   \
            ++g_failures;                                                                \
            std::cerr << "  FALHOU [" << g_current << "] " << __FILE__ << ":" << __LINE__ \
                      << ": " #cond "\n";                                                \
        }                                                                                \
    } while (0)

#define CHECK_EQ(a, b)                                                                          \
    do {                                                                                        \
        ++g_checks;                                                                             \
        auto _va = (a);                                                                         \
        auto _vb = (b);                                                                         \
        if (!(_va == _vb)) {                                                                    \
            ++g_failures;                                                                       \
            std::cerr << "  FALHOU [" << g_current << "] " << __FILE__ << ":" << __LINE__       \
                      << ": " #a " == " #b " (obtido: '" << _va << "', esperado: '" << _vb      \
                      << "')\n";                                                                \
        }                                                                                       \
    } while (0)

static std::ostream& operator<<(std::ostream& os, App::Mode m) {
    return os << static_cast<int>(m);
}

static void runTest(const std::string& name, void (*fn)()) {
    g_current = name;
    int before = g_failures;
    fn();
    std::cout << (g_failures == before ? "ok   " : "FALHA") << " " << name << "\n";
}

struct TempDir {
    std::string path;
    TempDir() {
        const char* env = std::getenv("TMPDIR");
        std::string base = (env && *env) ? env : "/tmp";
        if (base.back() == '/') base.pop_back();
        std::string templ = base + "/glosfiles-test-XXXXXX";
        std::vector<char> buf(templ.begin(), templ.end());
        buf.push_back('\0');
        char* p = mkdtemp(buf.data());
        if (!p) {
            std::perror("mkdtemp");
            std::exit(1);
        }
        path = p;
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

static void writeFile(const std::string& path, const std::string& content, mode_t mode = 0644) {
    fs::create_directories(fs::path(path).parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    out.close();
    chmod(path.c_str(), mode);
}

static std::string readFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::string s((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return s;
}

static bool pathExists(const std::string& path) {
    struct stat st;
    return lstat(path.c_str(), &st) == 0;
}

static bool isDirPath(const std::string& path) {
    struct stat st;
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

static void testPathutil() {
    using namespace pathutil;
    CHECK_EQ(normalizeAbsolute("/a//b/./c/../d", "/"), std::string("/a/b/d"));
    CHECK_EQ(normalizeAbsolute("x/y", "/base"), std::string("/base/x/y"));
    CHECK_EQ(normalizeAbsolute("../../..", "/base"), std::string("/"));
    CHECK_EQ(join("/", "a"), std::string("/a"));
    CHECK_EQ(join("/home/player", "roms"), std::string("/home/player/roms"));
    CHECK_EQ(parent("/a/b/c"), std::string("/a/b"));
    CHECK_EQ(parent("/a"), std::string("/"));
    CHECK_EQ(parent("/"), std::string("/"));
    CHECK_EQ(base("/a/b/c"), std::string("c"));
    CHECK_EQ(base("/"), std::string("/"));
    CHECK(isUnder("/home/player/roms", "/home/player"));
    CHECK(isUnder("/home/player", "/home/player"));
    CHECK(!isUnder("/home/player2", "/home/player"));
    CHECK(!isUnder("/etc", "/home/player"));
    CHECK(isUnder("/anything", "/"));
    CHECK_EQ(formatSize(0), std::string("0 B"));
    CHECK_EQ(formatSize(1024), std::string("1.0 KB"));
    CHECK_EQ(formatSize(1536), std::string("1.5 KB"));
    CHECK_EQ(formatSize(1024ULL * 1024 * 10), std::string("10 MB"));
    CHECK_EQ(displayWidth("ação"), static_cast<size_t>(4));
    CHECK_EQ(displayWidth("\xC0\x9B"), static_cast<size_t>(2));
    CHECK_EQ(displayWidth("\xE0\x80\x9B"), static_cast<size_t>(3));
    CHECK_EQ(displayWidth("\xED\xA0\x80"), static_cast<size_t>(3));
    CHECK_EQ(displayWidth("\xF4\x90\x80\x80"), static_cast<size_t>(4));
    CHECK_EQ(nextCharPos("\xE0\x80\x80" "abc", 0), static_cast<size_t>(1));
    CHECK_EQ(sliceColumns("\xE0\x80\x80" "abc", 0, 2), std::string("\xE0\x80"));
    CHECK_EQ(displayWidth(sliceColumns("\xE0\x80\x80" "abc", 0, 2)), static_cast<size_t>(2));
    CHECK_EQ(fitRight("abcdef", 4), std::string("abc~"));
    CHECK_EQ(fitLeft("abcdef", 4), std::string("...f"));
    CHECK_EQ(padRight("ab", 4), std::string("ab  "));
    CHECK_EQ(padLeft("ab", 4), std::string("  ab"));
    auto parts = parseColonList("/a:/b::/c");
    CHECK_EQ(parts.size(), static_cast<size_t>(3));
    CHECK_EQ(formatDate(0, true).size(), static_cast<size_t>(16));
}

static void testCanvas() {
    Canvas c(10, 3);
    c.text(0, 0, "abçd");
    c.text(0, 1, "x\ny", 0, 5);
    auto lines = c.plain();
    CHECK_EQ(pathutil::displayWidth(lines[0]), static_cast<size_t>(10));
    CHECK_EQ(lines[1][0], 'x');
    CHECK_EQ(lines[1][1], '?');
    CHECK_EQ(lines[1][2], 'y');
    c.fillRect(2, 2, 3, 1, '#', ST_RED | ST_INVERSE);
    lines = c.plain();
    CHECK_EQ(lines[2].substr(2, 3), std::string("###"));
    c.set(100, 100, 'z');  // fora dos limites, ignorado
    Canvas small(3, 1);
    small.text(0, 0, "abcdef", 0, 2);
    CHECK_EQ(small.plain()[0], std::string("ab "));
    Canvas ctrl(10, 2);
    ctrl.text(0, 0, "ok\xC2\x9B" "2J\xFF");
    CHECK_EQ(ctrl.plain()[0], std::string("ok?2J?    "));
    // Overlong, surrogate, fora de faixa e C0/C1 nao podem vazar bytes crus.
    Canvas bad(24, 1);
    bad.text(0, 0, "\xC0\x9B" "A" "\xE0\x80\x9B" "B" "\xED\xA0\x80" "C"
                      "\xF4\x90\x80\x80" "D" "\xC2\x9B" "E");
    std::string badLine = bad.plain()[0];
    for (unsigned char ch : badLine) {
        CHECK(ch < 0x80 && (ch >= 0x20 || ch == ' '));
    }
    CHECK(badLine.find("A") != std::string::npos);
    CHECK(badLine.find("B") != std::string::npos);
    CHECK(badLine.find("C") != std::string::npos);
    CHECK(badLine.find("D") != std::string::npos);
    CHECK(badLine.find("E") != std::string::npos);
    CHECK(bad.render(true).find("\xC0") == std::string::npos);
    std::string ansi = small.render(true);
    CHECK(ansi.find("\x1b[") == 0);
    Canvas col(4, 1);
    col.text(0, 0, "x", ST_RED);
    CHECK(col.render(true).find(";31") != std::string::npos);
    CHECK(col.render(false).find(";31") == std::string::npos);
}

static void testFsListingAndNames() {
    TempDir t;
    writeFile(t.path + "/zeta.txt", "z");
    writeFile(t.path + "/Alpha.txt", "a");
    writeFile(t.path + "/.hidden", "h");
    writeFile(t.path + "/dir/nested.txt", "nested");
    writeFile(t.path + "/dir/sub/x.txt", "x");
    CHECK_EQ(symlink("zeta.txt", (t.path + "/link").c_str()), 0);

    std::vector<DirEntry> entries;
    std::string err;
    CHECK(listDirectory(t.path, entries, err, false));
    CHECK_EQ(entries.size(), static_cast<size_t>(4));
    CHECK(entries[0].isDir);
    CHECK_EQ(entries[0].name, std::string("dir"));
    CHECK_EQ(entries[1].name, std::string("Alpha.txt"));
    CHECK_EQ(entries[2].name, std::string("link"));
    CHECK(entries[2].isSymlink);
    CHECK_EQ(entries[2].typeChar(), static_cast<unsigned char>('L'));
    CHECK_EQ(entries[3].name, std::string("zeta.txt"));
    CHECK(listDirectory(t.path, entries, err, true));
    CHECK_EQ(entries.size(), static_cast<size_t>(5));

    DirEntry de;
    CHECK(statEntry(t.path + "/dir", de, err));
    CHECK(de.isDir);
    CHECK_EQ(de.typeChar(), static_cast<unsigned char>('D'));
    CHECK(!statEntry(t.path + "/naoexiste", de, err));
    CHECK(err.find("nao") != std::string::npos || !err.empty());

    VolumeInfo vol;
    CHECK(statVolume(t.path, vol, err));
    CHECK(vol.ok);
    CHECK(vol.total > 0);
    CHECK(vol.freeAvail > 0);

    uint64_t sz = treeSize(t.path + "/dir", err);
    CHECK_EQ(sz, static_cast<uint64_t>(7));
    CHECK(!fsTypeAt(t.path).empty());
    CHECK(!mountIdentityAt(t.path).empty());
    CHECK_EQ(mountIdentityAt(t.path), mountIdentityAt(t.path + "/dir"));
    CHECK(mountTableContains("/"));
    CHECK(!mountTableContains("/caminho/que/nao/existe/montado"));

    CHECK(!validateName("", false, err));
    CHECK(!validateName(".", false, err));
    CHECK(!validateName("..", false, err));
    CHECK(!validateName("a/b", false, err));
    CHECK(!validateName(" comeco", false, err));
    CHECK(!validateName("fim ", false, err));
    CHECK(!validateName(std::string(256, 'a'), false, err));
    CHECK(!validateName("a\tb", false, err));
    CHECK(validateName("jogo legal (USA).zip", false, err));
    CHECK(!validateName("a:b", true, err));
    CHECK(!validateName("a?b", true, err));
    CHECK(!validateName("fim.", true, err));
    CHECK(validateName("a:b", false, err));
}

static void testFsCopyMoveRemove() {
    TempDir t;
    std::string src = t.path + "/src";
    std::string dst = t.path + "/dst";
    writeFile(src + "/a.txt", "conteudo-a", 0644);
    writeFile(src + "/sub/b.bin", std::string(100000, 'B'), 0751);
    CHECK_EQ(symlink("a.txt", (src + "/link_a").c_str()), 0);
    fs::create_directories(dst);

    std::string err;
    FsResult r = copyPath(src, dst + "/copia", false);
    CHECK(r.ok);
    CHECK_EQ(readFile(dst + "/copia/a.txt"), std::string("conteudo-a"));
    CHECK_EQ(readFile(dst + "/copia/sub/b.bin").size(), static_cast<size_t>(100000));
    struct stat st;
    CHECK(lstat((dst + "/copia/link_a").c_str(), &st) == 0 && S_ISLNK(st.st_mode));
    CHECK(lstat((dst + "/copia/sub/b.bin").c_str(), &st) == 0);
    CHECK((st.st_mode & 0111) != 0);

    r = copyPath(src, dst + "/copia", false);
    CHECK(!r.ok);
    CHECK(r.error.find("existe") != std::string::npos);
    r = copyPath(src, src + "/inside", false);
    CHECK(!r.ok);
    CHECK(r.error.find("dentro") != std::string::npos);
    // Destino dentro da origem via link simbolico tambem e recusado
    std::string linkSub = t.path + "/link_sub";
    CHECK_EQ(symlink((src + "/sub").c_str(), linkSub.c_str()), 0);
    r = copyPath(src, linkSub + "/copia", false);
    CHECK(!r.ok);
    CHECK(r.error.find("dentro") != std::string::npos);
    CHECK(!pathExists(src + "/sub/copia"));
    unlink(linkSub.c_str());
    r = copyPath(src + "/a.txt", src + "/a.txt", false);
    CHECK(!r.ok);

    // Sobrescrita de arquivo
    writeFile(dst + "/alvo.txt", "velho");
    r = copyPath(src + "/a.txt", dst + "/alvo.txt", false);
    CHECK(!r.ok);
    r = copyPath(src + "/a.txt", dst + "/alvo.txt", true);
    CHECK(r.ok);
    CHECK_EQ(readFile(dst + "/alvo.txt"), std::string("conteudo-a"));

    // Cancelamento de arquivo grande deixa temporario
    std::string big = t.path + "/big.bin";
    writeFile(big, std::string(400000, 'Z'));
    bool cancel = false;
    OpCallbacks cb;
    cb.progress = [&](uint64_t done, uint64_t, const std::string&) {
        if (done > 0) cancel = true;
    };
    cb.cancelled = [&]() { return cancel; };
    r = copyPath(big, dst + "/big_copia.bin", false, cb);
    CHECK(!r.ok);
    CHECK(r.cancelled);
    CHECK(!pathExists(dst + "/big_copia.bin"));
    std::vector<DirEntry> de;
    CHECK(listDirectory(dst, de, err, true));
    bool leftover = false;
    for (const auto& e : de) {
        if (e.name.find("glosfiles") != std::string::npos) leftover = true;
    }
    CHECK(!leftover);

    // Nome longo perto do limite de 255 bytes: o temporario tem nome curto e a copia funciona
    {
        std::string longName(240, 'n');
        writeFile(t.path + "/orig_" + longName, "longo");
        r = copyPath(t.path + "/orig_" + longName, dst + "/" + longName, false);
        CHECK(r.ok);
        CHECK_EQ(readFile(dst + "/" + longName), std::string("longo"));
        std::string longLink(235, 'l');
        CHECK_EQ(symlink("alvo.txt", (t.path + "/" + longLink).c_str()), 0);
        r = copyPath(t.path + "/" + longLink, dst + "/" + longLink, false);
        CHECK(r.ok);
        CHECK(lstat((dst + "/" + longLink).c_str(), &st) == 0 && S_ISLNK(st.st_mode));
        std::vector<DirEntry> leftovers;
        CHECK(listDirectory(dst, leftovers, err, true));
        for (const auto& le : leftovers) {
            CHECK(le.name.find(".glosfiles-") == std::string::npos);
        }
    }

    // Cancelamento de pasta remove o que ja foi criado
    cancel = true;
    r = copyPath(src, dst + "/cancela_dir", false, cb);
    CHECK(!r.ok);
    CHECK(r.cancelled);
    CHECK(!pathExists(dst + "/cancela_dir"));

    // Espaco insuficiente: arquivo esparso gigante falha antes de copiar
    std::string sparse = t.path + "/sparse.bin";
    {
        int fd = open(sparse.c_str(), O_RDWR | O_CREAT | O_TRUNC, 0644);
        CHECK(fd >= 0);
        if (fd >= 0) {
            CHECK_EQ(truncate(sparse.c_str(), static_cast<off_t>(1LL << 42)), 0);
            close(fd);
        }
    }
    r = copyPath(sparse, dst + "/sparse_copia.bin", false);
    CHECK(!r.ok);
    CHECK(r.error.find("Espaco insuficiente") != std::string::npos);
    CHECK(!pathExists(dst + "/sparse_copia.bin"));
    unlink(sparse.c_str());

    // Mover (rename) e sobrescrita
    writeFile(t.path + "/mover.txt", "mover");
    r = movePath(t.path + "/mover.txt", t.path + "/movido.txt", false);
    CHECK(r.ok);
    CHECK(!pathExists(t.path + "/mover.txt"));
    CHECK_EQ(readFile(t.path + "/movido.txt"), std::string("mover"));
    writeFile(t.path + "/outro.txt", "outro");
    r = movePath(t.path + "/outro.txt", t.path + "/movido.txt", false);
    CHECK(!r.ok);
    r = movePath(t.path + "/outro.txt", t.path + "/movido.txt", true);
    CHECK(r.ok);
    CHECK_EQ(readFile(t.path + "/movido.txt"), std::string("outro"));

    // Mover forcando copiar+apagar (simula EXDEV)
    writeFile(t.path + "/cross_src.txt", "cross");
    r = movePath(t.path + "/cross_src.txt", t.path + "/cross_dst.txt", false, OpCallbacks(), true);
    CHECK(r.ok);
    CHECK(!pathExists(t.path + "/cross_src.txt"));
    CHECK_EQ(readFile(t.path + "/cross_dst.txt"), std::string("cross"));

    // Mover com substituicao entre volumes: cancelar na finalizacao nao pode
    // apagar o destino antigo nem o novo; os dois lados ficam como estavam.
    {
        writeFile(t.path + "/ov_src.txt", "novo");
        writeFile(t.path + "/ov_dst.txt", "antigo");
        bool armed = false;
        int armedChecks = 0;
        int finalProgress = 0;
        OpCallbacks ocb;
        ocb.progress = [&](uint64_t done, uint64_t total, const std::string&) {
            if (total > 0 && done >= total) {
                ++finalProgress;
                if (finalProgress >= 2) armed = true;
            }
        };
        ocb.cancelled = [&]() {
            if (!armed) return false;
            return ++armedChecks >= 1;
        };
        r = movePath(t.path + "/ov_src.txt", t.path + "/ov_dst.txt", true, ocb, true);
        CHECK(!r.ok);
        CHECK(r.cancelled);
        CHECK_EQ(readFile(t.path + "/ov_src.txt"), std::string("novo"));
        CHECK_EQ(readFile(t.path + "/ov_dst.txt"), std::string("antigo"));
        std::vector<DirEntry> leftovers;
        CHECK(listDirectory(t.path, leftovers, err, true));
        for (const auto& e : leftovers) {
            CHECK(e.name.find(".glosfiles-old-") == std::string::npos);
        }
    }

    // Mover pasta forcando fallback
    r = movePath(src, t.path + "/src_movida", false, OpCallbacks(), true);
    CHECK(r.ok);
    CHECK(!pathExists(src));
    CHECK_EQ(readFile(t.path + "/src_movida/a.txt"), std::string("conteudo-a"));

    // rename e mkdir
    r = createDirectory(t.path + "/nova");
    CHECK(r.ok);
    CHECK(isDirPath(t.path + "/nova"));
    r = createDirectory(t.path + "/nova");
    CHECK(!r.ok);
    r = renamePath(t.path + "/nova", t.path + "/renomeada");
    CHECK(r.ok);
    CHECK(isDirPath(t.path + "/renomeada"));
    writeFile(t.path + "/renomeada/arquivo", "x");
    writeFile(t.path + "/ja_existe", "y");
    r = renamePath(t.path + "/renomeada/arquivo", t.path + "/ja_existe");
    CHECK(!r.ok);
    // Renomear para outro nome que ja e hardlink do mesmo arquivo nao pode fingir sucesso
    writeFile(t.path + "/hl_a.txt", "h");
    CHECK_EQ(link((t.path + "/hl_a.txt").c_str(), (t.path + "/hl_b.txt").c_str()), 0);
    r = renamePath(t.path + "/hl_a.txt", t.path + "/hl_b.txt");
    CHECK(!r.ok);
    CHECK(pathExists(t.path + "/hl_a.txt"));
    CHECK_EQ(readFile(t.path + "/hl_a.txt"), std::string("h"));
    CHECK(removePath(t.path + "/hl_a.txt").ok);

    // remover arquivo, symlink (nao segue), pasta recursiva
    CHECK(removePath(t.path + "/ja_existe").ok);
    CHECK(!pathExists(t.path + "/ja_existe"));
    CHECK(removePath(t.path + "/renomeada").ok);
    CHECK(!pathExists(t.path + "/renomeada"));
    CHECK(!removePath(t.path + "/nao_existe").ok);
    CHECK(!removePath("/").ok);

    // Recusar arvore profunda demais nao pode apagar parte dela
    std::string deep = t.path + "/deep";
    std::string cur = deep;
    CHECK_EQ(mkdir(deep.c_str(), 0755), 0);
    for (int i = 0; i < 66; ++i) {
        cur += "/d";
        if (mkdir(cur.c_str(), 0755) != 0) {
            CHECK(false);
            break;
        }
    }
    writeFile(cur + "/f.txt", "fundo");
    r = removePath(deep);
    CHECK(!r.ok);
    CHECK(r.error.find("profunda") != std::string::npos);
    CHECK(isDirPath(deep));
    CHECK_EQ(readFile(cur + "/f.txt"), std::string("fundo"));
}

struct ReaddirHookGuard {
    explicit ReaddirHookGuard(fsops_test::ReaddirErrorHook h) {
        fsops_test::setReaddirErrorHook(h);
    }
    ~ReaddirHookGuard() { fsops_test::setReaddirErrorHook(nullptr); }
    ReaddirHookGuard(const ReaddirHookGuard&) = delete;
    ReaddirHookGuard& operator=(const ReaddirHookGuard&) = delete;
};

struct MountHookGuard {
    explicit MountHookGuard(fsops_test::MountIdentityHook h) {
        fsops_test::setMountIdentityHook(h);
    }
    ~MountHookGuard() { fsops_test::setMountIdentityHook(nullptr); }
    MountHookGuard(const MountHookGuard&) = delete;
    MountHookGuard& operator=(const MountHookGuard&) = delete;
};

static std::string g_mountChangePrefix;
static bool g_mountSwapped = false;
static std::string mountSwapHook(const char* path) {
    std::string p(path ? path : "");
    if (g_mountSwapped && !g_mountChangePrefix.empty() &&
        p.compare(0, g_mountChangePrefix.size(), g_mountChangePrefix) == 0) {
        return "new-mount";
    }
    return "old-mount";
}

// O cartao TF-2 e trocado no meio de copia/movida: a operacao tem que abortar
// sem continuar lendo/escrevendo no cartao novo nem apagar seus arquivos.
static void testFsMountChange() {
    {
        TempDir t;
        std::string src = t.path + "/tf2/rom.bin";
        std::string dstDir = t.path + "/home";
        writeFile(src, std::string(200000, 'x'));
        fs::create_directories(dstDir);
        g_mountChangePrefix = t.path + "/tf2";
        g_mountSwapped = false;
        MountHookGuard guard(mountSwapHook);
        OpCallbacks cb;
        cb.progress = [&](uint64_t done, uint64_t, const std::string&) {
            if (done > 0) g_mountSwapped = true;
        };
        cb.cancelled = [&]() { return false; };
        FsResult r = movePath(src, dstDir + "/rom.bin", false, cb, true);
        CHECK(!r.ok);
        CHECK(r.error.find("TF-2 alterado") != std::string::npos);
        CHECK(pathExists(src));
        CHECK_EQ(readFile(src).size(), static_cast<size_t>(200000));
        CHECK(!pathExists(dstDir + "/rom.bin"));
        std::vector<DirEntry> left;
        std::string err;
        CHECK(listDirectory(dstDir, left, err, true));
        for (const auto& e : left) {
            CHECK(e.name.find(".glosfiles-") == std::string::npos);
        }
        g_mountSwapped = false;
    }
    {
        TempDir t;
        std::string src = t.path + "/tf2/pasta";
        std::string dst = t.path + "/cartao2/nova";
        writeFile(src + "/a.txt", "aaa");
        writeFile(src + "/b.txt", "bbb");
        fs::create_directories(t.path + "/cartao2");
        g_mountChangePrefix = t.path + "/cartao2";
        g_mountSwapped = false;
        MountHookGuard guard(mountSwapHook);
        OpCallbacks cb;
        cb.progress = [&](uint64_t done, uint64_t, const std::string&) {
            if (done > 0) g_mountSwapped = true;
        };
        cb.cancelled = [&]() { return false; };
        FsResult r = copyPath(src, dst, false, cb);
        CHECK(!r.ok);
        CHECK(r.error.find("TF-2 alterado") != std::string::npos);
        // A pasta criada no cartao de destino (que agora e outro) nao e apagada.
        CHECK(pathExists(dst));
        CHECK(pathExists(src + "/a.txt"));
        g_mountSwapped = false;
    }
}

static std::string g_hookPath;
static int g_hookHits = 0;
static int g_hookFailAt = -1;

static void armReaddirError(const std::string& path, int failAtHit) {
    g_hookPath = path;
    g_hookHits = 0;
    g_hookFailAt = failAtHit;
}

static int failNthReaddir(const char* path, int) {
    if (g_hookPath != path) return 0;
    ++g_hookHits;
    return g_hookHits == g_hookFailAt ? EIO : 0;
}

static int countEntriesRaw(const std::string& path) {
    DIR* d = opendir(path.c_str());
    if (!d) return -1;
    int n = 0;
    for (;;) {
        errno = 0;
        struct dirent* de = readdir(d);
        if (!de) break;
        if (std::strcmp(de->d_name, ".") == 0 || std::strcmp(de->d_name, "..") == 0) continue;
        ++n;
    }
    closedir(d);
    return n;
}

// Falha de I/O no meio da leitura de uma pasta nao pode fingir sucesso:
// listagem falha, copia/mover nao apagam a origem e apagar nao some pela metade.
static void testFsReaddirErrors() {
    TempDir t;
    std::string err;
    std::string dir = t.path + "/pasta";
    writeFile(dir + "/a.txt", "aaa");
    writeFile(dir + "/b.txt", "bbb");
    writeFile(dir + "/sub/c.txt", "ccc");
    const int n = countEntriesRaw(dir);
    CHECK_EQ(n, 3);

    // Listagem: erro no meio descarta o parcial e informa o erro.
    {
        armReaddirError(dir, 1);
        ReaddirHookGuard guard(failNthReaddir);
        std::vector<DirEntry> out;
        CHECK(!listDirectory(dir, out, err, true));
        CHECK(out.empty());
        CHECK(err.find("ler a pasta") != std::string::npos);
    }

    // Tamanho da arvore: erro no readdir falha em vez de subestimar.
    {
        armReaddirError(dir, 1);
        ReaddirHookGuard guard(failNthReaddir);
        err.clear();
        uint64_t sz = treeSize(dir, err);
        CHECK_EQ(sz, std::numeric_limits<uint64_t>::max());
        CHECK(err.find("ler a pasta") != std::string::npos);
    }

    // Copia: deixa ler a primeira entrada, falha na segunda; destino e limpo e origem fica intacta.
    {
        std::string dst = t.path + "/copia_falha";
        armReaddirError(dir, (n + 1) + 2);
        ReaddirHookGuard guard(failNthReaddir);
        FsResult r = copyPath(dir, dst, false);
        CHECK(!r.ok);
        CHECK(r.error.find("ler a pasta") != std::string::npos);
        CHECK(!pathExists(dst));
        CHECK_EQ(readFile(dir + "/a.txt"), std::string("aaa"));
        CHECK_EQ(readFile(dir + "/b.txt"), std::string("bbb"));
        CHECK_EQ(readFile(dir + "/sub/c.txt"), std::string("ccc"));
    }

    // Mover entre volumes (copiar+apagar): falha na copia mantem a origem inteira.
    {
        std::string dst = t.path + "/movida_falha";
        armReaddirError(dir, (n + 1) + 2);
        ReaddirHookGuard guard(failNthReaddir);
        FsResult r = movePath(dir, dst, false, OpCallbacks(), true);
        CHECK(!r.ok);
        CHECK(r.error.find("ler a pasta") != std::string::npos);
        CHECK(!pathExists(dst));
        CHECK(isDirPath(dir));
        CHECK_EQ(readFile(dir + "/a.txt"), std::string("aaa"));
        CHECK_EQ(readFile(dir + "/sub/c.txt"), std::string("ccc"));
    }

    // Apagar: erro na checagem de profundidade recusa sem remover nada.
    {
        std::string alvo = t.path + "/apagar_1";
        writeFile(alvo + "/x.txt", "x");
        writeFile(alvo + "/y.txt", "y");
        writeFile(alvo + "/sub/z.txt", "z");
        armReaddirError(alvo, 1);
        ReaddirHookGuard guard(failNthReaddir);
        FsResult r = removePath(alvo);
        CHECK(!r.ok);
        CHECK(r.error.find("ler a pasta") != std::string::npos);
        CHECK(isDirPath(alvo));
        CHECK(pathExists(alvo + "/x.txt"));
        CHECK(pathExists(alvo + "/y.txt"));
        CHECK(pathExists(alvo + "/sub/z.txt"));
    }

    // Apagar: erro na remocao para no meio, preserva o restante e nao apaga a pasta raiz.
    {
        std::string alvo = t.path + "/apagar_2";
        writeFile(alvo + "/x.txt", "x");
        writeFile(alvo + "/y.txt", "y");
        writeFile(alvo + "/sub/z.txt", "z");
        const int na = countEntriesRaw(alvo);
        CHECK_EQ(na, 3);
        armReaddirError(alvo, (na + 1) + 2);
        ReaddirHookGuard guard(failNthReaddir);
        FsResult r = removePath(alvo);
        CHECK(!r.ok);
        CHECK(r.error.find("ler a pasta") != std::string::npos);
        CHECK(isDirPath(alvo));
        CHECK(countEntriesRaw(alvo) >= 1);
    }

    // Renomear para hardlink do mesmo inode: se a leitura da pasta falhar, a
    // checagem conservadora recusa em vez de anunciar sucesso sem renomear.
    {
        std::string a = t.path + "/hl_a";
        std::string b = t.path + "/hl_b";
        writeFile(a, "h");
        CHECK_EQ(link(a.c_str(), b.c_str()), 0);
        armReaddirError(t.path, 1);
        {
            ReaddirHookGuard guard(failNthReaddir);
            FsResult r = renamePath(a, b);
            CHECK(!r.ok);
            CHECK(r.error.find("Ja existe") != std::string::npos);
            CHECK(pathExists(a));
            CHECK(pathExists(b));
        }
        CHECK(renamePath(a, t.path + "/hl_c").ok);
    }
}

static void testPolicy() {
    TempDir t;
    std::string root = t.path + "/home";
    std::string outside = t.path + "/fora";
    fs::create_directories(root + "/sub");
    fs::create_directories(outside);
    CHECK_EQ(symlink(outside.c_str(), (root + "/escape").c_str()), 0);

    bool mounted = false;
    Policy pol({root, "/media/external"}, [&](const std::string& mp) {
        return mp == "/media/external" ? mounted : true;
    });
    std::string reason;
    CHECK(pol.isWritable(root + "/novo.txt", reason));
    CHECK(pol.isWritable(root + "/sub/novo.txt", reason));
    CHECK(!pol.isWritable(root, reason));
    CHECK(!pol.isWritable(outside + "/x", reason));
    CHECK(reason.find("Somente leitura") != std::string::npos);
    CHECK(!pol.isWritable(root + "/escape/novo.txt", reason));
    CHECK(reason.find("fora") != std::string::npos || reason.find("Somente leitura") != std::string::npos);
    CHECK(!pol.isWritable("/media/external/roms/x", reason));
    CHECK(reason.find("TF-2") != std::string::npos);
    CHECK(!pol.isWritable("/etc/passwd", reason));
    CHECK(pol.rootsSummary().find(root) != std::string::npos);
}

static bool kbGoto(VirtualKeyboard& kb, const std::string& label) {
    for (int iter = 0; iter < 300; ++iter) {
        const auto& rows = kb.rows();
        int curR = kb.selRow();
        int curC = kb.selCol();
        if (curR >= 0 && curR < static_cast<int>(rows.size())) {
            const auto& row = rows[curR];
            if (curC >= 0 && curC < static_cast<int>(row.size()) && row[curC].label == label) {
                return true;
            }
        }
        int tr = -1, tc = -1;
        for (int r = 0; r < static_cast<int>(rows.size()) && tr < 0; ++r) {
            for (int c = 0; c < static_cast<int>(rows[r].size()); ++c) {
                if (rows[r][c].label == label) {
                    tr = r;
                    tc = c;
                    break;
                }
            }
        }
        if (tr < 0) return false;
        if (curR != tr) {
            if (curR < tr) kb.moveDown();
            else kb.moveUp();
        } else if (curC != tc) {
            if (curC < tc) kb.moveRight();
            else kb.moveLeft();
        }
    }
    return false;
}

static void testKeyboard() {
    VirtualKeyboard kb("abc");
    CHECK_EQ(kb.text(), std::string("abc"));
    CHECK_EQ(kb.caret(), static_cast<size_t>(3));
    CHECK(kbGoto(kb, "d"));
    CHECK(kb.activate() == KbResult::None);
    CHECK_EQ(kb.text(), std::string("abcd"));
    CHECK(kbGoto(kb, "APAGAR"));
    CHECK(kb.activate() == KbResult::None);
    CHECK_EQ(kb.text(), std::string("abc"));
    CHECK(kbGoto(kb, "SHIFT"));
    CHECK(kb.activate() == KbResult::None);
    CHECK(kb.shift());
    CHECK(kbGoto(kb, "A"));
    CHECK(kb.activate() == KbResult::None);
    CHECK_EQ(kb.text(), std::string("abcA"));
    CHECK(kbGoto(kb, "123"));
    CHECK(kb.activate() == KbResult::None);
    CHECK_EQ(kb.page(), 1);
    CHECK(kbGoto(kb, "!"));
    CHECK(kb.activate() == KbResult::None);
    CHECK_EQ(kb.text(), std::string("abcA!"));
    CHECK(kbGoto(kb, "LIMPAR"));
    CHECK(kb.activate() == KbResult::None);
    CHECK_EQ(kb.text(), std::string(""));
    CHECK(kbGoto(kb, "ABC"));
    CHECK(kb.activate() == KbResult::None);
    CHECK_EQ(kb.page(), 0);
    // Shift continua ligado depois de voltar; desliga para digitar minusculas.
    CHECK(kbGoto(kb, "SHIFT"));
    kb.activate();
    CHECK(!kb.shift());
    CHECK(kbGoto(kb, "a"));
    kb.activate();
    CHECK(kbGoto(kb, "b"));
    kb.activate();
    CHECK_EQ(kb.text(), std::string("ab"));
    CHECK(kbGoto(kb, "<"));
    kb.activate();
    CHECK_EQ(kb.caret(), static_cast<size_t>(1));
    CHECK(kbGoto(kb, "x"));
    kb.activate();
    CHECK_EQ(kb.text(), std::string("axb"));
    CHECK(kbGoto(kb, ">"));
    kb.activate();
    CHECK_EQ(kb.caret(), static_cast<size_t>(3));
    CHECK(kbGoto(kb, "OK"));
    CHECK(kb.activate() == KbResult::Submit);
    CHECK(kbGoto(kb, "CANCELAR"));
    CHECK(kb.activate() == KbResult::Cancel);

    VirtualKeyboard utf("aç");
    CHECK_EQ(utf.text().size(), static_cast<size_t>(3));
    CHECK(kbGoto(utf, "APAGAR"));
    utf.activate();
    CHECK_EQ(utf.text(), std::string("a"));
    CHECK(utf.caret() == 1);

    VirtualKeyboard space("");
    CHECK(kbGoto(space, "ESPACO"));
    space.activate();
    CHECK_EQ(space.text(), std::string(" "));
}

static void testGamepadDecoder() {
    std::vector<RawInputEvent> out;
    GamepadDecoder dec;
    dec.onEvent(EV_KEY, BTN_B, 1, out);
    CHECK_EQ(out.size(), static_cast<size_t>(1));
    CHECK(out[0].action == Action::Ok && out[0].pressed);
    out.clear();
    dec.onEvent(EV_KEY, BTN_B, 0, out);
    CHECK_EQ(out.size(), static_cast<size_t>(1));
    CHECK(out[0].action == Action::Ok && !out[0].pressed);
    out.clear();
    dec.onEvent(EV_KEY, BTN_A, 1, out);
    CHECK(!out.empty() && out[0].action == Action::Back && out[0].pressed);
    out.clear();
    dec.onEvent(EV_KEY, BTN_X, 1, out);
    CHECK(!out.empty() && out[0].action == Action::Copy);
    out.clear();
    dec.onEvent(EV_KEY, BTN_Y, 1, out);
    CHECK(!out.empty() && out[0].action == Action::Move);
    out.clear();
    dec.onEvent(EV_KEY, BTN_TL, 1, out);
    CHECK(!out.empty() && out[0].action == Action::PageUp);
    out.clear();
    dec.onEvent(EV_KEY, BTN_TR, 1, out);
    CHECK(!out.empty() && out[0].action == Action::PageDown);
    out.clear();
    dec.onEvent(EV_KEY, BTN_SELECT, 1, out);
    CHECK(!out.empty() && out[0].action == Action::Places);
    out.clear();
    dec.onEvent(EV_KEY, BTN_START, 1, out);
    CHECK(!out.empty() && out[0].action == Action::Menu);
    out.clear();
    dec.onEvent(EV_KEY, BTN_DPAD_UP, 1, out);
    CHECK(!out.empty() && out[0].action == Action::Up);
    out.clear();
    dec.onEvent(EV_KEY, BTN_DPAD_UP, 2, out);
    CHECK(out.empty());
    dec.onEvent(EV_KEY, KEY_A, 1, out);
    CHECK(out.empty());

    out.clear();
    GamepadDecoder swapped(true);
    swapped.onEvent(EV_KEY, BTN_A, 1, out);
    CHECK(!out.empty() && out[0].action == Action::Ok);
    out.clear();
    swapped.onEvent(EV_KEY, BTN_B, 1, out);
    CHECK(!out.empty() && out[0].action == Action::Back);

    // Stick analogico 0..255 (driver do R36S)
    out.clear();
    GamepadDecoder stick;
    stick.setAxisRange(ABS_X, 0, 255);
    stick.setAxisRange(ABS_Y, 0, 255);
    stick.onEvent(EV_ABS, ABS_X, 127, out);
    stick.onEvent(EV_ABS, ABS_Y, 127, out);
    CHECK(out.empty());
    stick.onEvent(EV_ABS, ABS_X, 255, out);
    CHECK(!out.empty() && out.back().action == Action::Right && out.back().pressed);
    out.clear();
    stick.onEvent(EV_ABS, ABS_X, 170, out);  // ainda acima da soltura (8000)
    CHECK(out.empty());
    stick.onEvent(EV_ABS, ABS_X, 127, out);
    CHECK(!out.empty() && out.back().action == Action::Right && !out.back().pressed);
    out.clear();
    stick.onEvent(EV_ABS, ABS_Y, 0, out);
    CHECK(!out.empty() && out.back().action == Action::Up && out.back().pressed);
    out.clear();
    stick.onEvent(EV_ABS, ABS_Y, 127, out);
    CHECK(!out.empty() && out.back().action == Action::Up && !out.back().pressed);

    out.clear();
    GamepadDecoder hat;
    hat.onEvent(EV_ABS, ABS_HAT0X, -1, out);
    CHECK(!out.empty() && out.back().action == Action::Left && out.back().pressed);
    out.clear();
    hat.onEvent(EV_ABS, ABS_HAT0X, 0, out);
    CHECK(!out.empty() && out.back().action == Action::Left && !out.back().pressed);

    // RepeatFilter
    RepeatFilter rf;
    out.clear();
    CHECK(!rf.active());
    auto a = rf.process({Action::Down, true}, 1000);
    CHECK_EQ(a.size(), static_cast<size_t>(1));
    CHECK(a[0] == Action::Down);
    CHECK(rf.active());
    CHECK(rf.tick(1349).empty());
    a = rf.tick(1350);
    CHECK_EQ(a.size(), static_cast<size_t>(1));
    CHECK(a[0] == Action::Down);
    CHECK(rf.tick(1409).empty());
    a = rf.tick(1410);
    CHECK_EQ(a.size(), static_cast<size_t>(1));
    a = rf.process({Action::Down, false}, 1420);
    CHECK(a.empty());
    CHECK(!rf.active());
    CHECK(rf.tick(2000).empty());
    // Repeticao acelera depois de 6 passos (60 ms -> 25 ms).
    rf.reset();
    CHECK(rf.process({Action::Down, true}, 10000).size() == 1);
    CHECK(rf.active());
    uint64_t t = 10350;
    for (int i = 0; i < RepeatFilter::kAccelAfter; ++i) {
        CHECK(rf.tick(t).size() == 1);
        CHECK(rf.tick(t + RepeatFilter::kRateMs - 1).empty());
        t += RepeatFilter::kRateMs;
    }
    CHECK(rf.tick(t).size() == 1);
    CHECK(rf.tick(t + RepeatFilter::kFastRateMs - 1).empty());
    CHECK(rf.tick(t + RepeatFilter::kFastRateMs).size() == 1);
    rf.process({Action::Down, false}, t + 100);
    CHECK(!rf.active());
    CHECK(rf.tick(t + 1000).empty());
    a = rf.process({Action::Ok, true}, 2000);
    CHECK_EQ(a.size(), static_cast<size_t>(1));
    CHECK(a[0] == Action::Ok);
    a = rf.process({Action::Ok, false}, 2001);
    CHECK(a.empty());
    // Duas fontes na mesma direcao: so solta quando as duas soltam
    a = rf.process({Action::Left, true}, 3000);
    CHECK_EQ(a.size(), static_cast<size_t>(1));
    a = rf.process({Action::Left, true}, 3010);
    CHECK(a.empty());
    a = rf.process({Action::Left, false}, 3020);
    CHECK(a.empty());
    a = rf.process({Action::Left, false}, 3030);
    CHECK(a.empty());
    CHECK(rf.tick(3400).empty());
    // Troca de direcao
    rf.reset();
    a = rf.process({Action::Up, true}, 5000);
    CHECK_EQ(a.size(), static_cast<size_t>(1));
    a = rf.process({Action::Right, true}, 5010);
    CHECK_EQ(a.size(), static_cast<size_t>(1));
    CHECK(a[0] == Action::Right);
    a = rf.process({Action::Right, false}, 5020);
    // Up ainda esta pressionado, entao volta a repetir Up
    CHECK_EQ(a.size(), static_cast<size_t>(1));
    CHECK(a[0] == Action::Up);
}

// ------------------------------------------------------------------ helpers App

static bool appGotoKey(App& app, const std::string& label) {
    for (int iter = 0; iter < 500; ++iter) {
        const auto& kb = app.keyboard();
        const auto& rows = kb.rows();
        int r = kb.selRow(), c = kb.selCol();
        if (r >= 0 && r < static_cast<int>(rows.size()) && c >= 0 &&
            c < static_cast<int>(rows[r].size()) && rows[r][c].label == label) {
            return true;
        }
        int tr = -1, tc = -1;
        for (int rr = 0; rr < static_cast<int>(rows.size()) && tr < 0; ++rr) {
            for (int cc = 0; cc < static_cast<int>(rows[rr].size()); ++cc) {
                if (rows[rr][cc].label == label) {
                    tr = rr;
                    tc = cc;
                    break;
                }
            }
        }
        if (tr < 0) return false;
        if (r != tr) {
            app.handle(r < tr ? Action::Down : Action::Up);
        } else if (c != tc) {
            app.handle(c < tc ? Action::Right : Action::Left);
        }
    }
    return false;
}

static void appType(App& app, const std::string& text) {
    for (char ch : text) {
        std::string label = (ch == ' ') ? "ESPACO" : std::string(1, ch);
        CHECK(appGotoKey(app, label));
        app.handle(Action::Ok);
    }
}

static bool appChooseMenu(App& app, const std::string& label) {
    const auto& labels = app.menuLabels();
    int idx = -1;
    for (int i = 0; i < static_cast<int>(labels.size()); ++i) {
        if (labels[i] == label) {
            idx = i;
            break;
        }
    }
    if (idx < 0) return false;
    for (int guard = 0; guard < 50; ++guard) {
        if (app.menuSelected() == idx) {
            app.handle(Action::Ok);
            return true;
        }
        if (app.menuSelected() < idx) app.handle(Action::Down);
        else app.handle(Action::Up);
    }
    return false;
}

static AppConfig baseCfg(const std::string& home, const std::string& other,
                         std::vector<std::string> roots, bool* mountedFlag = nullptr) {
    AppConfig cfg;
    cfg.home = home;
    cfg.writableRoots = std::move(roots);
    cfg.leftPath = home;
    cfg.rightPath = other;
    if (mountedFlag) {
        bool* m = mountedFlag;
        cfg.isMounted = [m](const std::string&) { return *m; };
    } else {
        cfg.isMounted = [](const std::string&) { return false; };
    }
    return cfg;
}

static void testAppNavigation() {
    TempDir t;
    std::string home = t.path + "/home";
    std::string other = t.path + "/other";
    writeFile(home + "/alpha_dir/inside.txt", "x");
    writeFile(home + "/beta.txt", "b");
    writeFile(home + "/.hidden", "h");
    writeFile(home + "/many/f00.txt", "0");
    for (int i = 1; i < 30; ++i) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "f%02d.txt", i);
        writeFile(home + "/many/" + buf, "x");
    }
    writeFile(home + "/roms/gba/game.gba", "rom");
    writeFile(home + "/.config/retroarch/saves/s.sav", "s");
    writeFile(home + "/.config/retroarch/states/st.bin", "st");
    writeFile(other + "/gamma.txt", "g");
    writeFile(other + "/zeta.txt", "z");
    bool mounted = false;
    App app(baseCfg(home, other, {home, other}, &mounted));
    app.setTerminalSize(80, 30);
    CHECK_EQ(app.panelPath(0), home);
    CHECK_EQ(app.panelPath(1), other);
    CHECK_EQ(app.panelEntries(0)[0].name, std::string("alpha_dir"));
    CHECK_EQ(app.panelSelected(0), 0);
    app.handle(Action::Right);
    CHECK_EQ(app.activePanel(), 1);
    app.handle(Action::Left);
    CHECK_EQ(app.activePanel(), 0);

    // Ok em arquivo de texto abre o leitor; Back volta ao painel; Ok em pasta entra.
    CHECK(app.selectByName(0, "beta.txt"));
    app.handle(Action::Ok);
    CHECK_EQ(app.mode(), App::Mode::Viewer);
    Canvas view(80, 30);
    app.draw(view);
    auto viewLines = view.plain();
    CHECK(viewLines[0].find("Leitor: beta.txt") != std::string::npos);
    CHECK(viewLines[1].find("b") != std::string::npos);
    app.handle(Action::Back);
    CHECK_EQ(app.mode(), App::Mode::Main);
    CHECK_EQ(app.panelPath(0), home);
    CHECK_EQ(app.selectedName(0), std::string("beta.txt"));
    CHECK(app.selectByName(0, "alpha_dir"));
    app.handle(Action::Ok);
    CHECK_EQ(app.panelPath(0), home + "/alpha_dir");
    CHECK(app.panelEntries(0).size() == 1);
    app.handle(Action::Back);
    CHECK_EQ(app.panelPath(0), home);
    CHECK_EQ(app.selectedName(0), std::string("alpha_dir"));

    // Paginacao e rolagem
    CHECK(app.selectByName(0, "many"));
    app.handle(Action::Ok);
    CHECK_EQ(app.panelPath(0), home + "/many");
    CHECK_EQ(app.panelSelected(0), 0);
    app.handle(Action::PageDown);
    CHECK_EQ(app.panelSelected(0), 24);
    app.handle(Action::PageDown);
    CHECK_EQ(app.panelSelected(0), 29);
    app.handle(Action::PageUp);
    CHECK_EQ(app.panelSelected(0), 5);
    Canvas c(80, 30);
    app.draw(c);
    auto lines = c.plain();
    CHECK(lines[3].find("f05.txt") != std::string::npos);
    app.handle(Action::Back);

    // Mostrar ocultos
    app.handle(Action::Menu);
    CHECK(app.mode() == App::Mode::Menu);
    CHECK(appChooseMenu(app, "Mostrar ocultos: nao"));
    CHECK(app.mode() == App::Mode::Main);
    bool foundHidden = false;
    for (const auto& e : app.panelEntries(0)) {
        if (e.name == ".hidden") foundHidden = true;
    }
    CHECK(foundHidden);

    // Locais
    app.handle(Action::Places);
    CHECK(app.mode() == App::Mode::Menu);
    auto labels = app.menuLabels();
    bool hasTf2 = false;
    for (const auto& l : labels) {
        if (l == "Cartao TF-2") hasTf2 = true;
    }
    CHECK(!hasTf2);
    CHECK(appChooseMenu(app, "ROMs (HOME)"));
    CHECK_EQ(app.panelPath(0), home + "/roms");
    CHECK(app.panelEntries(0).size() == 1);
    mounted = true;
    app.handle(Action::Places);
    CHECK(app.mode() == App::Mode::Menu);
    labels = app.menuLabels();
    hasTf2 = false;
    for (const auto& l : labels) {
        if (l == "Cartao TF-2") hasTf2 = true;
    }
    CHECK(hasTf2);
    CHECK(appChooseMenu(app, "Saves (RetroArch)"));
    CHECK_EQ(app.panelPath(0), home + "/.config/retroarch/saves");
    app.handle(Action::Places);
    CHECK(appChooseMenu(app, "Estados (RetroArch)"));
    CHECK_EQ(app.panelPath(0), home + "/.config/retroarch/states");
    app.handle(Action::Places);
    CHECK(appChooseMenu(app, "Home"));
    CHECK_EQ(app.panelPath(0), home);
    app.handle(Action::Places);
    CHECK(appChooseMenu(app, "Raiz (somente leitura)"));
    CHECK_EQ(app.panelPath(0), std::string("/"));
}

static void testAppCopyDirectory() {
    TempDir t;
    std::string home = t.path + "/home";
    std::string other = t.path + "/other";
    writeFile(home + "/dir/a.txt", "A");
    writeFile(home + "/dir/sub/b.txt", "B");
    writeFile(other + "/keep.txt", "k");
    App app(baseCfg(home, other, {home, other}));
    app.setTerminalSize(80, 30);
    CHECK(app.selectByName(0, "dir"));
    app.handle(Action::Copy);
    CHECK_EQ(app.mode(), App::Mode::Main);
    CHECK_EQ(readFile(other + "/dir/a.txt"), std::string("A"));
    CHECK_EQ(readFile(other + "/dir/sub/b.txt"), std::string("B"));

    writeFile(home + "/dir/a.txt", "A2");
    CHECK(app.selectByName(0, "dir"));
    app.handle(Action::Copy);
    CHECK_EQ(app.mode(), App::Mode::Message);
    CHECK_EQ(app.messageTitle(), std::string("Copiar"));
    app.handle(Action::Ok);
    CHECK_EQ(app.mode(), App::Mode::Main);
    CHECK_EQ(readFile(other + "/dir/a.txt"), std::string("A"));
}

static void testAppMoveDeleteRename() {
    TempDir t;
    std::string home = t.path + "/home";
    std::string other = t.path + "/other";
    writeFile(home + "/move.txt", "m");
    writeFile(home + "/del.txt", "d");
    writeFile(home + "/deldir/x.txt", "x");
    writeFile(home + "/old.txt", "r");
    writeFile(home + "/target.txt", "t");
    writeFile(other + "/keep.txt", "k");
    App app(baseCfg(home, other, {home, other}));
    app.setTerminalSize(80, 30);

    // Mover
    CHECK(app.selectByName(0, "move.txt"));
    app.handle(Action::Move);
    CHECK_EQ(app.mode(), App::Mode::Main);
    CHECK(!pathExists(home + "/move.txt"));
    CHECK_EQ(readFile(other + "/move.txt"), std::string("m"));
    CHECK(app.message().find("Movido") != std::string::npos);

    // Apagar arquivo: menu > Apagar > confirmacao com Cancelar padrao
    CHECK(app.selectByName(0, "del.txt"));
    app.handle(Action::Menu);
    CHECK(appChooseMenu(app, "Apagar"));
    CHECK_EQ(app.mode(), App::Mode::Confirm);
    CHECK_EQ(app.confirmButtons()[1], std::string("Apagar"));
    CHECK_EQ(app.confirmSelected(), 0);
    app.handle(Action::Ok);  // Cancelar
    CHECK_EQ(app.mode(), App::Mode::Main);
    CHECK(pathExists(home + "/del.txt"));
    app.handle(Action::Menu);
    CHECK(appChooseMenu(app, "Apagar"));
    app.handle(Action::Right);
    app.handle(Action::Ok);
    CHECK_EQ(app.mode(), App::Mode::Main);
    CHECK(!pathExists(home + "/del.txt"));
    CHECK(app.message().find("Apagado") != std::string::npos);

    // Apagar pasta recursiva
    CHECK(app.selectByName(0, "deldir"));
    app.handle(Action::Menu);
    CHECK(appChooseMenu(app, "Apagar"));
    app.handle(Action::Right);
    app.handle(Action::Ok);
    CHECK(!pathExists(home + "/deldir"));

    // Renomear
    CHECK(app.selectByName(0, "old.txt"));
    app.handle(Action::Menu);
    CHECK(appChooseMenu(app, "Renomear"));
    CHECK_EQ(app.mode(), App::Mode::Keyboard);
    CHECK_EQ(app.keyboard().text(), std::string("old.txt"));
    CHECK(appGotoKey(app, "LIMPAR"));
    app.handle(Action::Ok);
    CHECK_EQ(app.keyboard().text(), std::string(""));
    appType(app, "novo.txt");
    CHECK_EQ(app.keyboard().text(), std::string("novo.txt"));
    CHECK(appGotoKey(app, "OK"));
    app.handle(Action::Ok);
    CHECK_EQ(app.mode(), App::Mode::Main);
    CHECK(!pathExists(home + "/old.txt"));
    CHECK_EQ(readFile(home + "/novo.txt"), std::string("r"));
    CHECK(app.message().find("Renomeado") != std::string::npos);

    // Renomear para vazio: erro fica no teclado
    CHECK(app.selectByName(0, "target.txt"));
    app.handle(Action::Menu);
    CHECK(appChooseMenu(app, "Renomear"));
    CHECK(appGotoKey(app, "LIMPAR"));
    app.handle(Action::Ok);
    CHECK(appGotoKey(app, "OK"));
    app.handle(Action::Ok);
    CHECK_EQ(app.mode(), App::Mode::Keyboard);
    CHECK(!app.keyboardError().empty());
    app.handle(Action::Back);
    CHECK_EQ(app.mode(), App::Mode::Main);
    CHECK(pathExists(home + "/target.txt"));

    // Nova pasta
    app.handle(Action::Menu);
    CHECK(appChooseMenu(app, "Nova pasta"));
    CHECK_EQ(app.mode(), App::Mode::Keyboard);
    CHECK_EQ(app.keyboard().text(), std::string(""));
    CHECK(appGotoKey(app, "OK"));
    app.handle(Action::Ok);
    CHECK_EQ(app.mode(), App::Mode::Keyboard);
    CHECK(!app.keyboardError().empty());
    appType(app, "minha pasta");
    CHECK(appGotoKey(app, "OK"));
    app.handle(Action::Ok);
    CHECK_EQ(app.mode(), App::Mode::Main);
    CHECK(isDirPath(home + "/minha pasta"));
    CHECK(app.message().find("Pasta criada") != std::string::npos);
}

static void testAppErrorsAndLimits() {
    TempDir t;
    std::string home = t.path + "/home";
    std::string other = t.path + "/other";
    std::string readonly = t.path + "/readonly";
    writeFile(home + "/file.txt", "x");
    writeFile(other + "/keep.txt", "k");
    writeFile(readonly + "/k.txt", "k");

    // Destino fora das raizes gravaveis
    {
        App app(baseCfg(home, readonly, {home}));
        app.setTerminalSize(80, 30);
        CHECK(app.selectByName(0, "file.txt"));
        app.handle(Action::Copy);
        CHECK_EQ(app.mode(), App::Mode::Message);
        CHECK_EQ(app.messageTitle(), std::string("Operacao nao permitida"));
        CHECK(!pathExists(readonly + "/file.txt"));
        app.handle(Action::Ok);
        app.handle(Action::Move);
        CHECK_EQ(app.mode(), App::Mode::Message);
        CHECK(pathExists(home + "/file.txt"));
        CHECK(!pathExists(readonly + "/file.txt"));
    }
    // Origem e destino iguais (mesma pasta nos dois paineis)
    {
        App app(baseCfg(home, home, {home}));
        app.setTerminalSize(80, 30);
        CHECK(app.selectByName(0, "file.txt"));
        app.handle(Action::Copy);
        CHECK_EQ(app.mode(), App::Mode::Main);
        CHECK(app.message().find("iguais") != std::string::npos);
        CHECK_EQ(readFile(home + "/file.txt"), std::string("x"));
    }
    // Espaco insuficiente
    {
        std::string sparse = home + "/sparse.bin";
        int fd = open(sparse.c_str(), O_RDWR | O_CREAT | O_TRUNC, 0644);
        CHECK(fd >= 0);
        if (fd >= 0) {
            CHECK_EQ(truncate(sparse.c_str(), static_cast<off_t>(1LL << 42)), 0);
            close(fd);
        }
        App app(baseCfg(home, other, {home, other}));
        app.setTerminalSize(80, 30);
        CHECK(app.selectByName(0, "sparse.bin"));
        app.handle(Action::Copy);
        CHECK_EQ(app.mode(), App::Mode::Message);
        CHECK_EQ(app.messageTitle(), std::string("Espaco insuficiente"));
        CHECK(!pathExists(other + "/sparse.bin"));
        app.handle(Action::Ok);
        unlink(sparse.c_str());
    }
}

static void testAppDraw() {
    TempDir t;
    std::string home = t.path + "/home";
    std::string other = t.path + "/other";
    writeFile(home + "/arquivo.txt", "conteudo");
    writeFile(home + "/pasta/um.txt", "1");
    writeFile(home + "/" + std::string(90, 'm'), "nome comprido");
    writeFile(other + "/outro.txt", "2");
    App app(baseCfg(home, other, {home, other}));
    app.setTerminalSize(80, 30);
    Canvas c(80, 30);
    app.draw(c);
    auto lines = c.plain();
    CHECK_EQ(lines.size(), static_cast<size_t>(30));
    for (const auto& l : lines) CHECK_EQ(pathutil::displayWidth(l), static_cast<size_t>(80));
    std::string all;
    for (const auto& l : lines) all += l + "\n";
    CHECK(all.find("Explorador R36S") != std::string::npos);
    CHECK(all.find("Nome") != std::string::npos);
    CHECK(all.find("Tam") != std::string::npos);
    CHECK(all.find("Data") != std::string::npos);
    CHECK(all.find("A Abrir") != std::string::npos);
    CHECK(all.find("arquivo.txt") != std::string::npos);

    // Tela menor (fallback 60x20)
    app.setTerminalSize(60, 20);
    Canvas small(60, 20);
    app.draw(small);
    auto slines = small.plain();
    CHECK_EQ(slines.size(), static_cast<size_t>(20));
    for (const auto& l : slines) CHECK_EQ(pathutil::displayWidth(l), static_cast<size_t>(60));
    app.setTerminalSize(80, 30);

    app.handle(Action::Menu);
    Canvas m(80, 30);
    app.draw(m);
    lines = m.plain();
    std::string mall;
    for (const auto& l : lines) mall += l + "\n";
    CHECK(mall.find("Menu") != std::string::npos);
    CHECK(mall.find("Apagar") != std::string::npos);
    CHECK(mall.find("Sair") != std::string::npos);
    app.handle(Action::Back);

    CHECK(app.selectByName(0, "arquivo.txt"));
    app.handle(Action::Menu);
    CHECK(appChooseMenu(app, "Renomear"));
    Canvas k(80, 30);
    app.draw(k);
    lines = k.plain();
    std::string kall;
    for (const auto& l : lines) kall += l + "\n";
    CHECK(kall.find("Renomear") != std::string::npos);
    CHECK(kall.find("LIMPAR") != std::string::npos);
    CHECK(kall.find("CANCELAR") != std::string::npos);
    for (const auto& l : lines) CHECK_EQ(pathutil::displayWidth(l), static_cast<size_t>(80));

    app.handle(Action::Back);
    CHECK(app.selectByName(0, "arquivo.txt"));
    app.handle(Action::Menu);
    CHECK(appChooseMenu(app, "Apagar"));
    Canvas cf(80, 30);
    app.draw(cf);
    lines = cf.plain();
    std::string call;
    for (const auto& l : lines) call += l + "\n";
    CHECK(call.find("Cancelar") != std::string::npos);
    CHECK(call.find("Apagar") != std::string::npos);
    app.handle(Action::Back);
    app.handle(Action::Menu);
    CHECK(appChooseMenu(app, "Ajuda"));
    CHECK_EQ(app.mode(), App::Mode::Message);
    Canvas hp(80, 30);
    app.draw(hp);
    lines = hp.plain();
    std::string hall;
    for (const auto& l : lines) hall += l + "\n";
    CHECK(hall.find("Ajuda") != std::string::npos);
    CHECK(hall.find("Controle") != std::string::npos);
    app.handle(Action::Ok);  // fecha ajuda

    // Teclado virtual com nome maior que o campo: o cursor '|' continua visivel
    CHECK(app.selectByName(0, std::string(90, 'm')));
    app.handle(Action::Menu);
    CHECK(appChooseMenu(app, "Renomear"));
    CHECK_EQ(app.mode(), App::Mode::Keyboard);
    Canvas kl(80, 30);
    app.draw(kl);
    lines = kl.plain();
    CHECK(lines[11].find('|') != std::string::npos);
    CHECK_EQ(pathutil::displayWidth(lines[11]), static_cast<size_t>(80));
    app.handle(Action::Back);
    CHECK_EQ(app.mode(), App::Mode::Main);
}

static void testAppProgressHook() {
    TempDir t;
    std::string home = t.path + "/home";
    std::string other = t.path + "/other";
    writeFile(home + "/grande.bin", std::string(300000, 'Q'));
    writeFile(other + "/keep.txt", "k");
    App app(baseCfg(home, other, {home, other}));
    app.setTerminalSize(80, 30);
    int paintCount = 0;
    bool sawProgress = false;
    app.setHooks(
        [&]() {
            ++paintCount;
            if (app.progressActive()) sawProgress = true;
        },
        []() { return false; });
    CHECK(app.selectByName(0, "grande.bin"));
    app.handle(Action::Copy);
    CHECK_EQ(app.mode(), App::Mode::Main);
    CHECK(pathExists(other + "/grande.bin"));
    CHECK(sawProgress);
    CHECK(paintCount >= 1);
}

static void testAppFileCopyOverwrite() {
    TempDir t;
    std::string home = t.path + "/home";
    std::string other = t.path + "/other";
    writeFile(home + "/file.txt", "hello");
    writeFile(home + "/exist.txt", "old");
    writeFile(other + "/exist.txt", "keep");
    writeFile(other + "/keep.txt", "k");
    writeFile(home + "/pasta_alvo.txt", "sou arquivo");
    fs::create_directories(other + "/pasta_alvo.txt");
    App app(baseCfg(home, other, {home, other}));
    app.setTerminalSize(80, 30);

    CHECK(app.selectByName(0, "file.txt"));
    app.handle(Action::Copy);
    CHECK_EQ(app.mode(), App::Mode::Main);
    CHECK_EQ(readFile(other + "/file.txt"), std::string("hello"));
    CHECK(pathExists(home + "/file.txt"));
    CHECK(app.message().find("Copiado") != std::string::npos);

    // Sobrescrita pede confirmacao; Cancelar e o padrao
    CHECK(app.selectByName(0, "exist.txt"));
    app.handle(Action::Copy);
    CHECK_EQ(app.mode(), App::Mode::Confirm);
    CHECK_EQ(app.confirmButtons().size(), static_cast<size_t>(2));
    CHECK_EQ(app.confirmButtons()[0], std::string("Cancelar"));
    CHECK_EQ(app.confirmSelected(), 0);
    app.handle(Action::Ok);  // Cancelar
    CHECK_EQ(app.mode(), App::Mode::Main);
    CHECK_EQ(readFile(other + "/exist.txt"), std::string("keep"));
    app.handle(Action::Copy);
    app.handle(Action::Right);
    CHECK_EQ(app.confirmSelected(), 1);
    app.handle(Action::Ok);
    CHECK_EQ(app.mode(), App::Mode::Main);
    CHECK_EQ(readFile(other + "/exist.txt"), std::string("old"));

    // Destino com o mesmo nome mas que e uma pasta: recusa antes de pedir confirmacao
    CHECK(app.selectByName(0, "pasta_alvo.txt"));
    app.handle(Action::Copy);
    CHECK_EQ(app.mode(), App::Mode::Message);
    CHECK_EQ(app.messageTitle(), std::string("Copiar"));
    CHECK(app.messageLines().size() >= 2);
    CHECK(app.messageLines()[0].find("existe") != std::string::npos);
    CHECK(isDirPath(other + "/pasta_alvo.txt"));
    app.handle(Action::Ok);
    CHECK_EQ(app.mode(), App::Mode::Main);
    // Mover arquivo para cima de pasta existente tambem e recusado antes da confirmacao
    app.handle(Action::Move);
    CHECK_EQ(app.mode(), App::Mode::Message);
    CHECK_EQ(app.messageTitle(), std::string("Mover"));
    CHECK(pathExists(home + "/pasta_alvo.txt"));
    CHECK(isDirPath(other + "/pasta_alvo.txt"));
    app.handle(Action::Ok);
}

static void testAppCancelTransfer() {
    TempDir t;
    std::string home = t.path + "/home";
    std::string other = t.path + "/other";
    writeFile(home + "/grande.bin", std::string(500000, 'C'));
    writeFile(other + "/keep.txt", "k");
    App app(baseCfg(home, other, {home, other}));
    app.setTerminalSize(80, 30);
    bool cancel = false;
    app.setHooks([]() {}, [&]() { return cancel; });
    CHECK(app.selectByName(0, "grande.bin"));
    cancel = true;
    app.handle(Action::Copy);
    CHECK_EQ(app.mode(), App::Mode::Main);
    CHECK(!pathExists(other + "/grande.bin"));
    CHECK(pathExists(home + "/grande.bin"));
    CHECK(app.message().find("cancelada") != std::string::npos);
}

static void testAppTf2Safety() {
    TempDir t;
    std::string home = t.path + "/home";
    std::string other = t.path + "/other";
    std::string external = t.path + "/external";
    writeFile(external + "/jogo.txt", "cartao");
    writeFile(home + "/home.txt", "home");
    writeFile(other + "/keep.txt", "k");
    bool mounted = true;
    AppConfig cfg;
    cfg.home = home;
    cfg.externalPath = external;
    cfg.leftPath = external;
    cfg.rightPath = other;
    cfg.writableRoots = {home, external};
    cfg.isMounted = [&](const std::string&) { return mounted; };

    // Confirmacao aberta: se o cartao sumir antes do OK, a politica e revalidada.
    {
        App app(cfg);
        app.setTerminalSize(80, 30);
        CHECK(app.selectByName(0, "jogo.txt"));
        app.handle(Action::Menu);
        CHECK(appChooseMenu(app, "Apagar"));
        CHECK_EQ(app.mode(), App::Mode::Confirm);
        mounted = false;
        app.handle(Action::Right);  // Apagar
        app.handle(Action::Ok);     // revalida a politica antes de executar
        CHECK_EQ(app.mode(), App::Mode::Message);
        CHECK_EQ(app.messageTitle(), std::string("Operacao nao permitida"));
        CHECK(pathExists(external + "/jogo.txt"));
    }

    // Remocao detectada pelo tick cancela a confirmacao e volta o painel para Home.
    mounted = true;
    {
        App app(cfg);
        app.setTerminalSize(80, 30);
        CHECK(app.selectByName(0, "jogo.txt"));
        app.handle(Action::Menu);
        CHECK(appChooseMenu(app, "Apagar"));
        CHECK_EQ(app.mode(), App::Mode::Confirm);
        mounted = false;
        CHECK(app.tick());
        CHECK_EQ(app.mode(), App::Mode::Main);
        CHECK_EQ(app.panelPath(0), home);
        CHECK(app.message().find("cancelada") != std::string::npos);
        CHECK(pathExists(external + "/jogo.txt"));
    }

    // Nova pasta nao pode ser criada no cartao desmontado.
    mounted = true;
    {
        App app(cfg);
        app.setTerminalSize(80, 30);
        app.handle(Action::Menu);
        CHECK(appChooseMenu(app, "Nova pasta"));
        CHECK_EQ(app.mode(), App::Mode::Keyboard);
        mounted = false;
        CHECK(app.tick());
        CHECK_EQ(app.mode(), App::Mode::Main);
        CHECK(!pathExists(external + "/sem-cartao"));
    }

    // Leitor aberto no TF-2 e fechado quando o cartao some.
    mounted = true;
    {
        App app(cfg);
        app.setTerminalSize(80, 30);
        CHECK(app.selectByName(0, "jogo.txt"));
        app.handle(Action::Ok);
        CHECK_EQ(app.mode(), App::Mode::Viewer);
        mounted = false;
        CHECK(app.tick());
        CHECK_EQ(app.mode(), App::Mode::Main);
        CHECK_EQ(app.panelPath(0), home);
        CHECK(app.message().find("Leitor fechado") != std::string::npos);
    }
}


static void testI18nFsPolicy() {
    TempDir t;
    std::string home = t.path + "/home";
    writeFile(home + "/a.txt", "a");
    std::string err;
    CHECK(!validateName("", false, err, Lang::En));
    CHECK_EQ(err, std::string("The name cannot be empty."));
    CHECK(!validateName("a:b", true, err, Lang::En));
    CHECK_EQ(err, std::string("Invalid character for FAT/exFAT: ':'."));
    CHECK(!validateName(std::string(256, 'a'), false, err, Lang::En));
    CHECK_EQ(err, std::string("Name too long (maximum 255 bytes)."));
    CHECK(!validateName("..", false, err, Lang::En));
    CHECK_EQ(err, std::string("Reserved name."));
    CHECK(!validateName("fim.", true, err, Lang::En));
    CHECK_EQ(err, std::string("Name cannot end with a dot on FAT/exFAT."));

    Policy policy({home}, [](const std::string&) { return false; }, t.path + "/tf2");
    std::string reason;
    CHECK(!policy.isWritable("/etc/passwd", reason, Lang::En));
    CHECK(reason.find("Read-only: outside ") != std::string::npos);
    CHECK_EQ(policy.rootsSummary(Lang::En), home);
    CHECK(policy.isWritable(home + "/x", reason, Lang::En));
    Policy policy2({home, t.path + "/tf2"}, [](const std::string&) { return false; }, t.path + "/tf2");
    CHECK(!policy2.isWritable(t.path + "/tf2/x", reason, Lang::En));
    CHECK_EQ(reason, std::string("TF-2 card is not mounted."));

    FsResult r = copyPath(home + "/a.txt", home + "/a.txt", false, OpCallbacks(), Lang::En);
    CHECK_EQ(r.error, std::string("Source and destination are the same."));
    r = removePath("/", Lang::En);
    CHECK_EQ(r.error, std::string("Refused: deleting the root is not allowed."));
    r = createDirectory(home + "/a.txt", Lang::En);
    CHECK_EQ(r.error, std::string("An item with that name already exists."));
    r = renamePath(home + "/a.txt", home + "/b.txt", Lang::En);
    CHECK(r.ok);
    CHECK(pathExists(home + "/b.txt"));
    std::vector<DirEntry> entries;
    CHECK(!listDirectory(home + "/nao-existe", entries, err, false, Lang::En));
    CHECK(err.find("Could not open folder '") != std::string::npos);
    CHECK(err.find("File or folder not found") != std::string::npos);
    CHECK(!listDirectory(home + "/nao-existe", entries, err, false, Lang::Pt));
    CHECK(err.find("Arquivo ou pasta nao encontrado") != std::string::npos);
    CHECK(err.find("No such file") == std::string::npos);
}

static void testAppMarqueeAndIdle() {
    TempDir t;
    std::string home = t.path + "/home";
    std::string other = t.path + "/other";
    writeFile(home + "/alfa.txt", "conteudo");
    std::string longName = "zzz-" + std::string(92, 'm') + "-fim";
    writeFile(home + "/" + longName, "x");
    fs::create_directories(other);
    App app(baseCfg(home, other, {home, other}));
    app.setTerminalSize(80, 30);
    Canvas c(80, 30);
    app.draw(c);
    auto lines = c.plain();
    CHECK(lines[27].find("Selecionado: alfa.txt") != std::string::npos);
    CHECK(lines[28].find("Tipo: arquivo") != std::string::npos);
    CHECK(lines[28].find("Tam: ") != std::string::npos);
    CHECK(lines[28].find("Modificado: ") != std::string::npos);
    CHECK(!app.animatingDetail());
    for (const auto& l : lines) CHECK_EQ(pathutil::displayWidth(l), static_cast<size_t>(80));

    CHECK(app.selectByName(0, longName));
    Canvas c2(80, 30);
    app.draw(c2);
    auto l2 = c2.plain();
    CHECK(l2[27].find("Selecionado: zzz-") != std::string::npos);
    CHECK(app.animatingDetail());

    const uint64_t t0 = 1000;
    CHECK(!app.tickAnimation(t0));  // primeira chamada so marca o inicio
    bool sawTail = false;
    bool sawStartAgain = false;
    bool sawMovement = false;
    std::string prevLine = l2[27];
    for (uint64_t dt = 0; dt <= 8000; dt += 40) {
        bool moved = app.tickAnimation(t0 + dt);
        if (moved) sawMovement = true;
        Canvas cc(80, 30);
        app.draw(cc);
        auto ls = cc.plain();
        CHECK_EQ(pathutil::displayWidth(ls[27]), static_cast<size_t>(80));
        if (ls[27].find("-fim") != std::string::npos) sawTail = true;
        if (dt > 80 && ls[27].find("Selecionado: zzz-") != std::string::npos) sawStartAgain = true;
        prevLine = ls[27];
    }
    (void)prevLine;
    CHECK(sawMovement);
    CHECK(sawTail);
    CHECK(sawStartAgain);

    // Trocar a selecao zera o letreiro e nao herda o deslocamento antigo.
    CHECK(app.selectByName(0, "alfa.txt"));
    Canvas c3(80, 30);
    app.draw(c3);
    auto l3 = c3.plain();
    CHECK(l3[27].find("Selecionado: alfa.txt") != std::string::npos);
    CHECK(!app.animatingDetail());

    // Painel B vazio: a linha de ociosidade explica que a pasta esta vazia.
    app.handle(Action::Right);
    Canvas c4(80, 30);
    app.draw(c4);
    auto l4 = c4.plain();
    CHECK(l4[27].find("Selecionado: (nenhum)") != std::string::npos);
    CHECK(l4[28].find("Pasta vazia.") != std::string::npos);

    // Nome de 255 bytes nao estoura a largura e alcanca o final no letreiro.
    TempDir t2;
    std::string h2 = t2.path + "/home";
    std::string o2 = t2.path + "/other";
    std::string huge(255, 'n');
    writeFile(h2 + "/" + huge, "x");
    fs::create_directories(o2);
    App app2(baseCfg(h2, o2, {h2, o2}));
    app2.setTerminalSize(60, 20);
    CHECK(app2.tickAnimation(0) == false);
    bool reachedEnd = false;
    for (uint64_t dt = 0; dt <= 50000; dt += 100) {
        app2.tickAnimation(dt);
        Canvas small(60, 20);
        app2.draw(small);
        auto sl = small.plain();
        CHECK_EQ(pathutil::displayWidth(sl[17]), static_cast<size_t>(60));
        // O ultimo caractere do nome longo aparece na janela em algum momento.
        if (sl[17].find(std::string(60, 'n')) != std::string::npos) reachedEnd = true;
    }
    CHECK(reachedEnd);

    // Terminal mais estreito que o minimo de layout (15 colunas): o letreiro
    // usa a largura real e nao fica redesenhando sem sair do lugar.
    {
        TempDir t3;
        std::string h3 = t3.path + "/home";
        std::string o3 = t3.path + "/other";
        std::string long3 = "zzz-" + std::string(80, 'm') + "-fim";
        writeFile(h3 + "/" + long3, "x");
        fs::create_directories(o3);
        App app3(baseCfg(h3, o3, {h3, o3}));
        app3.setTerminalSize(15, 10);
        CHECK(app3.animatingDetail());
        CHECK(!app3.tickAnimation(0));
        CHECK(app3.tickAnimation(2000));
        Canvas tiny(15, 10);
        app3.draw(tiny);
        auto tl = tiny.plain();
        CHECK(tl[7].find("Selecionado:") == std::string::npos);
        CHECK(tl[7].find("elecionado: zzz") == 0);
    }
}

static void testAppEnglishAndToggle() {
    TempDir t;
    std::string home = t.path + "/home";
    std::string other = t.path + "/other";
    writeFile(home + "/alfa.txt", "conteudo");
    writeFile(home + "/beta.txt", "b");
    writeFile(home + "/pasta/um.txt", "1");
    writeFile(other + "/keep.txt", "k");
    AppConfig cfg = baseCfg(home, other, {home, other});
    cfg.lang = Lang::En;
    App app(cfg);
    app.setTerminalSize(80, 30);
    Lang hookLang = Lang::En;
    int hookCalls = 0;
    app.setLanguageHook([&](Lang l) {
        hookLang = l;
        ++hookCalls;
    });
    Canvas c(80, 30);
    app.draw(c);
    auto lines = c.plain();
    std::string all;
    for (const auto& l : lines) all += l + "\n";
    CHECK(all.find("R36S File Explorer - goodluckOS") != std::string::npos);
    CHECK(all.find("Free: ") != std::string::npos);
    CHECK(all.find("Name") != std::string::npos);
    CHECK(all.find("Size") != std::string::npos);
    CHECK(all.find("Date") != std::string::npos);
    CHECK(all.find("Selected: pasta/") != std::string::npos);
    CHECK(all.find("Type: folder") != std::string::npos);
    CHECK(all.find("Modified: ") != std::string::npos);
    CHECK(all.find("A Open  B Back  X Copy  Y Move  L/R Page  Select Places  Start Menu") !=
          std::string::npos);
    CHECK(all.find("Selecionado") == std::string::npos);

    CHECK(app.selectByName(0, "alfa.txt"));
    app.handle(Action::Copy);
    CHECK(pathExists(other + "/alfa.txt"));
    CHECK(app.message().find("Copied: alfa.txt") != std::string::npos);
    CHECK(app.messageIsError() == false);

    CHECK(app.selectByName(0, "beta.txt"));
    app.handle(Action::Menu);
    const auto& labels = app.menuLabels();
    auto hasLabel = [&](const std::string& want) {
        return std::find(labels.begin(), labels.end(), want) != labels.end();
    };
    CHECK(hasLabel("Copy to other panel (X)"));
    CHECK(hasLabel("Move to other panel (Y)"));
    CHECK(hasLabel("Rename"));
    CHECK(hasLabel("New folder"));
    CHECK(hasLabel("Delete"));
    CHECK(hasLabel("Places"));
    CHECK(hasLabel("Language / Idioma: English"));
    CHECK(hasLabel("Help"));
    CHECK(hasLabel("Exit"));
    CHECK(appChooseMenu(app, "Delete"));
    CHECK(app.mode() == App::Mode::Confirm);
    CHECK_EQ(app.confirmButtons().at(0), std::string("Cancel"));
    CHECK_EQ(app.confirmButtons().at(1), std::string("Delete"));
    Canvas cf(80, 30);
    app.draw(cf);
    auto cfl = cf.plain();
    std::string cfall;
    for (const auto& l : cfl) cfall += l + "\n";
    CHECK(cfall.find("Delete the file:") != std::string::npos);
    CHECK(cfall.find("No trash. This cannot be undone.") != std::string::npos);
    app.handle(Action::Back);
    CHECK_EQ(app.message(), std::string("Operation cancelled."));

    CHECK(app.selectByName(0, "alfa.txt"));
    app.handle(Action::Menu);
    CHECK(appChooseMenu(app, "Rename"));
    CHECK_EQ(app.mode(), App::Mode::Keyboard);
    CHECK_EQ(app.keyboardTitle(), std::string("Rename"));
    bool hasSpace = false, hasDelete = false, hasClear = false, hasCancel = false;
    for (const auto& row : app.keyboard().rows()) {
        for (const auto& k : row) {
            if (k.label == "SPACE") hasSpace = true;
            if (k.label == "DELETE") hasDelete = true;
            if (k.label == "CLEAR") hasClear = true;
            if (k.label == "CANCEL") hasCancel = true;
        }
    }
    CHECK(hasSpace);
    CHECK(hasDelete);
    CHECK(hasClear);
    CHECK(hasCancel);
    Canvas kb(80, 30);
    app.draw(kb);
    auto kbl = kb.plain();
    std::string kball;
    for (const auto& l : kbl) kball += l + "\n";
    CHECK(kball.find("New name:") != std::string::npos);
    CHECK(kball.find("A Type  B Cancel  Arrows move  L1/R1 cursor") != std::string::npos);
    app.handle(Action::Back);

    app.handle(Action::Menu);
    CHECK(appChooseMenu(app, "Help"));
    CHECK_EQ(app.messageTitle(), std::string("Help"));
    Canvas hp(80, 30);
    app.draw(hp);
    auto hpl = hp.plain();
    std::string hpall;
    for (const auto& l : hpl) hpall += l + "\n";
    CHECK(hpall.find("Controls:") != std::string::npos);
    CHECK(hpall.find("A  open folder / read text file / confirm") != std::string::npos);
    CHECK(hpall.find("A Continue") != std::string::npos);
    app.handle(Action::Ok);

    // Troca de idioma no menu, avisa o hook e redesenha tudo em portugues.
    app.handle(Action::Menu);
    CHECK(appChooseMenu(app, "Language / Idioma: English"));
    CHECK(app.language() == Lang::Pt);
    CHECK_EQ(hookCalls, 1);
    CHECK(hookLang == Lang::Pt);
    CHECK(app.message().find("Idioma alterado para Portugues.") != std::string::npos);
    Canvas pc(80, 30);
    app.draw(pc);
    auto pcl = pc.plain();
    std::string pcall;
    for (const auto& l : pcl) pcall += l + "\n";
    CHECK(pcall.find("Explorador R36S - goodluckOS") != std::string::npos);
    CHECK(pcall.find("Livre: ") != std::string::npos);
    CHECK(pcall.find("Selecionado: alfa.txt") != std::string::npos);
    CHECK(pcall.find("Idioma alterado para Portugues.") != std::string::npos);
    CHECK(pcall.find("A Abrir") != std::string::npos);
    CHECK(pcall.find("File Explorer") == std::string::npos);
    app.handle(Action::Down);  // anda a selecao: a mensagem some e volta a linha de dados
    Canvas pc2(80, 30);
    app.draw(pc2);
    auto pc2l = pc2.plain();
    CHECK(pc2l[28].find("Tipo: arquivo") != std::string::npos);
    app.handle(Action::Up);
    app.handle(Action::Up);  // pasta

    app.handle(Action::Menu);
    CHECK(appChooseMenu(app, "Idioma / Language: Portugues"));
    CHECK(app.language() == Lang::En);
    CHECK_EQ(hookCalls, 2);
    CHECK(hookLang == Lang::En);
    CHECK_EQ(app.message(), std::string("Language changed to English."));

    // Erro de somente leitura tambem sai em ingles.
    AppConfig ro = baseCfg(home, other, {other});
    ro.lang = Lang::En;
    App roApp(ro);
    roApp.setTerminalSize(80, 30);
    CHECK(roApp.selectByName(0, "alfa.txt"));
    roApp.handle(Action::Menu);
    CHECK(appChooseMenu(roApp, "Delete"));
    CHECK(roApp.mode() == App::Mode::Message);
    CHECK_EQ(roApp.messageTitle(), std::string("Operation not allowed"));
    CHECK(!roApp.messageLines().empty());
    CHECK(roApp.messageLines()[0].find("Read-only: outside ") != std::string::npos);
    roApp.handle(Action::Ok);

    // Erro de pasta ja aberto e retraduzido ao trocar o idioma.
    {
        TempDir te;
        std::string he = te.path + "/home";
        std::string oe = te.path + "/other";
        writeFile(he + "/x.txt", "x");
        fs::create_directories(oe);
        AppConfig ce = baseCfg(he, oe, {he, oe});
        App ae(ce);
        ae.setTerminalSize(80, 30);
        // Remove a pasta aberta e forca atualizacao dos paineis.
        fs::remove_all(he);
        ae.handle(Action::Menu);
        CHECK(appChooseMenu(ae, "Mostrar ocultos: nao"));
        Canvas e0(80, 30);
        ae.draw(e0);
        auto l0 = e0.plain();
        std::string all0;
        for (const auto& l : l0) all0 += l + "\n";
        CHECK(all0.find("Nao foi possivel abrir a pasta") != std::string::npos);
        ae.handle(Action::Menu);
        CHECK(appChooseMenu(ae, "Idioma / Language: Portugues"));
        CHECK(ae.language() == Lang::En);
        Canvas e1(80, 30);
        ae.draw(e1);
        auto l1 = e1.plain();
        std::string all1;
        for (const auto& l : l1) all1 += l + "\n";
        CHECK(all1.find("Could not open folder") != std::string::npos);
        CHECK(all1.find("Nao foi possivel abrir a pasta") == std::string::npos);
    }
}

static void testAppKeyboardCaretAndBlink() {
    TempDir t;
    std::string home = t.path + "/home";
    std::string other = t.path + "/other";
    writeFile(home + "/old.txt", "x");
    writeFile(home + "/a\xC3\xA7.txt", "y");
    std::string longName(120, 'm');
    writeFile(home + "/" + longName, "z");
    fs::create_directories(other);

    auto fieldAt80x30 = [](const std::vector<std::string>& lines) {
        // 80x30: caixa de 64 colunas em x=8, campo em x+2 com 60 colunas.
        return lines[11].substr(10, 60);
    };

    App app(baseCfg(home, other, {home, other}));
    app.setTerminalSize(80, 30);

    // Issue 1: L1/R1 (PageUp/PageDown) movem o cursor no texto em vez de
    // trocar a tecla selecionada do teclado virtual.
    CHECK(app.selectByName(0, "old.txt"));
    app.handle(Action::Menu);
    CHECK(appChooseMenu(app, "Renomear"));
    CHECK_EQ(app.mode(), App::Mode::Keyboard);
    CHECK_EQ(app.keyboard().caret(), static_cast<size_t>(7));
    CHECK(app.handle(Action::PageUp));
    CHECK_EQ(app.keyboard().caret(), static_cast<size_t>(6));
    CHECK(app.handle(Action::PageUp));
    CHECK_EQ(app.keyboard().caret(), static_cast<size_t>(5));
    CHECK(app.handle(Action::PageDown));
    CHECK_EQ(app.keyboard().caret(), static_cast<size_t>(6));
    for (int i = 0; i < 10; ++i) CHECK(app.handle(Action::PageUp));
    CHECK_EQ(app.keyboard().caret(), static_cast<size_t>(0));
    app.handle(Action::PageUp);
    CHECK_EQ(app.keyboard().caret(), static_cast<size_t>(0));
    for (int i = 0; i < 10; ++i) CHECK(app.handle(Action::PageDown));
    CHECK_EQ(app.keyboard().caret(), static_cast<size_t>(7));
    app.handle(Action::PageDown);
    CHECK_EQ(app.keyboard().caret(), static_cast<size_t>(7));
    app.handle(Action::PageUp);  // cursor entre 'x' e 't'
    appType(app, "z");
    CHECK_EQ(app.keyboard().text(), std::string("old.txzt"));
    CHECK_EQ(app.keyboard().caret(), static_cast<size_t>(7));
    app.handle(Action::Back);
    CHECK_EQ(app.mode(), App::Mode::Main);

    // UTF-8: cada toque pula o caractere inteiro, nao um byte solto.
    CHECK(app.selectByName(0, "a\xC3\xA7.txt"));
    app.handle(Action::Menu);
    CHECK(appChooseMenu(app, "Renomear"));
    CHECK_EQ(app.keyboard().caret(), static_cast<size_t>(7));
    for (int i = 0; i < 5; ++i) CHECK(app.handle(Action::PageUp));
    CHECK_EQ(app.keyboard().caret(), static_cast<size_t>(1));
    app.handle(Action::PageUp);
    CHECK_EQ(app.keyboard().caret(), static_cast<size_t>(0));
    app.handle(Action::PageDown);
    CHECK_EQ(app.keyboard().caret(), static_cast<size_t>(1));
    app.handle(Action::Back);

    // Issue 2: cursor '|' alterna entre visivel e apagado a cada 530 ms,
    // sem sumir enquanto nao ha tick de animacao.
    CHECK(app.selectByName(0, "old.txt"));
    app.handle(Action::Menu);
    CHECK(appChooseMenu(app, "Renomear"));
    Canvas c(80, 30);
    app.draw(c);
    CHECK(fieldAt80x30(c.plain()).find("old.txt|") == 0);
    const uint64_t t0 = 1000;
    CHECK(!app.tickAnimation(t0));
    app.draw(c);
    CHECK(fieldAt80x30(c.plain()).find("old.txt|") == 0);
    CHECK(!app.tickAnimation(t0 + 529));
    app.draw(c);
    CHECK(fieldAt80x30(c.plain()).find("old.txt|") == 0);
    CHECK(app.tickAnimation(t0 + 530));
    app.draw(c);
    std::string hidden = fieldAt80x30(c.plain());
    CHECK(hidden.find('|') == std::string::npos);
    CHECK(hidden.find("old.txt ") == 0);
    CHECK(app.tickAnimation(t0 + 1060));
    app.draw(c);
    CHECK(fieldAt80x30(c.plain()).find("old.txt|") == 0);

    // Editar reinicia o piscar: o cursor volta visivel na hora e o novo
    // ciclo comeca no proximo tick.
    CHECK(app.tickAnimation(t0 + 1590));
    app.draw(c);
    CHECK(fieldAt80x30(c.plain()).find('|') == std::string::npos);
    CHECK(app.handle(Action::PageUp));
    app.draw(c);
    CHECK(fieldAt80x30(c.plain()).find("old.tx|t") == 0);
    const uint64_t t1 = 2000;
    CHECK(!app.tickAnimation(t1));
    app.draw(c);
    CHECK(fieldAt80x30(c.plain()).find("old.tx|t") == 0);
    CHECK(!app.tickAnimation(t1 + 529));
    CHECK(app.tickAnimation(t1 + 530));
    app.draw(c);
    CHECK(fieldAt80x30(c.plain()).find('|') == std::string::npos);
    app.handle(Action::Back);

    // Nome maior que o campo: a janela nao anda quando o cursor apaga.
    CHECK(app.selectByName(0, longName));
    app.handle(Action::Menu);
    CHECK(appChooseMenu(app, "Renomear"));
    Canvas cv(80, 30);
    app.draw(cv);
    std::string visField = fieldAt80x30(cv.plain());
    size_t cursorCol = visField.find('|');
    CHECK(cursorCol != std::string::npos);
    const uint64_t t2 = 5000;
    CHECK(!app.tickAnimation(t2));
    CHECK(app.tickAnimation(t2 + 530));
    Canvas ch(80, 30);
    app.draw(ch);
    std::string hidField = fieldAt80x30(ch.plain());
    CHECK(hidField.find('|') == std::string::npos);
    CHECK_EQ(hidField.substr(0, cursorCol), visField.substr(0, cursorCol));
    CHECK_EQ(hidField.substr(cursorCol + 1), visField.substr(cursorCol + 1));
    CHECK_EQ(hidField[cursorCol], ' ');
    app.handle(Action::Back);
}


static void testTextViewDecoding() {
    // UTF-8 com CRLF, tabulacao e acentos: normaliza fim de linha e expande TAB.
    {
        TextReadResult r = decodeTextBuffer("\xC3\xA9\tlinha\r\nsegunda\rterceira\n", Lang::Pt);
        CHECK(r.ok);
        CHECK(r.doc.encoding == TextEncoding::Utf8);
        CHECK_EQ(r.doc.text, std::string("\xC3\xA9    linha\nsegunda\nterceira\n"));
    }
    // BOM UTF-8 e removido; byte invalido vira '?'.
    {
        TextReadResult r = decodeTextBuffer("\xEF\xBB\xBFola", Lang::Pt);
        CHECK(r.ok);
        CHECK(r.doc.encoding == TextEncoding::Utf8Bom);
        CHECK_EQ(r.doc.text, std::string("ola"));
        r = decodeTextBuffer("\xEF\xBB\xBFok\xFF", Lang::Pt);
        CHECK(r.ok);
        CHECK_EQ(r.doc.text, std::string("ok?"));
    }
    // UTF-16 LE/BE com BOM, incluindo acento e par substituto (emoji).
    {
        std::string le = std::string("\xFF\xFE" "O\0l\0\xE1\0\n\0\x3D\xD8\0\xDE", 14);
        TextReadResult r = decodeTextBuffer(le, Lang::Pt);
        CHECK(r.ok);
        CHECK(r.doc.encoding == TextEncoding::Utf16Le);
        CHECK_EQ(r.doc.text, std::string("Ol\xC3\xA1\n\xF0\x9F\x98\x80"));
        std::string be = std::string("\xFE\xFF" "\0O\0l\0\xE1\0\n\xD8\x3D\xDE\0", 14);
        r = decodeTextBuffer(be, Lang::Pt);
        CHECK(r.ok);
        CHECK(r.doc.encoding == TextEncoding::Utf16Be);
        CHECK_EQ(r.doc.text, std::string("Ol\xC3\xA1\n\xF0\x9F\x98\x80"));
    }
    // UTF-16 sem BOM em texto ASCII e reconhecido pelo padrao dos NULs.
    {
        TextReadResult r = decodeTextBuffer(std::string("O\0l\0a\0", 6), Lang::Pt);
        CHECK(r.ok);
        CHECK(r.doc.encoding == TextEncoding::Utf16Le);
        CHECK_EQ(r.doc.text, std::string("Ola"));
        r = decodeTextBuffer(std::string("\0O\0l\0a", 6), Lang::Pt);
        CHECK(r.ok);
        CHECK(r.doc.encoding == TextEncoding::Utf16Be);
        CHECK_EQ(r.doc.text, std::string("Ola"));
        // Surrogate solto vira '?', sem gerar UTF-8 invalido.
        r = decodeTextBuffer(std::string("\xFF\xFE\x3D\xD8" "A\0", 6), Lang::Pt);
        CHECK(r.ok);
        CHECK_EQ(r.doc.text, std::string("?A"));
    }
    // ANSI/Windows-1252: acentos e pontuacao tipografica viram UTF-8.
    {
        TextReadResult r = decodeTextBuffer("a\xE7\xE3o \x93ok\x94 \x81", Lang::Pt);
        CHECK(r.ok);
        CHECK(r.doc.encoding == TextEncoding::Latin1);
        CHECK_EQ(r.doc.text, std::string("a\xC3\xA7\xC3\xA3o \xE2\x80\x9Cok\xE2\x80\x9D ?"));
    }
    // Controles C0 e ESC sao neutralizados (em texto longo o bastante para nao ser binario).
    {
        TextReadResult r = decodeTextBuffer("a\x1B[31mb texto normal", Lang::Pt);
        CHECK(r.ok);
        CHECK_EQ(r.doc.text, std::string("a?[31mb texto normal"));
    }
    // Binarios: NUL ou muitos controles sao recusados com mensagem localizada.
    {
        TextReadResult r = decodeTextBuffer(std::string("abc\0def", 7), Lang::Pt);
        CHECK(!r.ok);
        CHECK(r.error == TextReadError::Binary);
        CHECK(r.message.find("binario") != std::string::npos);
        r = decodeTextBuffer(std::string("\xEF\xBB\xBF" "abc\0def\x01\x02", 11), Lang::Pt);
        CHECK(!r.ok);
        CHECK(r.error == TextReadError::Binary);
        r = decodeTextBuffer(std::string("abc\0def", 7), Lang::En);
        CHECK(!r.ok);
        CHECK(r.error == TextReadError::Binary);
        CHECK(r.message.find("binary") != std::string::npos);
        r = decodeTextBuffer("\x01\x02\x03\x04\x05", Lang::Pt);
        CHECK(!r.ok);
        CHECK(r.error == TextReadError::Binary);
        r = decodeTextBuffer(std::string(100, '\f'), Lang::Pt);
        CHECK(!r.ok);
        CHECK(r.error == TextReadError::Binary);
        std::string c1;
        for (int i = 0; i < 50; ++i) c1 += "\xC2\x81";
        r = decodeTextBuffer(c1, Lang::Pt);
        CHECK(!r.ok);
        CHECK(r.error == TextReadError::Binary);
        r = decodeTextBuffer("\xEF\xBB\xBF" + c1, Lang::Pt);
        CHECK(!r.ok);
        CHECK(r.error == TextReadError::Binary);
    }
    // Arquivo vazio e texto valido.
    {
        TextReadResult r = decodeTextBuffer("", Lang::Pt);
        CHECK(r.ok);
        CHECK(r.doc.text.empty());
        auto lines = wrapTextDocument(r.doc.text, 10);
        CHECK_EQ(lines.size(), static_cast<size_t>(1));
        CHECK_EQ(lines[0], std::string(""));
    }
    // Quebra de linha por palavras, sem perder texto e respeitando a largura.
    {
        auto lines = wrapTextDocument("uma linha longa com palavras\n\nsegunda linha", 10);
        CHECK_EQ(lines.size(), static_cast<size_t>(6));
        CHECK_EQ(lines[0], std::string("uma linha"));
        CHECK_EQ(lines[1], std::string("longa com"));
        CHECK_EQ(lines[2], std::string("palavras"));
        CHECK_EQ(lines[3], std::string(""));
        CHECK_EQ(lines[4], std::string("segunda"));
        CHECK_EQ(lines[5], std::string("linha"));
        for (const auto& l : lines) CHECK(pathutil::displayWidth(l) <= 10);
        auto edge = wrapTextDocument("hello world", 5);
        CHECK_EQ(edge.size(), static_cast<size_t>(2));
        CHECK_EQ(edge[0], std::string("hello"));
        CHECK_EQ(edge[1], std::string("world"));
        bool tooMany = false;
        auto limited = wrapTextDocument("a\nb\nc\nd\n", 10, &tooMany, 3);
        CHECK(tooMany);
        CHECK(limited.size() == static_cast<size_t>(3));
        std::string manyNewlines(100001, '\n');
        auto bigLines = wrapTextDocument(manyNewlines, 80, &tooMany);
        CHECK(tooMany);
        CHECK(bigLines.size() <= kMaxViewLines);
        auto hard = wrapTextDocument("abcdefghij", 4);
        CHECK_EQ(hard.size(), static_cast<size_t>(3));
        CHECK_EQ(hard[0], std::string("abcd"));
        CHECK_EQ(hard[1], std::string("efgh"));
        CHECK_EQ(hard[2], std::string("ij"));
        auto utf = wrapTextDocument("a\xC3\xA7\xC3\xA3o longa", 6);
        CHECK_EQ(utf[0], std::string("a\xC3\xA7\xC3\xA3o"));
        CHECK_EQ(utf[1], std::string("longa"));
    }
    // Leitura de arquivo: texto, vazio, binario, inexistente, pasta, symlink e grande demais.
    TempDir t;
    writeFile(t.path + "/texto.txt", "linha 1\nlinha 2\n");
    writeFile(t.path + "/bin.bin", std::string("\x7F" "ELF\x00\x01", 6));
    writeFile(t.path + "/vazio.txt", "");
    writeFile(t.path + "/ansi.txt", "caf\xE9");
    CHECK_EQ(symlink("texto.txt", (t.path + "/link.txt").c_str()), 0);
    fs::create_directories(t.path + "/pasta");

    TextReadResult r = loadTextDocument(t.path + "/texto.txt", Lang::Pt);
    CHECK(r.ok);
    CHECK_EQ(r.doc.text, std::string("linha 1\nlinha 2\n"));
    CHECK_EQ(r.doc.bytes, static_cast<uint64_t>(16));
    r = loadTextDocument(t.path + "/vazio.txt", Lang::Pt);
    CHECK(r.ok);
    CHECK(r.doc.text.empty());
    r = loadTextDocument(t.path + "/ansi.txt", Lang::Pt);
    CHECK(r.ok);
    CHECK_EQ(r.doc.text, std::string("caf\xC3\xA9"));
    r = loadTextDocument(t.path + "/link.txt", Lang::Pt);
    CHECK(r.ok);
    CHECK_EQ(r.doc.text, std::string("linha 1\nlinha 2\n"));
    r = loadTextDocument(t.path + "/bin.bin", Lang::Pt);
    CHECK(!r.ok);
    CHECK(r.error == TextReadError::Binary);
    r = loadTextDocument(t.path + "/naoexiste.txt", Lang::Pt);
    CHECK(!r.ok);
    CHECK(r.error == TextReadError::Open);
    CHECK(!r.message.empty());
    writeFile(t.path + "/muitas.txt", std::string(100001, '\n'));
    r = loadTextDocument(t.path + "/muitas.txt", Lang::Pt);
    CHECK(r.ok);
    bool wrapTooMany = false;
    auto wrappedMany = wrapTextDocument(r.doc.text, 80, &wrapTooMany);
    CHECK(wrapTooMany);
    CHECK(wrappedMany.size() <= kMaxViewLines);
    r = loadTextDocument(t.path + "/pasta", Lang::Pt);
    CHECK(!r.ok);
    CHECK(r.error == TextReadError::NotRegular);
    r = loadTextDocument(t.path + "/pasta", Lang::En);
    CHECK(!r.ok);
    CHECK(r.error == TextReadError::NotRegular);
    CHECK(r.message.find("regular") != std::string::npos);

    std::string grande = t.path + "/grande.txt";
    {
        int fd = open(grande.c_str(), O_RDWR | O_CREAT | O_TRUNC, 0644);
        CHECK(fd >= 0);
        if (fd >= 0) {
            CHECK_EQ(truncate(grande.c_str(), static_cast<off_t>(kMaxTextViewBytes + 1)), 0);
            close(fd);
        }
    }
    r = loadTextDocument(grande, Lang::Pt);
    CHECK(!r.ok);
    CHECK(r.error == TextReadError::TooLarge);
    r = loadTextDocument(grande, Lang::En);
    CHECK(!r.ok);
    CHECK(r.error == TextReadError::TooLarge);
    CHECK(r.message.find("large") != std::string::npos);
}

static void testAppFileViewer() {
    TempDir t;
    std::string home = t.path + "/home";
    std::string other = t.path + "/other";
    std::string notas;
    for (int i = 1; i <= 40; ++i) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "linha %02d\n", i);
        notas += buf;
    }
    writeFile(home + "/notas.txt", notas);
    writeFile(home + "/binario.bin", std::string("abc\0xyz", 7));
    writeFile(home + "/vazio.txt", "");
    writeFile(home + "/ansi.txt", "caf\xE9\n");
    writeFile(home + "/utf16.txt", std::string("\xFF\xFE" "O\0l\0\xE1\0\n\0", 10));
    writeFile(home + "/muitas.txt", std::string(kMaxViewLines + 1, '\n'));
    fs::create_directories(other);
    std::string grande = home + "/grande.txt";
    {
        int fd = open(grande.c_str(), O_RDWR | O_CREAT | O_TRUNC, 0644);
        CHECK(fd >= 0);
        if (fd >= 0) {
            CHECK_EQ(truncate(grande.c_str(), static_cast<off_t>(kMaxTextViewBytes + 1)), 0);
            close(fd);
        }
    }

    App app(baseCfg(home, other, {home, other}));
    app.setTerminalSize(80, 30);

    // Abre pelo A, mostra titulo, conteudo e dicas; B volta sem mudar a selecao.
    CHECK(app.selectByName(0, "notas.txt"));
    CHECK(app.handle(Action::Ok));
    CHECK_EQ(app.mode(), App::Mode::Viewer);
    CHECK_EQ(app.viewerTop(), 0);
    Canvas v(80, 30);
    app.draw(v);
    auto lines = v.plain();
    for (const auto& l : lines) CHECK_EQ(pathutil::displayWidth(l), static_cast<size_t>(80));
    CHECK(lines[0].find("Leitor: notas.txt") != std::string::npos);
    CHECK(lines[0].find("Linha 1-28 de 40") != std::string::npos);
    CHECK(lines[1].find("linha 01") != std::string::npos);
    CHECK(lines[2].find("linha 02") != std::string::npos);
    CHECK(lines[29].find("B Voltar") != std::string::npos);

    // Rola linha a linha e pagina com L1/R1; nos limites fica parado.
    CHECK(app.handle(Action::Down));
    CHECK_EQ(app.viewerTop(), 1);
    app.draw(v);
    lines = v.plain();
    CHECK(lines[1].find("linha 02") != std::string::npos);
    CHECK(app.handle(Action::PageDown));
    CHECK_EQ(app.viewerTop(), 12);
    app.draw(v);
    lines = v.plain();
    CHECK(lines[0].find("Linha 13-40 de 40") != std::string::npos);
    CHECK(lines[1].find("linha 13") != std::string::npos);
    app.handle(Action::Down);
    CHECK_EQ(app.viewerTop(), 12);
    app.handle(Action::PageUp);
    CHECK_EQ(app.viewerTop(), 0);
    app.handle(Action::Up);
    CHECK_EQ(app.viewerTop(), 0);

    // Redimensiona para 60x20: re-quebra o texto e o topo continua valido.
    app.setTerminalSize(60, 20);
    Canvas small(60, 20);
    app.draw(small);
    auto sl = small.plain();
    for (const auto& l : sl) CHECK_EQ(pathutil::displayWidth(l), static_cast<size_t>(60));
    CHECK(sl[0].find("Linha 1-18 de 40") != std::string::npos);
    CHECK(sl[1].find("linha 01") != std::string::npos);
    CHECK(sl[19].find("B Voltar") != std::string::npos);
    app.handle(Action::PageDown);
    CHECK(sl.size() == static_cast<size_t>(20));
    app.setTerminalSize(80, 30);
    app.handle(Action::PageUp);

    CHECK(app.handle(Action::Back));
    CHECK_EQ(app.mode(), App::Mode::Main);
    CHECK_EQ(app.selectedName(0), std::string("notas.txt"));
    CHECK(app.message().empty());

    // Binario, grande demais e erro de abertura viram mensagem, sem entrar no leitor.
    CHECK(app.selectByName(0, "binario.bin"));
    CHECK(app.handle(Action::Ok));
    CHECK_EQ(app.mode(), App::Mode::Message);
    CHECK_EQ(app.messageTitle(), std::string("Arquivo binario"));
    CHECK(!app.messageLines().empty());
    app.handle(Action::Ok);
    CHECK_EQ(app.mode(), App::Mode::Main);
    CHECK(app.selectByName(0, "grande.txt"));
    CHECK(app.handle(Action::Ok));
    CHECK_EQ(app.mode(), App::Mode::Message);
    CHECK_EQ(app.messageTitle(), std::string("Nao foi possivel abrir"));
    CHECK(!app.messageLines().empty());
    app.handle(Action::Ok);
    CHECK_EQ(app.mode(), App::Mode::Main);
    CHECK(app.selectByName(0, "muitas.txt"));
    CHECK(app.handle(Action::Ok));
    CHECK_EQ(app.mode(), App::Mode::Message);
    CHECK_EQ(app.messageTitle(), std::string("Nao foi possivel abrir"));
    CHECK(app.messageLines()[0].find("linhas demais") != std::string::npos);
    app.handle(Action::Ok);
    CHECK_EQ(app.mode(), App::Mode::Main);

    // Vazio, ANSI e UTF-16 sao exibidos corretamente.
    CHECK(app.selectByName(0, "vazio.txt"));
    app.handle(Action::Ok);
    CHECK_EQ(app.mode(), App::Mode::Viewer);
    app.draw(v);
    lines = v.plain();
    CHECK(lines[0].find("Linha 1/1") != std::string::npos);
    CHECK(lines[1].find("(arquivo vazio)") != std::string::npos);
    app.handle(Action::Back);

    CHECK(app.selectByName(0, "ansi.txt"));
    app.handle(Action::Ok);
    app.draw(v);
    lines = v.plain();
    CHECK(lines[1].find("caf\xC3\xA9") != std::string::npos);
    app.handle(Action::Back);

    CHECK(app.selectByName(0, "utf16.txt"));
    app.handle(Action::Ok);
    app.draw(v);
    lines = v.plain();
    CHECK(lines[1].find("Ol\xC3\xA1") != std::string::npos);
    app.handle(Action::Back);

    // Linha longa e quebrada para caber na largura (inclusive 60x20).
    writeFile(home + "/longa.txt", std::string(100, 'x') + " fim\n");
    app.handle(Action::Menu);
    CHECK(appChooseMenu(app, "Mostrar ocultos: nao"));  // forca atualizar painel
    CHECK(app.selectByName(0, "longa.txt"));
    app.handle(Action::Ok);
    CHECK_EQ(app.mode(), App::Mode::Viewer);
    app.setTerminalSize(60, 20);
    Canvas w60(60, 20);
    app.draw(w60);
    for (const auto& l : w60.plain()) CHECK_EQ(pathutil::displayWidth(l), static_cast<size_t>(60));
    app.setTerminalSize(80, 30);
    app.handle(Action::Back);

    // Ingles: titulos, dicas e erro de binario sem texto em portugues.
    AppConfig en = baseCfg(home, other, {home, other});
    en.lang = Lang::En;
    App enApp(en);
    enApp.setTerminalSize(80, 30);
    CHECK(enApp.selectByName(0, "notas.txt"));
    enApp.handle(Action::Ok);
    CHECK_EQ(enApp.mode(), App::Mode::Viewer);
    Canvas ev(80, 30);
    enApp.draw(ev);
    auto el = ev.plain();
    CHECK(el[0].find("Viewer: notas.txt") != std::string::npos);
    CHECK(el[0].find("Lines 1-28 of 40") != std::string::npos);
    CHECK(el[29].find("B Back") != std::string::npos);
    enApp.handle(Action::Back);
    CHECK(enApp.selectByName(0, "binario.bin"));
    enApp.handle(Action::Ok);
    CHECK_EQ(enApp.mode(), App::Mode::Message);
    CHECK_EQ(enApp.messageTitle(), std::string("Binary file"));
    CHECK(enApp.messageLines()[0].find("binary") != std::string::npos);
    CHECK(enApp.messageLines()[0].find("binario") == std::string::npos);
}


static void putLe16(std::string& out, uint16_t v) {
    out.push_back(static_cast<char>(v & 0xFF));
    out.push_back(static_cast<char>((v >> 8) & 0xFF));
}

static void putLe32(std::string& out, uint32_t v) {
    out.push_back(static_cast<char>(v & 0xFF));
    out.push_back(static_cast<char>((v >> 8) & 0xFF));
    out.push_back(static_cast<char>((v >> 16) & 0xFF));
    out.push_back(static_cast<char>((v >> 24) & 0xFF));
}

struct RawZipItem {
    std::string name;
    std::string data;
    uint16_t method = 0;
    uint16_t flags = 0;
    uint32_t eattr = 0;
};

static std::string buildRawZip(const std::vector<RawZipItem>& items) {
    std::string out;
    std::vector<uint32_t> offsets;
    for (const auto& it : items) {
        offsets.push_back(static_cast<uint32_t>(out.size()));
        putLe32(out, 0x04034b50u);
        putLe16(out, 20);
        putLe16(out, it.flags);
        putLe16(out, it.method);
        putLe16(out, 0);
        putLe16(out, (1u << 5) | 1u);
        putLe32(out, 0);
        putLe32(out, static_cast<uint32_t>(it.data.size()));
        putLe32(out, static_cast<uint32_t>(it.data.size()));
        putLe16(out, static_cast<uint16_t>(it.name.size()));
        putLe16(out, 0);
        out += it.name;
        out += it.data;
    }
    uint32_t cdOff = static_cast<uint32_t>(out.size());
    for (size_t i = 0; i < items.size(); ++i) {
        const auto& it = items[i];
        putLe32(out, 0x02014b50u);
        putLe16(out, (3u << 8) | 20u);
        putLe16(out, 20);
        putLe16(out, it.flags);
        putLe16(out, it.method);
        putLe16(out, 0);
        putLe16(out, (1u << 5) | 1u);
        putLe32(out, 0);
        putLe32(out, static_cast<uint32_t>(it.data.size()));
        putLe32(out, static_cast<uint32_t>(it.data.size()));
        putLe16(out, static_cast<uint16_t>(it.name.size()));
        putLe16(out, 0);
        putLe16(out, 0);
        putLe16(out, 0);
        putLe16(out, 0);
        putLe32(out, it.eattr);
        putLe32(out, offsets[i]);
        out += it.name;
    }
    uint32_t cdSize = static_cast<uint32_t>(out.size()) - cdOff;
    putLe32(out, 0x06054b50u);
    putLe16(out, 0);
    putLe16(out, 0);
    putLe16(out, static_cast<uint16_t>(items.size()));
    putLe16(out, static_cast<uint16_t>(items.size()));
    putLe32(out, cdSize);
    putLe32(out, cdOff);
    putLe16(out, 0);
    return out;
}

static bool hasHiddenTemp(const std::string& dir) {
    std::vector<DirEntry> entries;
    std::string err;
    if (!listDirectory(dir, entries, err, true)) return false;
    for (const auto& e : entries) {
        if (e.name.rfind(".glosfiles-", 0) == 0) return true;
    }
    return false;
}

static void testZipCore() {
    TempDir t;
    std::string src = t.path + "/origem";
    writeFile(src + "/texto.txt", std::string(6000, 'A') + "fim\n");
    writeFile(src + "/vazio.txt", "");
    writeFile(src + "/binario.bin",
              std::string("\x00\x01\x02\x03\xff\xfe\x7f\x10", 8) +
                  std::string(1000, 'B'));
    writeFile(src + "/sub/pasta/nota.txt", "nota");
    fs::create_directories(src + "/pasta_vazia");
    writeFile(src + "/nota_exec.sh", "#!/bin/sh\necho ok\n", 0755);

    std::string zip = t.path + "/pacote.zip";
    FsResult r = createZip(src, zip);
    CHECK(r.ok);
    CHECK(pathExists(zip));
    CHECK(!hasHiddenTemp(t.path));

    std::vector<ZipEntry> entries;
    std::string err;
    CHECK(listZip(zip, entries, err));
    CHECK(!entries.empty());
    bool sawText = false, sawEmptyDir = false, sawExec = false;
    for (const auto& e : entries) {
        if (e.name == "origem/texto.txt") {
            sawText = true;
            CHECK_EQ(e.method, static_cast<uint16_t>(8));
            CHECK(e.uncompressedSize == 6004);
        }
        if (e.name == "origem/pasta_vazia") {
            sawEmptyDir = true;
            CHECK(e.isDir);
        }
        if (e.name == "origem/nota_exec.sh") {
            sawExec = true;
            CHECK_EQ(e.method, static_cast<uint16_t>(0));
        }
        CHECK(!e.isSymlink);
    }
    CHECK(sawText);
    CHECK(sawEmptyDir);
    CHECK(sawExec);

    std::string dst = t.path + "/destino";
    fs::create_directories(dst);
    r = extractZip(zip, dst);
    CHECK(r.ok);
    CHECK_EQ(readFile(dst + "/origem/texto.txt"), std::string(6000, 'A') + "fim\n");
    CHECK_EQ(readFile(dst + "/origem/sub/pasta/nota.txt"), std::string("nota"));
    CHECK(isDirPath(dst + "/origem/pasta_vazia"));
    struct stat st;
    CHECK(lstat((dst + "/origem/nota_exec.sh").c_str(), &st) == 0);
    CHECK((st.st_mode & 0111) != 0);
    CHECK(!hasHiddenTemp(dst));

    // Extrair de novo no mesmo destino recusa e nao cria temporario.
    r = extractZip(zip, dst);
    CHECK(!r.ok);
    CHECK(r.error.find("existe") != std::string::npos);
    CHECK(!hasHiddenTemp(dst));

    // Criar de novo com destino existente recusa.
    r = createZip(src, zip);
    CHECK(!r.ok);
    CHECK(r.error.find("existe") != std::string::npos);

    // Arquivo unico, comprimido/guardado conforme compensa.
    std::string oneZip = t.path + "/um.zip";
    r = createZip(src + "/texto.txt", oneZip);
    CHECK(r.ok);
    CHECK(listZip(oneZip, entries, err));
    CHECK_EQ(entries.size(), static_cast<size_t>(1));
    CHECK_EQ(entries[0].name, std::string("texto.txt"));
    std::string oneDst = t.path + "/um_dst";
    fs::create_directories(oneDst);
    CHECK(extractZip(oneZip, oneDst).ok);
    CHECK_EQ(readFile(oneDst + "/texto.txt"), std::string(6000, 'A') + "fim\n");

    // Symlink na arvore e recusado antes de criar o zip.
    std::string linkSrc = t.path + "/com_link";
    writeFile(linkSrc + "/a.txt", "a");
    CHECK(symlink("a.txt", (linkSrc + "/link").c_str()) == 0);
    std::string linkZip = t.path + "/link.zip";
    r = createZip(linkSrc, linkZip);
    CHECK(!r.ok);
    CHECK(r.error.find("Links") != std::string::npos);
    CHECK(!pathExists(linkZip));
    CHECK(!hasHiddenTemp(t.path));

    // Destino dentro da origem.
    r = createZip(src, src + "/dentro.zip");
    CHECK(!r.ok);
    CHECK(r.error.find("dentro") != std::string::npos);

    // Cancelamento na criacao: sem zip final nem temporario.
    {
        bool cancel = false;
        OpCallbacks cb;
        cb.progress = [&](uint64_t, uint64_t, const std::string&) { cancel = true; };
        cb.cancelled = [&]() { return cancel; };
        std::string czip = t.path + "/cancelado.zip";
        r = createZip(src, czip, cb);
        CHECK(!r.ok);
        CHECK(r.cancelled);
        CHECK(!pathExists(czip));
        CHECK(!hasHiddenTemp(t.path));
    }

    // Cancelamento na extracao: destino fica limpo.
    {
        std::string cdst = t.path + "/cancel_dst";
        fs::create_directories(cdst);
        bool cancel = false;
        OpCallbacks cb;
        cb.progress = [&](uint64_t done, uint64_t, const std::string&) {
            if (done >= 100) cancel = true;
        };
        cb.cancelled = [&]() { return cancel; };
        r = extractZip(zip, cdst, cb);
        CHECK(!r.ok);
        CHECK(r.cancelled);
        CHECK(!pathExists(cdst + "/origem"));
        CHECK(!hasHiddenTemp(cdst));
    }

    // Troca de montante no meio da extracao aborta e nao deixa lixo.
    {
        static bool swapped = false;
        static std::string mountName = "A";
        swapped = false;
        mountName = "A";
        zipops_test::setMountIdentityHook([](const char*) -> std::string { return mountName; });
        std::string mdst = t.path + "/mount_dst";
        fs::create_directories(mdst);
        OpCallbacks cb;
        cb.progress = [&](uint64_t done, uint64_t, const std::string&) {
            if (done >= 100 && !swapped) {
                swapped = true;
                mountName = "B";
            }
        };
        r = extractZip(zip, mdst, cb);
        zipops_test::setMountIdentityHook(nullptr);
        CHECK(!r.ok);
        CHECK(r.error.find("TF-2") != std::string::npos);
        CHECK(!pathExists(mdst + "/origem"));
    }
}

static void testZipValidation() {
    TempDir t;
    std::string dest = t.path + "/dst";
    fs::create_directories(dest);
    std::vector<ZipEntry> entries;
    std::string err;

    auto writeZip = [&](const std::string& name, const std::vector<RawZipItem>& items) {
        std::string path = t.path + "/" + name;
        writeFile(path, buildRawZip(items));
        return path;
    };
    auto failsList = [&](const std::vector<RawZipItem>& items, const char* needle) {
        std::string p = writeZip("bad.zip", items);
        std::string e;
        std::vector<ZipEntry> es;
        bool ok = listZip(p, es, e);
        CHECK(!ok);
        if (ok || std::string(needle).size() == 0) return;
        CHECK(e.find(needle) != std::string::npos);
    };

    failsList({{"../fora.txt", "x"}}, "inseguro");
    failsList({{"/abs.txt", "x"}}, "absoluto");
    failsList({{"a\\\\b.txt", "x"}}, "barra invertida");
    failsList({{"C:evil.txt", "x"}}, "invalido");
    failsList({{"a/../b.txt", "x"}}, "inseguro");
    failsList({{"a//b.txt", "x"}}, "inseguro");
    failsList({{"a", "1"}, {"A", "2"}}, "duplicado");
    failsList({{"a", "1"}, {"a/b", "2"}}, "mesmo caminho");
    failsList({{"a/b", "1"}, {"a", "2"}}, "mesmo caminho");
    failsList({{std::string(260, 'x') + ".txt", "1"}}, "longo");
    failsList({{"senha.txt", "1", 0, 1}}, "senha");
    failsList({{"metodo.bin", "1", 12, 0}}, "Metodo");
    RawZipItem dirData;
    dirData.name = "pasta/";
    dirData.data = "x";
    failsList({dirData}, "pasta com conteudo");

    // Link simbolico no atributo externo: listZip aceita, extractZip recusa.
    RawZipItem link;
    link.name = "atajo";
    link.data = "destino";
    link.eattr = (0120777u << 16);
    std::string linkZip = writeZip("link.zip", {link});
    CHECK(listZip(linkZip, entries, err));
    CHECK(!entries.empty() && entries[0].isSymlink);
    FsResult lr = extractZip(linkZip, dest);
    CHECK(!lr.ok);
    CHECK(lr.error.find("link") != std::string::npos);
    CHECK(!pathExists(dest + "/atajo"));
    CHECK(!hasHiddenTemp(dest));

    // CRC errado: extrai para staging, falha e limpa.
    std::string srcFile = t.path + "/crc.txt";
    writeFile(srcFile, "conteudo para crc");
    std::string good = t.path + "/good.zip";
    CHECK(createZip(srcFile, good).ok);
    std::string bytes = readFile(good);
    CHECK(bytes.size() > 40);
    uint16_t nlen = static_cast<uint16_t>(static_cast<unsigned char>(bytes[26])) |
                    (static_cast<uint16_t>(static_cast<unsigned char>(bytes[27])) << 8);
    uint16_t elen = static_cast<uint16_t>(static_cast<unsigned char>(bytes[28])) |
                    (static_cast<uint16_t>(static_cast<unsigned char>(bytes[29])) << 8);
    size_t dataOff = 30u + nlen + elen;
    CHECK(dataOff < bytes.size());
    bytes[dataOff] = static_cast<char>(bytes[dataOff] ^ 0x55);
    std::string badCrc = t.path + "/badcrc.zip";
    writeFile(badCrc, bytes);
    std::string crcDst = t.path + "/crc_dst";
    fs::create_directories(crcDst);
    FsResult cr = extractZip(badCrc, crcDst);
    CHECK(!cr.ok);
    CHECK(cr.error.find("CRC") != std::string::npos);
    CHECK(!pathExists(crcDst + "/crc.txt"));
    CHECK(!hasHiddenTemp(crcDst));

    // Conflito com destino existente: nao toca no arquivo existente.
    std::string conflictZip = t.path + "/conflict.zip";
    CHECK(createZip(srcFile, conflictZip).ok);
    std::string cDest = t.path + "/conflict_dst";
    writeFile(cDest + "/crc.txt", "original");
    FsResult cr2 = extractZip(conflictZip, cDest);
    CHECK(!cr2.ok);
    CHECK_EQ(readFile(cDest + "/crc.txt"), std::string("original"));
    CHECK(!hasHiddenTemp(cDest));

    // ZIP64 recusado.
    std::string z64 = t.path + "/z64.zip";
    // EOCD valido com count=0xFFFF
    std::string z = buildRawZip({{"a.txt", "a"}});
    size_t eo = z.rfind("PK\x05\x06");
    CHECK(eo != std::string::npos);
    for (size_t k = 8; k <= 11; ++k) z[eo + k] = static_cast<char>(0xFF);
    writeFile(z64, z);
    CHECK(!listZip(z64, entries, err));
    CHECK(err.find("ZIP64") != std::string::npos);

    // Zip truncado/inexistente.
    std::string trunc = t.path + "/trunc.zip";
    writeFile(trunc, "PK\x03\x04");
    CHECK(!listZip(trunc, entries, err));
    CHECK(!listZip(t.path + "/nao.zip", entries, err));
}

static void testAppZip() {
    TempDir t;
    std::string home = t.path + "/home";
    std::string other = t.path + "/other";
    writeFile(home + "/docs/arquivo.txt", "documento");
    writeFile(home + "/docs/sub/nota.txt", "nota");
    writeFile(other + "/keep.txt", "k");
    writeFile(home + "/texto.txt", "oi");
    std::string staging = t.path + "/staging";
    writeFile(staging + "/extraido/novo.txt", "conteudo extraido");
    std::string pack = home + "/pacote.zip";
    CHECK(createZip(staging + "/extraido", pack).ok);
    App app(baseCfg(home, other, {home, other}));
    app.setTerminalSize(80, 30);
    int paints = 0;
    bool sawProgress = false;
    app.setHooks([&]() {
        ++paints;
        if (app.progressActive()) sawProgress = true;
    }, []() { return false; });

    // O menu nao oferece mais compactar ZIP; so Extrair ZIP permanece.
    CHECK(app.selectByName(0, "docs"));
    app.handle(Action::Menu);
    Canvas menuView(80, 30);
    app.draw(menuView);
    std::string menuText;
    for (const auto& l : menuView.plain()) menuText += l + "\n";
    CHECK(menuText.find("Extrair ZIP") != std::string::npos);
    CHECK(menuText.find("Compactar em ZIP") == std::string::npos);
    CHECK(!appChooseMenu(app, "Compactar em ZIP"));
    CHECK_EQ(app.mode(), App::Mode::Menu);
    app.handle(Action::Back);
    CHECK_EQ(app.mode(), App::Mode::Main);

    // Extrair na Home cria extraido/ (topo do zip preparado antes do app).
    CHECK(app.selectByName(0, "pacote.zip"));
    app.handle(Action::Menu);
    CHECK(appChooseMenu(app, "Extrair ZIP"));
    CHECK_EQ(app.mode(), App::Mode::Main);
    CHECK_EQ(readFile(home + "/extraido/novo.txt"), std::string("conteudo extraido"));
    CHECK(app.message().find("Extraido") != std::string::npos);
    CHECK(sawProgress);
    CHECK(paints >= 1);

    // Extrair de novo: conflito de destino vira erro.
    CHECK(app.selectByName(0, "pacote.zip"));
    app.handle(Action::Menu);
    CHECK(appChooseMenu(app, "Extrair ZIP"));
    CHECK_EQ(app.mode(), App::Mode::Message);
    CHECK_EQ(app.messageTitle(), std::string("Extrair ZIP"));
    CHECK(app.messageLines()[0].find("existe") != std::string::npos);
    app.handle(Action::Ok);

    // Extrair em arquivo que nao e .zip recusa.
    CHECK(app.selectByName(0, "texto.txt"));
    app.handle(Action::Menu);
    CHECK(appChooseMenu(app, "Extrair ZIP"));
    CHECK_EQ(app.mode(), App::Mode::Message);
    CHECK(app.messageLines()[0].find(".zip") != std::string::npos);
    app.handle(Action::Ok);

    // Ingles: rotulos do menu e mensagem de extracao.
    AppConfig en = baseCfg(home, other, {home, other});
    en.lang = Lang::En;
    App enApp(en);
    enApp.setTerminalSize(80, 30);
    CHECK(enApp.selectByName(0, "pacote.zip"));
    enApp.handle(Action::Menu);
    Canvas enMenu(80, 30);
    enApp.draw(enMenu);
    std::string enMenuText;
    for (const auto& l : enMenu.plain()) enMenuText += l + "\n";
    CHECK(enMenuText.find("Extract ZIP") != std::string::npos);
    CHECK(enMenuText.find("Compress to ZIP") == std::string::npos);
    CHECK(appChooseMenu(enApp, "Extract ZIP"));
    CHECK_EQ(enApp.mode(), App::Mode::Message);  // extraido/ ja existe
    CHECK_EQ(enApp.messageTitle(), std::string("Extract ZIP"));
    enApp.handle(Action::Ok);
}

int main() {
    runTest("pathutil", testPathutil);
    runTest("canvas", testCanvas);
    runTest("fs: listagem, tamanhos e nomes", testFsListingAndNames);
    runTest("fs: copiar, mover, remover, renomear", testFsCopyMoveRemove);
    runTest("fs: erros de leitura de pasta (EIO)", testFsReaddirErrors);
    runTest("fs: TF-2 alterado durante copia/movida", testFsMountChange);
    runTest("policy: raizes gravaveis e symlink", testPolicy);
    runTest("teclado virtual", testKeyboard);
    runTest("gamepad: decoder e repeticao", testGamepadDecoder);
    runTest("app: navegacao, ocultos e locais", testAppNavigation);
    runTest("app: copiar arquivo e sobrescrever", testAppFileCopyOverwrite);
    runTest("app: copiar pasta", testAppCopyDirectory);
    runTest("app: mover, apagar e renomear", testAppMoveDeleteRename);
    runTest("app: erros, somente leitura e espaco", testAppErrorsAndLimits);
    runTest("app: desenho 80x30 e 60x20", testAppDraw);
    runTest("app: progresso e cancelamento", testAppProgressHook);
    runTest("app: cancelar copia", testAppCancelTransfer);
    runTest("app: seguranca do cartao TF-2", testAppTf2Safety);
    runTest("i18n: erros de fs e policy em ingles", testI18nFsPolicy);
    runTest("app: letreiro do selecionado e linha de ociosidade", testAppMarqueeAndIdle);
    runTest("app: ingles e troca de idioma", testAppEnglishAndToggle);
    runTest("app: cursor do teclado com L1/R1 e piscar", testAppKeyboardCaretAndBlink);
    runTest("texto: deteccao, decodificacao e quebra de linhas", testTextViewDecoding);
    runTest("app: leitor de arquivos de texto", testAppFileViewer);
    runTest("zip: criar, listar e extrair", testZipCore);
    runTest("zip: validacao e seguranca", testZipValidation);
    runTest("app: extrair ZIP", testAppZip);
    std::cout << "\n" << (g_checks - g_failures) << "/" << g_checks << " verificacoes passaram\n";
    if (g_failures) {
        std::cout << g_failures << " falharam\n";
        return 1;
    }
    return 0;
}
