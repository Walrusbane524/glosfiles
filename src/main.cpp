#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <iostream>
#include <string>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>
#include <vector>

#include "app.hpp"
#include "input.hpp"
#include "pathutil.hpp"

namespace {

volatile sig_atomic_t g_stop = 0;
volatile sig_atomic_t g_resize = 0;

void onSignal(int sig) {
    if (sig == SIGWINCH) g_resize = 1;
    else g_stop = 1;
}

void writeAll(int fd, const char* data, size_t len) {
    size_t off = 0;
    while (off < len) {
        ssize_t n = write(fd, data + off, len - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            return;
        }
        if (n == 0) return;
        off += static_cast<size_t>(n);
    }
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

void printHelp() {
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
        << "  --version           mostra a versao\n"
        << "  --help              mostra esta ajuda\n\n"
        << "Controles: D-pad/stick move; A abre; B volta; X copia;\n"
        << "Y move; L/R pagina; Select locais; Start menu de acoes.\n";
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
                std::cerr << "glosfiles: falta argumento para " << a << "\n";
                return false;
            }
            out = argv[++i];
            return true;
        };
        if (a == "--help" || a == "-h") {
            printHelp();
            return 0;
        } else if (a == "--version") {
            std::cout << "glosfiles 1.0.1\n";
            return 0;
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
            std::cerr << "glosfiles: opcao desconhecida: " << a << "\n";
            return 2;
        }
    }
    if (cfg.writableRoots.empty()) cfg.writableRoots.push_back(cfg.home);
    cfg.leftPath = left;
    cfg.rightPath = right;
    cfg.showHidden = showHidden;
    cfg.isMounted = [](const std::string& mp) { return mountTableContains(mp); };

    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
        std::cerr << "glosfiles: precisa de um terminal interativo. Rode dentro do console.\n";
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
        std::cerr << "glosfiles: nao foi possivel preparar o terminal.\n";
        return 2;
    }

    int cols = 80, rows = 30;
    getTerminalSize(cols, rows);

    App app(cfg);
    app.setTerminalSize(cols, rows);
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
        std::vector<Action> actions = input.wait(200);
        bool changed = false;
        for (Action a : actions) {
            if (a == Action::None) continue;
            if (app.handle(a)) changed = true;
            if (!app.running()) break;
        }
        unsigned long long now = nowMs();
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
