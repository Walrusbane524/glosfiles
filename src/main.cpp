// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 Guilherme de Menezes Furtado

#include <cerrno>
#include <climits>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <iostream>
#include <string>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <termios.h>
#include <unistd.h>
#include <vector>

#include "app.hpp"
#include "i18n.hpp"
#include "input.hpp"
#include "pathutil.hpp"

namespace {

volatile sig_atomic_t g_stop = 0;
volatile sig_atomic_t g_resize = 0;

void onSignal(int sig) {
    if (sig == SIGWINCH) g_resize = 1;
    else g_stop = 1;
}

bool writeAll(int fd, const char* data, size_t len) {
    size_t off = 0;
    while (off < len) {
        ssize_t n = write(fd, data + off, len - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) return false;
        off += static_cast<size_t>(n);
    }
    return true;
}

void writeStr(const std::string& s) { writeAll(STDOUT_FILENO, s.data(), s.size()); }

void getTerminalSize(int& cols, int& rows) {
    struct winsize ws;
    cols = 80;
    rows = 30;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0) {
        if (ws.ws_col > 0) cols = ws.ws_col;
        if (ws.ws_row > 0) rows = ws.ws_row;
    }
}

class TerminalGuard {
public:
    bool enter() {
        if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) return false;
        if (tcgetattr(STDIN_FILENO, &orig_) != 0) return false;
        struct termios raw = orig_;
        cfmakeraw(&raw);
        // O_NONBLOCK e usado pelo Input; VMIN=1 evita que read() devolva 0
        // quando nao ha bytes (o que pareceria fim de arquivo).
        raw.c_cc[VMIN] = 1;
        raw.c_cc[VTIME] = 0;
        if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) != 0) return false;
        origFlags_ = fcntl(STDIN_FILENO, F_GETFL, 0);
        if (origFlags_ >= 0) fcntl(STDIN_FILENO, F_SETFL, origFlags_ | O_NONBLOCK);
        active_ = true;
        // tela alternativa, cursor oculto, sem auto-wrap
        writeStr("\x1b[?1049h\x1b[?25l\x1b[?7l\x1b[2J\x1b[H");
        return true;
    }

    ~TerminalGuard() {
        if (!active_) return;
        writeStr("\x1b[0m\x1b[?7h\x1b[?25h\x1b[?1049l");
        tcsetattr(STDIN_FILENO, TCSANOW, &orig_);
        if (origFlags_ >= 0) fcntl(STDIN_FILENO, F_SETFL, origFlags_);
    }

private:
    struct termios orig_;
    int origFlags_ = -1;
    bool active_ = false;
};

Lang localeLang() {
    for (const char* name : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
        const char* v = std::getenv(name);
        if (!v || !*v) continue;
        Lang l;
        if (i18n::parse(v, l)) return l;
    }
    return Lang::Pt;
}

// O idioma escolhido no menu fica em data/language dentro da pasta do app
// (preservada pelo App Installer na atualizacao). No build de desenvolvimento
// o arquivo nao e gravado; GLOSFILES_LANG_FILE permite testar o caminho.
std::string resolveLangFile(const AppConfig& cfg) {
    if (const char* f = std::getenv("GLOSFILES_LANG_FILE")) {
        if (*f) return std::string(f);
    }
    char buf[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n <= 0) return std::string();
    buf[n] = '\0';
    std::string exeDir = pathutil::parent(std::string(buf));
    std::string manifest = pathutil::join(exeDir, "app.puppy");
    struct stat st;
    if (stat(manifest.c_str(), &st) == 0 && S_ISREG(st.st_mode)) {
        return pathutil::join(pathutil::join(exeDir, "data"), "language");
    }
    if (pathutil::isUnder(exeDir, cfg.home) && pathutil::base(exeDir) == "glosfiles") {
        return pathutil::join(pathutil::join(exeDir, "data"), "language");
    }
    return std::string();
}

bool readLangFile(const std::string& path, Lang& out) {
    if (path.empty()) return false;
    std::string name = pathutil::base(path);
    if (name.empty() || name == "/") return false;
    std::string dir = pathutil::parent(path);
    int dfd = open(dir.empty() ? "." : dir.c_str(),
                    O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (dfd < 0) return false;
    // O_NONBLOCK evita travar se alguem deixou um FIFO no lugar do arquivo;
    // depois disso exigimos arquivo regular de verdade.
    int fd = openat(dfd, name.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    close(dfd);
    if (fd < 0) return false;
    struct stat st;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
        close(fd);
        return false;
    }
    char buf[32];
    ssize_t n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n <= 0) return false;
    buf[n] = '\0';
    std::string s;
    for (ssize_t i = 0; i < n; ++i) {
        char c = buf[i];
        if (c == '\n' || c == '\r' || c == ' ' || c == '\t') break;
        s.push_back(c);
    }
    return i18n::parse(s, out);
}

void writeLangFile(const std::string& path, Lang lang) {
    if (path.empty()) return;
    std::string name = pathutil::base(path);
    if (name.empty() || name == "/") return;
    std::string dir = pathutil::parent(path);
    std::string dirPath = dir.empty() ? "." : dir;
    struct stat st;
    if (lstat(dirPath.c_str(), &st) == 0) {
        if (!S_ISDIR(st.st_mode)) return;
    } else if (mkdir(dirPath.c_str(), 0755) != 0) {
        return;
    }
    int dfd = open(dirPath.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (dfd < 0) return;
    int fd = -1;
    std::string tmp;
    for (int attempt = 0; attempt < 100 && fd < 0; ++attempt) {
        tmp = ".language.tmp." + std::to_string(static_cast<long long>(getpid())) + "." +
              std::to_string(attempt);
        fd = openat(dfd, tmp.c_str(),
                    O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0644);
        if (fd < 0 && errno != EEXIST) break;
    }
    if (fd < 0) {
        close(dfd);
        return;
    }
    std::string data = std::string(i18n::code(lang)) + "\n";
    bool ok = writeAll(fd, data.data(), data.size());
    if (ok && fsync(fd) != 0) ok = false;
    if (close(fd) != 0) ok = false;
    if (!ok || renameat(dfd, tmp.c_str(), dfd, name.c_str()) != 0) {
        unlinkat(dfd, tmp.c_str(), 0);
    }
    close(dfd);
}

void printHelp(Lang lang) {
    if (lang == Lang::En) {
        std::cout
            << "glosfiles - file explorer for goodluckOS (R36S)\n\n"
            << "Usage: glosfiles [options]\n"
            << "  --path DIR          panel A starts in DIR (default: /home/player)\n"
            << "  --other DIR         panel B starts in DIR (default: /home/player/roms)\n"
            << "  --allow-write DIR   allow writing in DIR (repeat or separate with ':')\n"
            << "                      default: /home/player and /media/external, if mounted\n"
            << "  --show-hidden       show dot files\n"
            << "  --swap-ab           swap gamepad A/B buttons\n"
            << "  --no-color          no colors (monochrome fallback)\n"
            << "  --lang pt|en        interface language (default: saved or system; else pt)\n"
            << "  --version           show version\n"
            << "  --help              show this help\n\n"
            << "Controls: D-pad/stick moves; A opens folders or reads text files;\n"
            << "B goes back; X copies; Y moves; L/R pages (or moves the text cursor when typing);\n"
            << "Select opens places; Start opens the actions menu.\n";
        return;
    }
    std::cout
        << "glosfiles - explorador de arquivos para goodluckOS (R36S)\n\n"
        << "Uso: glosfiles [opcoes]\n"
        << "  --path DIR          painel A comeca em DIR (padrao: /home/player)\n"
        << "  --other DIR         painel B comeca em DIR (padrao: /home/player/roms)\n"
        << "  --allow-write DIR   permite escrita em DIR (repita ou separe por ':')\n"
        << "                      padrao: /home/player e /media/external, se montado\n"
        << "  --show-hidden       mostra arquivos que comecam com ponto\n"
        << "  --swap-ab           inverte os botoes A/B do controle\n"
        << "  --no-color          nao usa cores (fallback monocromatico)\n"
        << "  --lang pt|en        idioma da interface (padrao: salvo ou do sistema; senao pt)\n"
        << "  --version           mostra a versao\n"
        << "  --help              mostra esta ajuda\n\n"
        << "Controles: D-pad/stick move; A abre pastas ou le arquivos de texto;\n"
        << "B volta; X copia; Y move; L/R pagina (ou move o cursor do texto ao digitar);\n"
        << "Select locais; Start menu de acoes.\n";
}

}  // namespace

int main(int argc, char* argv[]) {
    AppConfig cfg;
    // A area gravavel padrao e fixa, nunca derivada de $HOME: se o app for
    // iniciado manualmente como root via SSH, HOME=/root nao pode virar uma
    // area de escrita liberada. Para desenvolvimento, use --path/--other e
    // --allow-write explicitamente.
    cfg.home = "/home/player";
    cfg.externalPath = "/media/external";
    cfg.writableRoots = {cfg.home, cfg.externalPath};
    std::string left, right;
    bool customRoots = false;
    bool showHidden = false;
    bool swapAB = false;
    bool color = true;
    bool help = false;
    bool version = false;

    Lang locale = localeLang();
    Lang lang = locale;
    bool envLangValid = true;
    bool envLangSet = false;
    std::string envLangRaw;
    if (const char* e = std::getenv("GLOSFILES_LANG")) {
        if (*e) {
            Lang parsed;
            if (i18n::parse(e, parsed)) {
                lang = parsed;
                envLangSet = true;
            } else {
                envLangValid = false;
                envLangRaw = e;
            }
        }
    }
    bool explicitLang = false;

    if (const char* e = std::getenv("GLOSFILES_SWAP_AB")) {
        if (std::strcmp(e, "1") == 0 || std::strcmp(e, "true") == 0) swapAB = true;
    }
    if (const char* e = std::getenv("GLOSFILES_MONO")) {
        if (std::strcmp(e, "1") == 0 || std::strcmp(e, "true") == 0) color = false;
    }
    if (const char* e = std::getenv("GLOSFILES_LEFT")) left = e;
    if (const char* e = std::getenv("GLOSFILES_RIGHT")) right = e;

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto needArg = [&](std::string& out) -> bool {
            if (i + 1 >= argc) {
                std::cerr << i18n::tr(lang, "glosfiles: falta argumento para ",
                                      "glosfiles: missing argument for ")
                          << a << "\n";
                return false;
            }
            out = argv[++i];
            return true;
        };
        if (a == "--help" || a == "-h") {
            help = true;
        } else if (a == "--version") {
            version = true;
        } else if (a == "--lang" || a.rfind("--lang=", 0) == 0) {
            std::string v;
            if (a == "--lang") {
                if (!needArg(v)) return 2;
            } else {
                v = a.substr(7);
            }
            Lang parsed;
            if (!i18n::parse(v, parsed) || (v != "pt" && v != "en")) {
                std::cerr << i18n::tr(lang, "glosfiles: idioma invalido: ",
                                      "glosfiles: invalid language: ")
                          << v << " (pt|en)\n";
                return 2;
            }
            lang = parsed;
            explicitLang = true;
        } else if (a == "--path" || a == "--left") {
            std::string v;
            if (!needArg(v)) return 2;
            left = v;
        } else if (a == "--other" || a == "--right") {
            std::string v;
            if (!needArg(v)) return 2;
            right = v;
        } else if (a == "--allow-write") {
            std::string v;
            if (!needArg(v)) return 2;
            if (!customRoots) {
                cfg.writableRoots.clear();
                customRoots = true;
            }
            auto parts = pathutil::parseColonList(v);
            cfg.writableRoots.insert(cfg.writableRoots.end(), parts.begin(), parts.end());
        } else if (a == "--show-hidden") {
            showHidden = true;
        } else if (a == "--swap-ab") {
            swapAB = true;
        } else if (a == "--no-color") {
            color = false;
        } else {
            std::cerr << i18n::tr(lang, "glosfiles: opcao desconhecida: ",
                                  "glosfiles: unknown option: ")
                      << a << "\n";
            return 2;
        }
    }
    if (!envLangValid && !explicitLang) {
        std::cerr << i18n::tr(lang,
                              "glosfiles: idioma invalido em GLOSFILES_LANG: ",
                              "glosfiles: invalid language in GLOSFILES_LANG: ")
                  << envLangRaw << "\n";
        return 2;
    }
    std::string langFile = resolveLangFile(cfg);
    // Precedencia: --lang > GLOSFILES_LANG > data/language > locale.
    if (!explicitLang && !envLangSet) {
        Lang saved;
        if (readLangFile(langFile, saved)) lang = saved;
    }
    if (help) {
        printHelp(lang);
        return 0;
    }
    if (version) {
        std::cout << "glosfiles 1.3.0\n";
        return 0;
    }
    cfg.lang = lang;

    if (cfg.writableRoots.empty()) cfg.writableRoots.push_back(cfg.home);
    cfg.leftPath = left;
    cfg.rightPath = right;
    cfg.showHidden = showHidden;
    cfg.isMounted = [](const std::string& mp) { return mountTableContains(mp); };

    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
        std::cerr << i18n::tr(lang,
                              "glosfiles: precisa de um terminal interativo. Rode dentro do console.\n",
                              "glosfiles: needs an interactive terminal. Run it inside the console.\n");
        return 2;
    }

    struct sigaction sa;
    std::memset(&sa, 0, sizeof(sa));
    sa.sa_handler = onSignal;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, nullptr);
    sigaction(SIGTERM, &sa, nullptr);
    sigaction(SIGHUP, &sa, nullptr);
    sigaction(SIGQUIT, &sa, nullptr);
    sigaction(SIGWINCH, &sa, nullptr);

    TerminalGuard term;
    if (!term.enter()) {
        std::cerr << i18n::tr(lang, "glosfiles: nao foi possivel preparar o terminal.\n",
                              "glosfiles: could not prepare the terminal.\n");
        return 2;
    }

    int cols = 80, rows = 30;
    getTerminalSize(cols, rows);

    App app(cfg);
    app.setTerminalSize(cols, rows);
    app.setLanguageHook([&](Lang l) { writeLangFile(langFile, l); });
    Input input(swapAB);
    input.init();

    auto repaint = [&]() {
        Canvas canvas(cols, rows);
        app.draw(canvas);
        writeStr(canvas.render(color));
    };
    app.setHooks(repaint, [&]() { return g_stop != 0 || input.cancelRequested(); });
    repaint();

    unsigned long long lastTick = 0;
    auto nowMs = []() -> unsigned long long {
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        return static_cast<unsigned long long>(ts.tv_sec) * 1000ULL +
               static_cast<unsigned long long>(ts.tv_nsec / 1000000L);
    };
    lastTick = nowMs();

    while (app.running() && !g_stop) {
        if (g_resize) {
            g_resize = 0;
            getTerminalSize(cols, rows);
            app.setTerminalSize(cols, rows);
            repaint();
        }
        int waitMs = app.animating() ? 80 : 200;
        std::vector<Action> actions = input.wait(waitMs);
        bool changed = false;
        for (Action a : actions) {
            if (a == Action::None) continue;
            if (app.handle(a)) changed = true;
            if (!app.running()) break;
        }
        unsigned long long now = nowMs();
        if (app.tickAnimation(now)) changed = true;
        if (now - lastTick >= 1000) {
            lastTick = now;
            if (app.tick()) changed = true;
        }
        if (g_resize) {
            g_resize = 0;
            getTerminalSize(cols, rows);
            app.setTerminalSize(cols, rows);
            changed = true;
        }
        if (changed) repaint();
    }
    return 0;
}
