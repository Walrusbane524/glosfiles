#include "app.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>

#include "pathutil.hpp"

namespace {

uint64_t steadyMs() {
    using namespace std::chrono;
    return static_cast<uint64_t>(
        duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

size_t nextCharPos(const std::string& s, size_t pos) {
    if (pos >= s.size()) return s.size();
    unsigned char c = static_cast<unsigned char>(s[pos]);
    size_t len = 1;
    if ((c & 0xE0) == 0xC0) len = 2;
    else if ((c & 0xF0) == 0xE0) len = 3;
    else if ((c & 0xF8) == 0xF0) len = 4;
    if (pos + len > s.size()) len = 1;
    for (size_t i = 1; i < len; ++i) {
        if ((static_cast<unsigned char>(s[pos + i]) & 0xC0) != 0x80) {
            len = 1;
            break;
        }
    }
    return pos + len;
}

std::vector<std::string> wrapText(const std::string& text, size_t width) {
    std::vector<std::string> out;
    if (width < 1) width = 1;
    if (text.empty()) {
        out.push_back("");
        return out;
    }
    std::string line;
    size_t pos = 0;
    while (pos < text.size()) {
        if (text[pos] == '\n') {
            out.push_back(line);
            line.clear();
            ++pos;
            continue;
        }
        size_t next = nextCharPos(text, pos);
        std::string glyph = text.substr(pos, next - pos);
        pos = next;  // avanca para o proximo caractere
        if (pathutil::displayWidth(line) >= width) {
            // tenta quebrar no ultimo espaco
            size_t sp = line.rfind(' ');
            if (sp != std::string::npos && sp > 0) {
                std::string rest = line.substr(sp + 1);
                line = line.substr(0, sp);
                out.push_back(line);
                line = rest;
            } else {
                out.push_back(line);
                line.clear();
            }
        }
        line += glyph;
    }
    out.push_back(line);
    return out;
}

std::string centerText(const std::string& s, int width) {
    if (width <= 0) return std::string();
    size_t w = pathutil::displayWidth(s);
    if (w >= static_cast<size_t>(width)) return pathutil::fitRight(s, static_cast<size_t>(width));
    size_t left = (static_cast<size_t>(width) - w) / 2;
    size_t right = static_cast<size_t>(width) - w - left;
    return std::string(left, ' ') + s + std::string(right, ' ');
}

// Fatia os caracteres [startCol, startCol + count) de uma string UTF-8.
std::string sliceColumns(const std::string& s, size_t startCol, size_t count) {
    size_t pos = 0;
    size_t col = 0;
    while (pos < s.size() && col < startCol) {
        pos = nextCharPos(s, pos);
        ++col;
    }
    size_t begin = pos;
    size_t taken = 0;
    while (pos < s.size() && taken < count) {
        pos = nextCharPos(s, pos);
        ++taken;
    }
    return s.substr(begin, pos - begin);
}

// Campo do teclado virtual: texto com o cursor '|' sempre visivel. Se o nome
// nao couber, a janela rola para a esquerda ate o cursor aparecer.
std::string fieldAroundCaret(const std::string& text, size_t caret, size_t width) {
    if (width == 0) return std::string();
    if (caret > text.size()) caret = text.size();
    std::string marked = text.substr(0, caret) + "|" + text.substr(caret);
    if (pathutil::displayWidth(marked) <= width) return pathutil::padRight(marked, width);
    size_t caretCol = pathutil::displayWidth(text.substr(0, caret));
    size_t start = (caretCol >= width) ? caretCol - width + 1 : 0;
    return pathutil::padRight(sliceColumns(marked, start, width), width);
}

void drawBox(Canvas& c, int x, int y, int w, int h, const std::string& title) {
    if (w < 4 || h < 3) return;
    c.fillRect(x, y, w, h, ' ', ST_NONE);
    for (int i = 0; i < w; ++i) {
        c.set(x + i, y, '-', ST_CYAN | ST_BOLD);
        c.set(x + i, y + h - 1, '-', ST_CYAN | ST_BOLD);
    }
    for (int j = 0; j < h; ++j) {
        c.set(x, y + j, '|', ST_CYAN | ST_BOLD);
        c.set(x + w - 1, y + j, '|', ST_CYAN | ST_BOLD);
    }
    c.set(x, y, '+', ST_CYAN | ST_BOLD);
    c.set(x + w - 1, y, '+', ST_CYAN | ST_BOLD);
    c.set(x, y + h - 1, '+', ST_CYAN | ST_BOLD);
    c.set(x + w - 1, y + h - 1, '+', ST_CYAN | ST_BOLD);
    if (!title.empty() && w > 8) {
        std::string t = " " + pathutil::fitRight(title, static_cast<size_t>(w - 8)) + " ";
        int tw = static_cast<int>(std::min<size_t>(pathutil::displayWidth(t), static_cast<size_t>(w - 4)));
        c.fillRect(x + 2, y, tw, 1, ' ', ST_CYAN | ST_BOLD);
        c.text(x + 2, y, t, ST_CYAN | ST_BOLD, tw);
    }
}

}  // namespace

App::App(AppConfig cfg)
    : cfg_(cfg),
      policy_(cfg.writableRoots.empty()
                  ? std::vector<std::string>{cfg.home.empty() ? "/home/player" : cfg.home,
                                             cfg.externalPath.empty() ? "/media/external"
                                                                      : cfg.externalPath}
                  : cfg.writableRoots,
              cfg.isMounted ? cfg.isMounted
                            : std::function<bool(const std::string&)>(mountTableContains),
              cfg.externalPath),
      showHidden_(cfg.showHidden) {
    cfg_.home = pathutil::normalizeAbsolute(cfg_.home.empty() ? "/home/player" : cfg_.home, "/");
    cfg_.externalPath = pathutil::normalizeAbsolute(
        cfg_.externalPath.empty() ? "/media/external" : cfg_.externalPath, "/");
    if (cfg_.writableRoots.empty()) cfg_.writableRoots = {cfg_.home, cfg_.externalPath};

    std::string err;
    std::string left = cfg_.leftPath.empty() ? cfg_.home : cfg_.leftPath;
    if (!navigatePanel(0, left, "", err)) {
        if (!navigatePanel(0, cfg_.home, "", err)) navigatePanel(0, "/", "", err);
    }
    std::string right = cfg_.rightPath;
    if (right.empty()) {
        struct stat st;
        std::string roms = pathutil::join(cfg_.home, "roms");
        if (stat(roms.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) right = roms;
        else right = cfg_.home;
    }
    if (!navigatePanel(1, right, "", err)) {
        if (!navigatePanel(1, cfg_.home, "", err)) navigatePanel(1, "/", "", err);
    }
    active_ = 0;
    mode_ = Mode::Main;
    running_ = true;
}

int App::listRows() const {
    int rows = termRows_ - 6;
    return rows < 1 ? 1 : rows;
}

void App::setHooks(std::function<void()> repaint, std::function<bool()> cancelCheck) {
    repaintHook_ = std::move(repaint);
    cancelHook_ = std::move(cancelCheck);
}

void App::setTerminalSize(int cols, int rows) {
    termCols_ = cols < 20 ? 20 : cols;
    termRows_ = rows < 10 ? 10 : rows;
    ensureSelectionVisible(0);
    ensureSelectionVisible(1);
}

void App::ensureSelectionVisible(int idx) {
    Panel& p = panels_[idx];
    int rows = listRows();
    if (p.selected < 0) p.selected = 0;
    if (!p.entries.empty() && p.selected >= static_cast<int>(p.entries.size())) {
        p.selected = static_cast<int>(p.entries.size()) - 1;
    }
    if (p.selected < p.scroll) p.scroll = p.selected;
    if (p.selected >= p.scroll + rows) p.scroll = p.selected - rows + 1;
    if (p.scroll < 0) p.scroll = 0;
    int maxScroll = static_cast<int>(p.entries.size()) - rows;
    if (maxScroll < 0) maxScroll = 0;
    if (p.scroll > maxScroll) p.scroll = maxScroll;
}

bool App::navigatePanel(int idx, const std::string& path, const std::string& selectName,
                        std::string& error) {
    std::string norm = pathutil::normalizeAbsolute(path, "/");
    std::vector<DirEntry> out;
    if (!listDirectory(norm, out, error, showHidden_)) return false;
    Panel& p = panels_[idx];
    p.path = norm;
    p.entries = std::move(out);
    p.openError.clear();
    p.selected = 0;
    p.scroll = 0;
    std::string verr;
    statVolume(norm, p.vol, verr);
    if (!selectName.empty()) {
        for (size_t i = 0; i < p.entries.size(); ++i) {
            if (p.entries[i].name == selectName) {
                p.selected = static_cast<int>(i);
                break;
            }
        }
    }
    ensureSelectionVisible(idx);
    return true;
}

void App::refreshPanel(int idx, const std::string& selectName) {
    Panel& p = panels_[idx];
    std::vector<DirEntry> out;
    std::string err;
    if (!listDirectory(p.path, out, err, showHidden_)) {
        p.openError = err;
        p.entries.clear();
        p.selected = 0;
        p.scroll = 0;
        p.vol = VolumeInfo();
        return;
    }
    p.openError.clear();
    p.entries = std::move(out);
    std::string verr;
    statVolume(p.path, p.vol, verr);
    if (!selectName.empty()) {
        for (size_t i = 0; i < p.entries.size(); ++i) {
            if (p.entries[i].name == selectName) {
                p.selected = static_cast<int>(i);
                break;
            }
        }
    }
    if (p.selected < 0) p.selected = 0;
    if (!p.entries.empty() && p.selected >= static_cast<int>(p.entries.size())) {
        p.selected = static_cast<int>(p.entries.size()) - 1;
    }
    if (p.entries.empty()) p.selected = 0;
    ensureSelectionVisible(idx);
}

void App::refreshBoth(const std::string& selectLeft, const std::string& selectRight) {
    refreshPanel(0, selectLeft);
    refreshPanel(1, selectRight);
}

void App::refreshAfterActive(const std::string& selectName) {
    int other = 1 - active_;
    std::string otherSel = selectedName(other);
    if (active_ == 0) refreshBoth(selectName, otherSel);
    else refreshBoth(otherSel, selectName);
}

std::string App::selectedName(int i) const {
    const Panel& p = panels_[i];
    if (p.selected >= 0 && p.selected < static_cast<int>(p.entries.size())) {
        return p.entries[p.selected].name;
    }
    return std::string();
}

std::string App::selectedPath(int i) const {
    const std::string& name = selectedName(i);
    if (name.empty()) return panels_[i].path;
    return pathutil::join(panels_[i].path, name);
}

bool App::selectByName(int panel, const std::string& name) {
    if (panel < 0 || panel > 1) return false;
    Panel& p = panels_[panel];
    for (size_t i = 0; i < p.entries.size(); ++i) {
        if (p.entries[i].name == name) {
            p.selected = static_cast<int>(i);
            ensureSelectionVisible(panel);
            return true;
        }
    }
    return false;
}

bool App::isFatLike(const std::string& path) const {
    std::string t = fsTypeAt(path);
    return t == "vfat" || t == "exfat" || t == "msdos" || t == "fat" || t == "umsdos";
}

bool App::handle(Action action) {
    if (action == Action::None) return false;
    switch (mode_) {
        case Mode::Main:
            return handleMain(action);
        case Mode::Menu:
            return handleMenu(action);
        case Mode::Confirm:
            return handleConfirm(action);
        case Mode::Message:
            return handleMessage(action);
        case Mode::Keyboard:
            return handleKeyboard(action);
    }
    return false;
}

void App::moveSelection(int delta) {
    Panel& p = panels_[active_];
    if (p.entries.empty()) return;
    int n = static_cast<int>(p.entries.size());
    int ns = p.selected + delta;
    if (ns < 0) ns = 0;
    if (ns >= n) ns = n - 1;
    if (ns != p.selected) {
        p.selected = ns;
        message_.clear();
        messageIsError_ = false;
    }
    ensureSelectionVisible(active_);
}

void App::jumpPage(int dir) {
    Panel& p = panels_[active_];
    if (p.entries.empty()) return;
    int n = static_cast<int>(p.entries.size());
    int step = listRows();
    if (step < 1) step = 1;
    int ns = p.selected + dir * step;
    if (ns < 0) ns = 0;
    if (ns >= n) ns = n - 1;
    p.selected = ns;
    ensureSelectionVisible(active_);
    message_.clear();
    messageIsError_ = false;
}

bool App::goParent() {
    Panel& p = panels_[active_];
    if (p.path == "/") {
        message_ = "Ja esta na raiz do sistema.";
        messageIsError_ = false;
        return true;
    }
    std::string oldBase = pathutil::base(p.path);
    std::string par = pathutil::parent(p.path);
    std::string err;
    if (!navigatePanel(active_, par, oldBase, err)) {
        showError("Nao foi possivel voltar", {err});
    } else {
        message_.clear();
        messageIsError_ = false;
    }
    return true;
}

bool App::handleMain(Action a) {
    Panel& p = panels_[active_];
    switch (a) {
        case Action::Up:
            moveSelection(-1);
            return true;
        case Action::Down:
            moveSelection(1);
            return true;
        case Action::Left:
            if (active_ != 0) {
                active_ = 0;
                message_.clear();
                messageIsError_ = false;
            }
            return true;
        case Action::Right:
            if (active_ != 1) {
                active_ = 1;
                message_.clear();
                messageIsError_ = false;
            }
            return true;
        case Action::PageUp:
            jumpPage(-1);
            return true;
        case Action::PageDown:
            jumpPage(1);
            return true;
        case Action::Ok: {
            if (p.entries.empty()) return false;
            std::string full = selectedPath(active_);
            struct stat st;
            if (stat(full.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
                std::string err;
                if (!navigatePanel(active_, full, "", err)) {
                    showError("Nao foi possivel abrir", {err});
                } else {
                    message_.clear();
                    messageIsError_ = false;
                }
            } else {
                message_ = "Use X copiar, Y mover ou Start para o menu.";
                messageIsError_ = false;
            }
            return true;
        }
        case Action::Back:
            return goParent();
        case Action::Copy:
            initiateTransfer(false);
            return true;
        case Action::Move:
            initiateTransfer(true);
            return true;
        case Action::Menu:
            openStartMenu();
            return true;
        case Action::Places:
            openPlacesMenu();
            return true;
        case Action::None:
            return false;
    }
    return false;
}

void App::showError(const std::string& title, const std::vector<std::string>& lines) {
    msgTitle_ = title;
    msgLines_ = lines;
    message_ = "Erro: " + title;
    messageIsError_ = true;
    mode_ = Mode::Message;
}

bool App::handleMessage(Action a) {
    if (a == Action::Ok || a == Action::Back) {
        mode_ = Mode::Main;
        return true;
    }
    return false;
}

bool App::handleConfirm(Action a) {
    if (a == Action::Left) {
        if (!confirmButtons_.empty()) {
            confirmSel_ = (confirmSel_ + static_cast<int>(confirmButtons_.size()) - 1) %
                          static_cast<int>(confirmButtons_.size());
        }
        return true;
    }
    if (a == Action::Right) {
        if (!confirmButtons_.empty()) {
            confirmSel_ = (confirmSel_ + 1) % static_cast<int>(confirmButtons_.size());
        }
        return true;
    }
    if (a == Action::Back) {
        pending_.kind = PendingOp::None;
        mode_ = Mode::Main;
        message_ = "Operacao cancelada.";
        messageIsError_ = false;
        return true;
    }
    if (a == Action::Ok) {
        int sel = confirmSel_;
        PendingOp op = pending_;
        pending_ = PendingOp();
        mode_ = Mode::Main;
        if (sel <= 0 || sel >= static_cast<int>(confirmButtons_.size())) {
            message_ = "Operacao cancelada.";
            messageIsError_ = false;
            return true;
        }
        if (!validatePendingMounts(op)) return true;
        if (op.kind == PendingOp::Delete) {
            executeDelete(op.src);
        } else if (op.kind == PendingOp::OverwriteCopy) {
            executeTransfer(false, op.src, op.dst, true);
        } else if (op.kind == PendingOp::OverwriteMove) {
            executeTransfer(true, op.src, op.dst, true);
        }
        return true;
    }
    return false;
}

bool App::validatePendingMounts(const PendingOp& op) {
    bool changed = (!op.srcMount.empty() && mountIdentityAt(op.src) != op.srcMount) ||
                   (!op.dstMount.empty() && mountIdentityAt(op.dst) != op.dstMount);
    if (!changed) return true;
    std::string l = selectedName(0);
    std::string r = selectedName(1);
    refreshBoth(l, r);
    showError("TF-2 alterado",
              {"O cartao foi removido, remontado ou trocado depois da confirmacao.",
               "Operacao cancelada por seguranca."});
    return false;
}

void App::cancelPendingForMountChange() {
    pending_ = PendingOp();
    kbPurpose_ = KbPurpose::None;
    mode_ = Mode::Main;
}

void App::openStartMenu() {
    menuKind_ = MenuKind::Start;
    menuItems_.clear();
    menuItems_.push_back({"Copiar para o outro painel (X)", MenuAct::CopyOther});
    menuItems_.push_back({"Mover para o outro painel (Y)", MenuAct::MoveOther});
    menuItems_.push_back({"Renomear", MenuAct::Rename});
    menuItems_.push_back({"Nova pasta", MenuAct::NewFolder});
    menuItems_.push_back({"Apagar", MenuAct::Delete});
    menuItems_.push_back(
        {std::string("Mostrar ocultos: ") + (showHidden_ ? "sim" : "nao"), MenuAct::ToggleHidden});
    menuItems_.push_back({"Locais", MenuAct::Places});
    menuItems_.push_back({"Ajuda", MenuAct::Help});
    menuItems_.push_back({"Sair", MenuAct::Quit});
    menuLabelsView_.clear();
    for (const auto& it : menuItems_) menuLabelsView_.push_back(it.label);
    menuSel_ = 0;
    mode_ = Mode::Menu;
}

void App::openPlacesMenu() {
    menuKind_ = MenuKind::Places;
    menuItems_.clear();
    menuItems_.push_back({"Home", MenuAct::GoHome});
    menuItems_.push_back({"ROMs (HOME)", MenuAct::GoRoms});
    menuItems_.push_back({"Saves (RetroArch)", MenuAct::GoSaves});
    menuItems_.push_back({"Estados (RetroArch)", MenuAct::GoStates});
    if (policy_.isMounted(cfg_.externalPath)) {
        menuItems_.push_back({"Cartao TF-2", MenuAct::GoTF2});
    }
    menuItems_.push_back({"Raiz (somente leitura)", MenuAct::GoRoot});
    menuItems_.push_back({"Voltar", MenuAct::Close});
    menuLabelsView_.clear();
    for (const auto& it : menuItems_) menuLabelsView_.push_back(it.label);
    menuSel_ = 0;
    mode_ = Mode::Menu;
}

bool App::handleMenu(Action a) {
    if (menuItems_.empty()) {
        mode_ = Mode::Main;
        return true;
    }
    int n = static_cast<int>(menuItems_.size());
    if (a == Action::Up) {
        menuSel_ = (menuSel_ + n - 1) % n;
        return true;
    }
    if (a == Action::Down) {
        menuSel_ = (menuSel_ + 1) % n;
        return true;
    }
    if (a == Action::PageUp) {
        menuSel_ = std::max(0, menuSel_ - 5);
        return true;
    }
    if (a == Action::PageDown) {
        menuSel_ = std::min(n - 1, menuSel_ + 5);
        return true;
    }
    if (a == Action::Back) {
        mode_ = Mode::Main;
        return true;
    }
    if (a == Action::Ok) {
        MenuAct act = menuItems_[menuSel_].act;
        mode_ = Mode::Main;
        executeMenu(act);
        return true;
    }
    return false;
}

bool App::goPlace(const std::string& path, const std::string& title) {
    if (pathutil::isUnder(pathutil::normalizeAbsolute(path, "/"), cfg_.externalPath) &&
        !policy_.isMounted(cfg_.externalPath)) {
        showError(title, {"O cartao TF-2 nao esta montado."});
        return true;
    }
    std::string err;
    if (!navigatePanel(active_, path, "", err)) {
        showError(title, {"Nao foi possivel abrir:", pathutil::normalizeAbsolute(path, "/"), err});
    } else {
        message_.clear();
        messageIsError_ = false;
    }
    return true;
}

void App::executeMenu(MenuAct act) {
    switch (act) {
        case MenuAct::CopyOther:
            initiateTransfer(false);
            break;
        case MenuAct::MoveOther:
            initiateTransfer(true);
            break;
        case MenuAct::Rename:
            openRename();
            break;
        case MenuAct::NewFolder:
            openNewFolder();
            break;
        case MenuAct::Delete:
            initiateDelete();
            break;
        case MenuAct::ToggleHidden: {
            showHidden_ = !showHidden_;
            std::string l = selectedName(0);
            std::string r = selectedName(1);
            refreshBoth(l, r);
            message_ = showHidden_ ? "Arquivos ocultos exibidos." : "Arquivos ocultos ocultados.";
            messageIsError_ = false;
            break;
        }
        case MenuAct::Places:
            openPlacesMenu();
            break;
        case MenuAct::Help:
            showHelp();
            break;
        case MenuAct::Quit:
            running_ = false;
            break;
        case MenuAct::GoHome:
            goPlace(cfg_.home, "Home");
            break;
        case MenuAct::GoRoms:
            goPlace(pathutil::join(cfg_.home, "roms"), "ROMs");
            break;
        case MenuAct::GoSaves:
            goPlace(pathutil::join(cfg_.home, ".config/retroarch/saves"), "Saves");
            break;
        case MenuAct::GoStates:
            goPlace(pathutil::join(cfg_.home, ".config/retroarch/states"), "Estados");
            break;
        case MenuAct::GoTF2:
            goPlace(cfg_.externalPath, "Cartao TF-2");
            break;
        case MenuAct::GoRoot:
            goPlace("/", "Raiz");
            break;
        case MenuAct::Close:
        case MenuAct::None:
            break;
    }
}

void App::showHelp() {
    msgTitle_ = "Ajuda";
    msgLines_ = {
        "Controle:",
        "  D-pad / stick  move a selecao",
        "  Esquerda/Direita troca de painel",
        "  A  abre pasta / confirma",
        "  B  volta para a pasta anterior",
        "  X  copia para o outro painel",
        "  Y  move para o outro painel",
        "  L / R  pagina para cima/baixo",
        "  Select  menu de locais",
        "  Start  menu de acoes",
        "",
        "Apagar e substituir pedem confirmacao.",
        "FAT/exFAT nao tem lixeira: nao ha como desfazer.",
        "Escrita permitida so em Home e no cartao TF-2."
    };
    mode_ = Mode::Message;
}

void App::openRename() {
    if (selectedName(active_).empty()) return;
    kb_ = VirtualKeyboard(selectedName(active_));
    kbTitle_ = "Renomear";
    kbPrompt_ = "Novo nome:";
    kbError_.clear();
    kbPurpose_ = KbPurpose::Rename;
    kbTarget_ = selectedPath(active_);
    mode_ = Mode::Keyboard;
}

void App::openNewFolder() {
    std::string probe = pathutil::join(panels_[active_].path, ".glosfiles-nova-pasta");
    std::string reason;
    if (!policy_.isWritable(probe, reason)) {
        showError("Nova pasta", {reason});
        return;
    }
    kb_ = VirtualKeyboard("");
    kbTitle_ = "Nova pasta";
    kbPrompt_ = "Nome da pasta:";
    kbError_.clear();
    kbPurpose_ = KbPurpose::NewFolder;
    kbTarget_ = panels_[active_].path;
    mode_ = Mode::Keyboard;
}

bool App::handleKeyboard(Action a) {
    switch (a) {
        case Action::Up:
            kb_.moveUp();
            return true;
        case Action::Down:
            kb_.moveDown();
            return true;
        case Action::Left:
            kb_.moveLeft();
            return true;
        case Action::Right:
            kb_.moveRight();
            return true;
        case Action::Ok: {
            KbResult r = kb_.activate();
            if (r == KbResult::Submit) {
                submitKeyboard();
            } else if (r == KbResult::Cancel) {
                mode_ = Mode::Main;
                message_ = "Operacao cancelada.";
                messageIsError_ = false;
            }
            return true;
        }
        case Action::Back:
            mode_ = Mode::Main;
            message_ = "Operacao cancelada.";
            messageIsError_ = false;
            return true;
        default:
            return false;
    }
}

void App::submitKeyboard() {
    std::string name = kb_.text();
    if (kbPurpose_ == KbPurpose::Rename) {
        std::string oldPath = kbTarget_;
        std::string parentDir = pathutil::parent(oldPath);
        std::string oldName = pathutil::base(oldPath);
        if (name == oldName) {
            mode_ = Mode::Main;
            message_ = "Nada alterado.";
            messageIsError_ = false;
            return;
        }
        std::string err;
        if (!validateName(name, isFatLike(parentDir), err)) {
            kbError_ = err;
            return;
        }
        std::string dst = pathutil::join(parentDir, name);
        std::string reason;
        if (!policy_.isWritable(oldPath, reason)) {
            mode_ = Mode::Main;
            showError("Operacao nao permitida", {reason});
            return;
        }
        if (!policy_.isWritable(dst, reason)) {
            mode_ = Mode::Main;
            showError("Operacao nao permitida", {reason});
            return;
        }
        FsResult r = renamePath(oldPath, dst);
        if (!r.ok) {
            mode_ = Mode::Main;
            refreshAfterActive("");
            showError("Nao foi possivel renomear", {r.error});
            return;
        }
        mode_ = Mode::Main;
        refreshAfterActive(name);
        message_ = "Renomeado para: " + name;
        messageIsError_ = false;
        return;
    }
    if (kbPurpose_ == KbPurpose::NewFolder) {
        std::string dir = kbTarget_;
        std::string err;
        if (!validateName(name, isFatLike(dir), err)) {
            kbError_ = err;
            return;
        }
        std::string dst = pathutil::join(dir, name);
        std::string reason;
        if (!policy_.isWritable(dst, reason)) {
            mode_ = Mode::Main;
            showError("Operacao nao permitida", {reason});
            return;
        }
        FsResult r = createDirectory(dst);
        if (!r.ok) {
            mode_ = Mode::Main;
            refreshAfterActive("");
            showError("Nao foi possivel criar a pasta", {r.error});
            return;
        }
        mode_ = Mode::Main;
        refreshAfterActive(name);
        message_ = "Pasta criada: " + name;
        messageIsError_ = false;
        return;
    }
    mode_ = Mode::Main;
}

bool App::requireWritable(const std::string& path, const std::string& title) {
    std::string reason;
    if (!policy_.isWritable(path, reason)) {
        showError(title, {reason});
        return false;
    }
    return true;
}

void App::initiateDelete() {
    if (selectedName(active_).empty()) return;
    const Panel& p = panels_[active_];
    const DirEntry& e = p.entries[p.selected];
    std::string target = selectedPath(active_);
    if (!requireWritable(target, "Operacao nao permitida")) return;
    pending_.kind = PendingOp::Delete;
    pending_.src = target;
    pending_.dst.clear();
    pending_.srcMount = mountIdentityAt(target);
    pending_.dstMount.clear();
    confirmTitle_ = "Apagar";
    confirmLines_.clear();
    if (e.isDir) {
        confirmLines_.push_back("Apagar a pasta e TODO o contenido:");
    } else {
        confirmLines_.push_back("Apagar o arquivo:");
    }
    confirmLines_.push_back(e.name);
    confirmLines_.push_back("Sem lixeira. Nao pode ser desfeito.");
    confirmButtons_ = {"Cancelar", "Apagar"};
    confirmSel_ = 0;
    mode_ = Mode::Confirm;
}

bool App::checkSpace(const std::string& src, const std::string& dst, bool move,
                     const DirEntry& entry) {
    (void)entry;
    bool needSpace = true;
    if (move) {
        struct stat sst, dstParentSt;
        if (stat(src.c_str(), &sst) == 0 &&
            stat(pathutil::parent(dst).c_str(), &dstParentSt) == 0 &&
            sst.st_dev == dstParentSt.st_dev) {
            needSpace = false;
        }
    }
    if (!needSpace) return true;
    std::string err;
    uint64_t total = treeSize(src, err);
    if (total == UINT64_MAX) {
        showError(move ? "Mover" : "Copiar", {err.empty() ? "Nao foi possivel ler a origem." : err});
        return false;
    }
    VolumeInfo vol;
    if (!statVolume(pathutil::parent(dst), vol, err)) {
        showError(move ? "Mover" : "Copiar", {err});
        return false;
    }
    if (total > vol.freeAvail) {
        showError("Espaco insuficiente",
                  {"Precisa: " + pathutil::formatSize(total),
                   "Livre: " + pathutil::formatSize(vol.freeAvail)});
        return false;
    }
    return true;
}

void App::initiateTransfer(bool move) {
    if (selectedName(active_).empty()) return;
    int srcIdx = active_;
    int dstIdx = 1 - active_;
    const Panel& srcP = panels_[srcIdx];
    const Panel& dstP = panels_[dstIdx];
    const DirEntry& e = srcP.entries[srcP.selected];
    std::string src = pathutil::join(srcP.path, e.name);
    std::string dst = pathutil::join(dstP.path, e.name);
    if (src == dst) {
        message_ = "Origem e destino iguais.";
        messageIsError_ = true;
        return;
    }
    if (!dstP.openError.empty()) {
        showError(move ? "Mover" : "Copiar", {"O painel de destino nao esta disponivel:", dstP.openError});
        return;
    }
    std::string reason;
    if (!policy_.isWritable(dst, reason)) {
        showError("Operacao nao permitida", {reason});
        return;
    }
    if (move && !policy_.isWritable(src, reason)) {
        showError("Operacao nao permitida", {reason});
        return;
    }
    struct stat dstSt;
    bool dstExists = (lstat(dst.c_str(), &dstSt) == 0);
    if (dstExists) {
        // Pasta no destino nunca e substituida automaticamente; recusa antes de
        // pedir confirmacao (inclusive quando a origem e um arquivo).
        if (e.isDir || S_ISDIR(dstSt.st_mode)) {
            showError(move ? "Mover" : "Copiar",
                      {"Destino ja existe:", dst, "Apague ou renomeie o destino antes."});
            return;
        }
        if (!checkSpace(src, dst, move, e)) return;
        pending_.kind = move ? PendingOp::OverwriteMove : PendingOp::OverwriteCopy;
        pending_.src = src;
        pending_.dst = dst;
        pending_.srcMount = mountIdentityAt(src);
        pending_.dstMount = mountIdentityAt(dst);
        confirmTitle_ = move ? "Mover" : "Copiar";
        confirmLines_ = {"Destino ja existe:", pathutil::base(dst), "Substituir o arquivo?"};
        confirmButtons_ = {"Cancelar", "Substituir"};
        confirmSel_ = 0;
        mode_ = Mode::Confirm;
        return;
    }
    if (!checkSpace(src, dst, move, e)) return;
    executeTransfer(move, src, dst, false);
}

void App::executeTransfer(bool move, const std::string& src, const std::string& dst,
                          bool overwrite) {
    std::string reason;
    if (!policy_.isWritable(dst, reason) || (move && !policy_.isWritable(src, reason))) {
        std::string l = selectedName(0);
        std::string r = selectedName(1);
        refreshBoth(l, r);
        showError("Operacao nao permitida", {reason});
        return;
    }
    progress_.active = true;
    progress_.title = move ? "Movendo" : "Copiando";
    progress_.current = pathutil::base(src);
    progress_.done = 0;
    progress_.total = 0;
    lastRepaintMs_ = 0;

    OpCallbacks cb;
    cb.progress = [this](uint64_t done, uint64_t total, const std::string& current) {
        progress_.done = done;
        progress_.total = total;
        progress_.current = current;
        if (repaintHook_) {
            uint64_t now = steadyMs();
            bool finished = (total > 0 && done >= total);
            if (now - lastRepaintMs_ >= 66 || finished) {
                lastRepaintMs_ = now;
                repaintHook_();
            }
        }
    };
    cb.cancelled = [this]() {
        if (!cancelHook_) return false;
        return cancelHook_();
    };

    FsResult r = move ? movePath(src, dst, overwrite, cb) : copyPath(src, dst, overwrite, cb);
    progress_.active = false;

    std::string srcName = pathutil::base(src);
    std::string dstName = pathutil::base(dst);
    std::string leftSel, rightSel;
    if (active_ == 0) {
        leftSel = move ? "" : srcName;
        rightSel = dstName;
    } else {
        leftSel = dstName;
        rightSel = move ? "" : srcName;
    }
    refreshBoth(leftSel, rightSel);

    if (r.ok) {
        message_ = (move ? "Movido: " : "Copiado: ") + dstName;
        messageIsError_ = false;
    } else if (r.cancelled) {
        message_ = "Operacao cancelada.";
        messageIsError_ = false;
    } else {
        showError(move ? "Mover" : "Copiar", {r.error});
    }
}

void App::executeDelete(const std::string& target) {
    std::string reason;
    if (!policy_.isWritable(target, reason)) {
        refreshBoth(selectedName(0), selectedName(1));
        showError("Operacao nao permitida", {reason});
        return;
    }
    std::string name = pathutil::base(target);
    FsResult r = removePath(target);
    refreshAfterActive("");
    if (r.ok) {
        message_ = "Apagado: " + name;
        messageIsError_ = false;
    } else {
        showError("Apagar", {r.error});
    }
}

bool App::tick() {
    bool changed = false;
    if (policy_.isMounted(cfg_.externalPath)) return false;
    for (int i = 0; i < 2; ++i) {
        if (pathutil::isUnder(panels_[i].path, cfg_.externalPath)) {
            std::string err;
            if (!navigatePanel(i, cfg_.home, "", err)) navigatePanel(i, "/", "", err);
            message_ = "Cartao TF-2 removido. Painel voltou para Home.";
            messageIsError_ = true;
            changed = true;
        }
    }
    bool pendingExternal = pending_.kind != PendingOp::None &&
                           (pathutil::isUnder(pending_.src, cfg_.externalPath) ||
                            pathutil::isUnder(pending_.dst, cfg_.externalPath));
    bool keyboardExternal = mode_ == Mode::Keyboard &&
                            pathutil::isUnder(kbTarget_, cfg_.externalPath);
    if ((mode_ == Mode::Confirm && pendingExternal) || keyboardExternal) {
        cancelPendingForMountChange();
        message_ = "Cartao TF-2 removido. Operacao cancelada por seguranca.";
        messageIsError_ = true;
        changed = true;
    }
    return changed;
}

void App::draw(Canvas& c) const {
    c.clear();
    drawMain(c);
    if (progress_.active) {
        drawProgress(c);
    } else if (mode_ == Mode::Menu) {
        drawMenu(c);
    } else if (mode_ == Mode::Message) {
        drawMessage(c);
    } else if (mode_ == Mode::Confirm) {
        drawConfirm(c);
    } else if (mode_ == Mode::Keyboard) {
        drawKeyboard(c);
    }
}

void App::drawMain(Canvas& c) const {
    int W = c.width();
    int H = c.height();
    int rows = H - 6;
    if (rows < 1) rows = 1;
    int leftW = (W - 1) / 2;
    if (leftW < 10) leftW = 10;
    int rightW = W - 1 - leftW;
    if (rightW < 1) rightW = 1;

    // Barra de titulo
    const Panel& ap = panels_[active_];
    std::string freeText = "Livre: ?";
    if (ap.vol.ok) freeText = "Livre: " + pathutil::formatSize(ap.vol.freeAvail);
    std::string titleLeft = " Explorador R36S - goodluckOS";
    c.fillRect(0, 0, W, 1, ' ', ST_INVERSE | ST_BOLD);
    c.text(0, 0, titleLeft, ST_INVERSE | ST_BOLD, W);
    int fw = static_cast<int>(pathutil::displayWidth(freeText));
    if (W > fw + 1) {
        c.text(W - fw - 1, 0, freeText, ST_INVERSE | ST_BOLD, fw);
    }

    auto drawPanel = [&](int idx, int x, int w) {
        const Panel& p = panels_[idx];
        bool writable = false;
        {
            std::string reason;
            writable = policy_.isWritable(pathutil::join(p.path, ".glosfiles-probe"), reason);
        }
        std::string hdr = std::string(idx == active_ ? "* " : "  ") + (idx == 0 ? "A" : "B") +
                          ": " + p.path;
        if (!writable) hdr += " [RO]";
        uint8_t hstyle = (idx == active_) ? (ST_INVERSE | ST_BOLD) : (ST_CYAN | ST_BOLD);
        c.fillRect(x, 1, w, 1, ' ', hstyle);
        c.text(x, 1, pathutil::fitLeft(hdr, static_cast<size_t>(w)), hstyle, w);

        int nameW = w - 19;
        if (nameW < 1) nameW = 1;
        std::string cols = pathutil::padRight("Nome", static_cast<size_t>(nameW)) + " T " +
                           pathutil::padLeft("Tam", 7) + " " + pathutil::padRight("Data", 8);
        c.text(x, 2, cols, ST_CYAN | ST_BOLD, w);

        for (int r = 0; r < rows; ++r) {
            int y = 3 + r;
            if (y >= H - 3) break;
            int idxEnt = p.scroll + r;
            if (idxEnt >= 0 && idxEnt < static_cast<int>(p.entries.size())) {
                const DirEntry& e = p.entries[idxEnt];
                std::string nameField;
                if (e.isDir) {
                    nameField = pathutil::fitRight(e.name, static_cast<size_t>(std::max(1, nameW - 1))) + "/";
                } else if (e.isSymlink) {
                    nameField = pathutil::fitRight(e.name, static_cast<size_t>(std::max(1, nameW - 1))) + "@";
                } else if (e.isRegular && (e.mode & 0111)) {
                    nameField = pathutil::fitRight(e.name, static_cast<size_t>(std::max(1, nameW - 1))) + "*";
                } else {
                    nameField = pathutil::fitRight(e.name, static_cast<size_t>(nameW));
                }
                nameField = pathutil::padRight(nameField, static_cast<size_t>(nameW));
                std::string sz = e.isDir ? "<DIR>" : pathutil::formatSize(e.size);
                std::string line = nameField + " " + std::string(1, static_cast<char>(e.typeChar())) +
                                   " " + pathutil::padLeft(sz, 7) + " " +
                                   pathutil::formatDate(e.mtime, false);
                bool selected = (idxEnt == p.selected);
                uint8_t style = 0;
                if (selected && idx == active_) style = ST_INVERSE | ST_BOLD;
                else if (selected) style = ST_BOLD;
                c.fillRect(x, y, w, 1, ' ', style);
                c.text(x, y, line, style, w);
            } else if (r == 0) {
                if (!p.openError.empty()) {
                    c.text(x, y, pathutil::fitRight("(erro) " + p.openError, static_cast<size_t>(w)),
                           ST_RED, w);
                } else {
                    c.text(x, y, "(vazio)", ST_DIM, w);
                }
            }
        }
    };

    drawPanel(0, 0, leftW);
    for (int y = 1; y < H - 2; ++y) {
        if (leftW < W) c.set(leftW, y, '|', ST_DIM);
    }
    drawPanel(1, leftW + 1, rightW);

    // Linha de detalhes
    int detailY = H - 3;
    if (detailY >= 0) {
        std::string detail;
        const Panel& p = panels_[active_];
        if (!selectedName(active_).empty()) {
            const DirEntry& e = p.entries[p.selected];
            std::string tipo = e.isDir ? "pasta" : e.isSymlink ? "link" : e.isRegular ? "arquivo" : "outro";
            std::string tam = e.isDir ? "-" : pathutil::formatSize(e.size);
            detail = "Selecionado: " + e.name + (e.isDir ? "/" : "") + " | tipo: " + tipo +
                     " | tam: " + tam + " | " + pathutil::formatDateTime(e.mtime);
        } else {
            detail = "Selecionado: (nenhum)";
        }
        c.fillRect(0, detailY, W, 1, ' ', ST_DIM);
        c.text(0, detailY, pathutil::fitRight(detail, static_cast<size_t>(W)), ST_DIM, W);
    }

    // Linha de mensagem
    int msgY = H - 2;
    if (msgY >= 0) {
        c.fillRect(0, msgY, W, 1, ' ', ST_NONE);
        if (!message_.empty()) {
            uint8_t st = messageIsError_ ? ST_RED : ST_GREEN;
            c.text(0, msgY, pathutil::fitRight(message_, static_cast<size_t>(W)), st, W);
        }
    }

    // Dicas
    int hintY = H - 1;
    if (hintY >= 0) {
        std::string hints = "A Abrir  B Voltar  X Copiar  Y Mover  L/R Pagina  Select Locais  Start Menu";
        c.fillRect(0, hintY, W, 1, ' ', ST_INVERSE);
        c.text(0, hintY, pathutil::fitRight(hints, static_cast<size_t>(W)), ST_INVERSE, W);
    }
}

void App::drawMenu(Canvas& c) const {
    if (menuItems_.empty()) return;
    int W = c.width();
    int H = c.height();
    int maxLabel = 0;
    for (const auto& it : menuItems_) {
        maxLabel = std::max(maxLabel, static_cast<int>(pathutil::displayWidth(it.label)));
    }
    int boxW = std::min(W - 2, std::max(34, maxLabel + 8));
    int maxVisible = std::max(1, H - 6);
    int visible = std::min(static_cast<int>(menuItems_.size()), maxVisible);
    int boxH = visible + 3;
    int x = std::max(0, (W - boxW) / 2);
    int y = std::max(0, (H - boxH) / 2);
    drawBox(c, x, y, boxW, boxH, menuKind_ == MenuKind::Start ? "Menu" : "Locais");
    int top = 0;
    if (menuSel_ >= visible) top = menuSel_ - visible + 1;
    if (top < 0) top = 0;
    for (int r = 0; r < visible; ++r) {
        int idx = top + r;
        if (idx >= static_cast<int>(menuItems_.size())) break;
        std::string label = (idx == menuSel_ ? "> " : "  ") + menuItems_[idx].label;
        uint8_t st = (idx == menuSel_) ? (ST_INVERSE | ST_BOLD) : ST_NONE;
        c.fillRect(x + 2, y + 1 + r, boxW - 4, 1, ' ', st);
        c.text(x + 2, y + 1 + r, pathutil::fitRight(label, static_cast<size_t>(boxW - 4)), st, boxW - 4);
    }
    c.text(x + 2, y + boxH - 2, pathutil::fitRight("A Escolher   B Fechar", static_cast<size_t>(boxW - 4)),
           ST_DIM, boxW - 4);
}

void App::drawMessage(Canvas& c) const {
    int W = c.width();
    int H = c.height();
    size_t maxLine = 0;
    for (const auto& l : msgLines_) maxLine = std::max(maxLine, pathutil::displayWidth(l));
    int boxW = std::min(W - 2, std::max(36, static_cast<int>(maxLine) + 6));
    if (boxW < 10) boxW = W - 2;
    int innerW = boxW - 4;
    if (innerW < 1) innerW = 1;
    std::vector<std::string> lines;
    for (const auto& l : msgLines_) {
        auto wl = wrapText(l, static_cast<size_t>(innerW));
        lines.insert(lines.end(), wl.begin(), wl.end());
    }
    if (lines.empty()) lines.push_back("");
    int maxLines = std::max(1, H - 4);
    if (static_cast<int>(lines.size()) > maxLines) {
        lines.resize(static_cast<size_t>(maxLines));
        if (!lines.empty()) lines.back() = "...";
    }
    int boxH = static_cast<int>(lines.size()) + 3;
    int x = std::max(0, (W - boxW) / 2);
    int y = std::max(0, (H - boxH) / 2);
    drawBox(c, x, y, boxW, boxH, msgTitle_);
    for (size_t i = 0; i < lines.size(); ++i) {
        uint8_t st = (msgTitle_ == "Ajuda") ? ST_NONE : ST_NONE;
        c.text(x + 2, y + 1 + static_cast<int>(i),
               pathutil::fitRight(lines[i], static_cast<size_t>(innerW)), st, innerW);
    }
    c.text(x + 2, y + boxH - 2,
           centerText("A Continuar", innerW), ST_YELLOW, innerW);
}

void App::drawConfirm(Canvas& c) const {
    int W = c.width();
    int H = c.height();
    size_t maxLine = 0;
    for (const auto& l : confirmLines_) maxLine = std::max(maxLine, pathutil::displayWidth(l));
    int boxW = std::min(W - 2, std::max(38, static_cast<int>(maxLine) + 8));
    if (boxW < 12) boxW = W - 2;
    int innerW = boxW - 4;
    if (innerW < 1) innerW = 1;
    std::vector<std::string> lines;
    for (const auto& l : confirmLines_) {
        auto wl = wrapText(l, static_cast<size_t>(innerW));
        lines.insert(lines.end(), wl.begin(), wl.end());
    }
    if (lines.empty()) lines.push_back("");
    int boxH = static_cast<int>(lines.size()) + 4;
    int x = std::max(0, (W - boxW) / 2);
    int y = std::max(0, (H - boxH) / 2);
    drawBox(c, x, y, boxW, boxH, confirmTitle_);
    for (size_t i = 0; i < lines.size(); ++i) {
        c.text(x + 2, y + 1 + static_cast<int>(i),
               pathutil::fitRight(lines[i], static_cast<size_t>(innerW)), ST_NONE, innerW);
    }
    // Botoes
    std::string plain;
    for (size_t i = 0; i < confirmButtons_.size(); ++i) {
        if (i) plain += "  ";
        plain += "[ " + confirmButtons_[i] + " ]";
    }
    int totalW = static_cast<int>(pathutil::displayWidth(plain));
    int bx = x + std::max(0, (boxW - totalW) / 2);
    int by = y + 1 + static_cast<int>(lines.size());
    for (size_t i = 0; i < confirmButtons_.size(); ++i) {
        std::string label = "[ " + confirmButtons_[i] + " ]";
        uint8_t st = (static_cast<int>(i) == confirmSel_) ? (ST_INVERSE | ST_BOLD) : ST_NONE;
        int lw = static_cast<int>(pathutil::displayWidth(label));
        c.fillRect(bx, by, lw, 1, ' ', st);
        c.text(bx, by, label, st, lw);
        bx += lw + 2;
    }
    c.text(x + 2, y + boxH - 2, centerText("A Confirma   B Cancela", innerW), ST_DIM, innerW);
}

void App::drawKeyboard(Canvas& c) const {
    int W = c.width();
    int H = c.height();
    int boxW = std::min(W - 2, 64);
    if (boxW < 30) boxW = W - 2;
    int boxH = 12;
    if (boxH > H - 1) boxH = H - 1;
    int x = std::max(0, (W - boxW) / 2);
    int y = std::max(0, (H - boxH) / 2);
    drawBox(c, x, y, boxW, boxH, kbTitle_);
    int innerW = boxW - 4;
    if (innerW < 1) innerW = 1;
    int tx = x + 2;
    c.text(tx, y + 1, pathutil::fitRight(kbPrompt_, static_cast<size_t>(innerW)), ST_NONE, innerW);

    // Campo de texto com marcador de cursor '|' (rola para manter o cursor visivel)
    std::string full = kb_.text();
    size_t caret = kb_.caret();
    if (caret > full.size()) caret = full.size();
    std::string shown = fieldAroundCaret(full, caret, static_cast<size_t>(innerW));
    c.fillRect(tx, y + 2, innerW, 1, ' ', ST_INVERSE);
    c.text(tx, y + 2, shown, ST_INVERSE, innerW);

    std::string status;
    uint8_t st = ST_CYAN;
    if (!kbError_.empty()) {
        status = kbError_;
        st = ST_RED;
    } else if (kb_.shift()) {
        status = "MAIUSCULAS";
        st = ST_YELLOW;
    } else if (kb_.page() == 1) {
        status = "Simbolos";
        st = ST_CYAN;
    }
    c.text(tx, y + 3, pathutil::fitRight(status, static_cast<size_t>(innerW)), st, innerW);

    const auto& rows = kb_.rows();
    int ky = y + 4;
    for (size_t r = 0; r < rows.size() && ky + static_cast<int>(r) < y + boxH - 2; ++r) {
        int totalW = 0;
        for (const auto& k : rows[r]) totalW += k.width;
        int sx = x + std::max(0, (boxW - totalW) / 2);
        int cx = sx;
        for (size_t col = 0; col < rows[r].size(); ++col) {
            const VKey& k = rows[r][col];
            int labelW = k.width - 2;
            std::string inner = centerText(k.label, labelW);
            std::string label = "[" + inner + "]";
            bool sel = (static_cast<int>(r) == kb_.selRow() &&
                        static_cast<int>(col) == kb_.selCol());
            uint8_t kst = sel ? (ST_INVERSE | ST_BOLD) : ST_NONE;
            c.fillRect(cx, ky + static_cast<int>(r), k.width, 1, ' ', kst);
            c.text(cx, ky + static_cast<int>(r), pathutil::fitRight(label, static_cast<size_t>(k.width)),
                   kst, k.width);
            cx += k.width;
        }
    }
    if (y + 10 < y + boxH - 1) {
        c.text(tx, y + 10,
               pathutil::fitRight("A Teclar  B Cancelar  Setas navegam", static_cast<size_t>(innerW)),
               ST_DIM, innerW);
    }
}

void App::drawProgress(Canvas& c) const {
    int W = c.width();
    int H = c.height();
    int boxW = std::min(W - 2, 60);
    if (boxW < 20) boxW = W - 2;
    int boxH = 7;
    if (boxH > H - 1) boxH = H - 1;
    int x = std::max(0, (W - boxW) / 2);
    int y = std::max(0, (H - boxH) / 2);
    drawBox(c, x, y, boxW, boxH, progress_.title);
    int innerW = boxW - 4;
    if (innerW < 1) innerW = 1;
    std::string line1 = progress_.current;
    c.text(x + 2, y + 1, pathutil::fitRight(line1, static_cast<size_t>(innerW)), ST_BOLD, innerW);

    int pct = 0;
    if (progress_.total > 0) {
        uint64_t p = (progress_.done * 100) / progress_.total;
        pct = static_cast<int>(std::min<uint64_t>(100, p));
    }
    int barW = std::max(1, boxW - 12);
    int filled = (pct * barW) / 100;
    if (filled > barW) filled = barW;
    std::string bar = "[" + std::string(static_cast<size_t>(filled), '#') +
                      std::string(static_cast<size_t>(barW - filled), '.') + "]";
    c.text(x + 2, y + 2, pathutil::fitRight(bar, static_cast<size_t>(innerW)), ST_CYAN, innerW);
    std::string bytes = pathutil::formatSize(progress_.done) + " / " +
                        (progress_.total > 0 ? pathutil::formatSize(progress_.total) : "?") +
                        "  (" + std::to_string(pct) + "%)";
    c.text(x + 2, y + 3, pathutil::fitRight(bytes, static_cast<size_t>(innerW)), ST_NONE, innerW);
    c.text(x + 2, y + 5, centerText("B Cancela", innerW), ST_YELLOW, innerW);
}
