// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 Guilherme de Menezes Furtado

#include "app.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>

#include "pathutil.hpp"
#include "zipops.hpp"

namespace {

bool endsWithZip(const std::string& name) {
    if (name.size() < 4) return false;
    std::string suf = name.substr(name.size() - 4);
    for (char& c : suf) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return suf == ".zip";
}

uint64_t steadyMs() {
    using namespace std::chrono;
    return static_cast<uint64_t>(
        duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

// Letreiro do nome selecionado: pausa no inicio, anda uma coluna por passo,
// pausa no fim e recomeca. Nao muda o layout nem rouba linhas da lista.
constexpr uint64_t kMarqueeStartMs = 1800;
constexpr uint64_t kMarqueeStepMs = 120;
constexpr uint64_t kMarqueeEndMs = 1200;

// Cursor do teclado virtual: visivel/apagado a cada meio segundo.
constexpr uint64_t kCursorBlinkMs = 530;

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
        size_t next = pathutil::nextCharPos(text, pos);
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

// Campo do teclado virtual: texto com o cursor '|' quando visivel (no blink a
// celula vira espaco). Se o nome nao couber, a janela rola para a esquerda ate
// o cursor aparecer, sem mudar de posicao quando o cursor pisca.
std::string fieldAroundCaret(const std::string& text, size_t caret, size_t width,
                             bool showCursor) {
    if (width == 0) return std::string();
    if (caret > text.size()) caret = text.size();
    std::string marked = text.substr(0, caret) + (showCursor ? "|" : " ") + text.substr(caret);
    if (pathutil::displayWidth(marked) <= width) return pathutil::padRight(marked, width);
    size_t caretCol = pathutil::displayWidth(text.substr(0, caret));
    size_t start = (caretCol >= width) ? caretCol - width + 1 : 0;
    return pathutil::padRight(pathutil::sliceColumns(marked, start, width), width);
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
      showHidden_(cfg.showHidden),
      lang_(cfg.lang) {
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

void App::setLanguageHook(std::function<void(Lang)> hook) {
    languageHook_ = std::move(hook);
}

void App::setTerminalSize(int cols, int rows) {
    viewCols_ = cols < 1 ? 1 : cols;
    termCols_ = cols < 20 ? 20 : cols;
    termRows_ = rows < 10 ? 10 : rows;
    ensureSelectionVisible(0);
    ensureSelectionVisible(1);
    if (mode_ == Mode::Viewer && !refreshViewerLines()) {
        closeViewer();
        message_ = T("Leitor fechado: o arquivo tem linhas demais para a nova largura.",
                     "Viewer closed: the file has too many lines for the new width.");
        messageIsError_ = true;
    }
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
    if (!listDirectory(norm, out, error, showHidden_, lang_)) return false;
    Panel& p = panels_[idx];
    p.path = norm;
    p.entries = std::move(out);
    p.openError.clear();
    p.selected = 0;
    p.scroll = 0;
    std::string verr;
    statVolume(norm, p.vol, verr, lang_);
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
    if (!listDirectory(p.path, out, err, showHidden_, lang_)) {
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
    statVolume(p.path, p.vol, verr, lang_);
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
        case Mode::Viewer:
            return handleViewer(action);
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
        message_ = T("Ja esta na raiz do sistema.", "Already at the system root.");
        messageIsError_ = false;
        return true;
    }
    std::string oldBase = pathutil::base(p.path);
    std::string par = pathutil::parent(p.path);
    std::string err;
    if (!navigatePanel(active_, par, oldBase, err)) {
        showError(T("Nao foi possivel voltar", "Could not go back"), {err});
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
                    showError(T("Nao foi possivel abrir", "Could not open"), {err});
                } else {
                    message_.clear();
                    messageIsError_ = false;
                }
            } else {
                openViewer();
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
    message_ = std::string(T("Erro: ", "Error: ")) + title;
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
        message_ = T("Operacao cancelada.", "Operation cancelled.");
        messageIsError_ = false;
        return true;
    }
    if (a == Action::Ok) {
        int sel = confirmSel_;
        PendingOp op = pending_;
        pending_ = PendingOp();
        mode_ = Mode::Main;
        if (sel <= 0 || sel >= static_cast<int>(confirmButtons_.size())) {
            message_ = T("Operacao cancelada.", "Operation cancelled.");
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
    showError(T("TF-2 alterado", "TF-2 changed"),
              {T("O cartao foi removido, remontado ou trocado depois da confirmacao.",
                 "The card was removed, remounted, or swapped after confirmation."),
               T("Operacao cancelada por seguranca.", "Operation cancelled for safety.")});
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
    menuItems_.push_back({T("Copiar para o outro painel (X)", "Copy to other panel (X)"),
                          MenuAct::CopyOther});
    menuItems_.push_back({T("Mover para o outro painel (Y)", "Move to other panel (Y)"),
                          MenuAct::MoveOther});
    menuItems_.push_back({T("Renomear", "Rename"), MenuAct::Rename});
    menuItems_.push_back({T("Nova pasta", "New folder"), MenuAct::NewFolder});
    menuItems_.push_back({T("Apagar", "Delete"), MenuAct::Delete});
    menuItems_.push_back({T("Extrair ZIP", "Extract ZIP"), MenuAct::ExtractZip});
    menuItems_.push_back({T("Compactar em ZIP", "Compress to ZIP"), MenuAct::CompressZip});
    menuItems_.push_back(
        {std::string(T("Mostrar ocultos: ", "Show hidden: ")) +
             T(showHidden_ ? "sim" : "nao", showHidden_ ? "yes" : "no"),
         MenuAct::ToggleHidden});
    menuItems_.push_back({T("Locais", "Places"), MenuAct::Places});
    menuItems_.push_back({T("Idioma / Language: Portugues", "Language / Idioma: English"),
                          MenuAct::ToggleLanguage});
    menuItems_.push_back({T("Ajuda", "Help"), MenuAct::Help});
    menuItems_.push_back({T("Sair", "Exit"), MenuAct::Quit});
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
    menuItems_.push_back({T("Estados (RetroArch)", "States (RetroArch)"), MenuAct::GoStates});
    if (policy_.isMounted(cfg_.externalPath)) {
        menuItems_.push_back({T("Cartao TF-2", "TF-2 card"), MenuAct::GoTF2});
    }
    menuItems_.push_back({T("Raiz (somente leitura)", "Root (read-only)"), MenuAct::GoRoot});
    menuItems_.push_back({T("Voltar", "Back"), MenuAct::Close});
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
        showError(title, {T("O cartao TF-2 nao esta montado.", "TF-2 card is not mounted.")});
        return true;
    }
    std::string err;
    if (!navigatePanel(active_, path, "", err)) {
        showError(title, {T("Nao foi possivel abrir:", "Could not open:"),
                          pathutil::normalizeAbsolute(path, "/"), err});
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
        case MenuAct::ExtractZip:
            executeZipExtract();
            break;
        case MenuAct::CompressZip:
            executeZipCreate();
            break;
        case MenuAct::ToggleHidden: {
            showHidden_ = !showHidden_;
            std::string l = selectedName(0);
            std::string r = selectedName(1);
            refreshBoth(l, r);
            message_ = showHidden_
                           ? T("Arquivos ocultos exibidos.", "Hidden files shown.")
                           : T("Arquivos ocultos ocultados.", "Hidden files hidden.");
            messageIsError_ = false;
            break;
        }
        case MenuAct::Places:
            openPlacesMenu();
            break;
        case MenuAct::ToggleLanguage:
            toggleLanguage();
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
            goPlace(pathutil::join(cfg_.home, ".config/retroarch/states"),
                    T("Estados", "States"));
            break;
        case MenuAct::GoTF2:
            goPlace(cfg_.externalPath, T("Cartao TF-2", "TF-2 card"));
            break;
        case MenuAct::GoRoot:
            goPlace("/", T("Raiz", "Root"));
            break;
        case MenuAct::Close:
        case MenuAct::None:
            break;
    }
}

void App::showHelp() {
    msgTitle_ = T("Ajuda", "Help");
    if (lang_ == Lang::En) {
        msgLines_ = {
            "Controls:",
            "  D-pad / stick  move selection",
            "  Left/Right  switch panel",
            "  A  open folder / read text file / confirm",
            "  B  back to parent folder",
            "  X  copy to other panel",
            "  Y  move to other panel",
            "  L / R  page up/down (text cursor while typing)",
            "  Select  places menu",
            "  Start  actions menu (incl. language and ZIP)",
            "",
            "Delete and replace ask for confirmation.",
            "FAT/exFAT has no trash: it cannot be undone.",
            "Writing allowed only in Home and on the TF-2 card."
        };
    } else {
        msgLines_ = {
            "Controle:",
            "  D-pad / stick  move a selecao",
            "  Esquerda/Direita troca de painel",
            "  A  abre pasta / le arquivo de texto / confirma",
            "  B  volta para a pasta anterior",
            "  X  copia para o outro painel",
            "  Y  move para o outro painel",
            "  L / R  pagina para cima/baixo (cursor do texto ao digitar)",
            "  Select  menu de locais",
            "  Start  menu de acoes (inclui idioma e ZIP)",
            "",
            "Apagar e substituir pedem confirmacao.",
            "FAT/exFAT nao tem lixeira: nao ha como desfazer.",
            "Escrita permitida so em Home e no cartao TF-2."
        };
    }
    mode_ = Mode::Message;
}

int App::viewerBodyRows() const {
    int rows = termRows_ - 2;
    return rows < 1 ? 1 : rows;
}

bool App::refreshViewerLines() {
    std::vector<std::string>().swap(viewerLines_);
    bool tooMany = false;
    viewerLines_ = wrapTextDocument(textDoc_.text,
                                    static_cast<size_t>(viewCols_ < 1 ? 1 : viewCols_),
                                    &tooMany);
    if (tooMany) {
        std::vector<std::string>().swap(viewerLines_);
        return false;
    }
    int maxTop = static_cast<int>(viewerLines_.size()) - viewerBodyRows();
    if (maxTop < 0) maxTop = 0;
    if (viewTop_ < 0) viewTop_ = 0;
    if (viewTop_ > maxTop) viewTop_ = maxTop;
    return true;
}

void App::closeViewer() {
    mode_ = Mode::Main;
    viewTop_ = 0;
    std::vector<std::string>().swap(viewerLines_);
    std::string().swap(textDoc_.text);
    textDoc_.encoding = TextEncoding::Utf8;
    textDoc_.bytes = 0;
    viewerName_.clear();
    viewerPath_.clear();
    message_.clear();
    messageIsError_ = false;
}

void App::openViewer() {
    if (selectedName(active_).empty()) return;
    std::string path = selectedPath(active_);
    TextReadResult r = loadTextDocument(path, lang_);
    if (!r.ok) {
        if (r.error == TextReadError::Binary) {
            showError(T("Arquivo binario", "Binary file"), {r.message});
        } else {
            showError(T("Nao foi possivel abrir", "Could not open"), {r.message});
        }
        return;
    }
    textDoc_ = std::move(r.doc);
    viewerName_ = selectedName(active_);
    viewerPath_ = path;
    viewTop_ = 0;
    if (!refreshViewerLines()) {
        std::vector<std::string>().swap(viewerLines_);
        std::string().swap(textDoc_.text);
        textDoc_.encoding = TextEncoding::Utf8;
        textDoc_.bytes = 0;
        viewerName_.clear();
        viewerPath_.clear();
        showError(T("Nao foi possivel abrir", "Could not open"),
                  {T("O arquivo tem linhas demais para o leitor.",
                     "The file has too many lines for the viewer.")});
        return;
    }
    mode_ = Mode::Viewer;
    message_.clear();
    messageIsError_ = false;
}

bool App::handleViewer(Action a) {
    int maxTop = static_cast<int>(viewerLines_.size()) - viewerBodyRows();
    if (maxTop < 0) maxTop = 0;
    int page = viewerBodyRows();
    switch (a) {
        case Action::Up:
            if (viewTop_ > 0) --viewTop_;
            return true;
        case Action::Down:
            if (viewTop_ < maxTop) ++viewTop_;
            return true;
        case Action::PageUp:
            viewTop_ = std::max(0, viewTop_ - page);
            return true;
        case Action::PageDown:
            viewTop_ = std::min(maxTop, viewTop_ + page);
            return true;
        case Action::Back:
            closeViewer();
            return true;
        default:
            return false;
    }
}

void App::openRename() {
    if (selectedName(active_).empty()) return;
    kb_ = VirtualKeyboard(selectedName(active_), lang_);
    kbTitle_ = T("Renomear", "Rename");
    kbPrompt_ = T("Novo nome:", "New name:");
    kbError_.clear();
    kbPurpose_ = KbPurpose::Rename;
    kbTarget_ = selectedPath(active_);
    resetKeyboardBlink();
    mode_ = Mode::Keyboard;
}

void App::openNewFolder() {
    std::string probe = pathutil::join(panels_[active_].path, ".glosfiles-nova-pasta");
    std::string reason;
    if (!policy_.isWritable(probe, reason, lang_)) {
        showError(T("Nova pasta", "New folder"), {reason});
        return;
    }
    kb_ = VirtualKeyboard("", lang_);
    kbTitle_ = T("Nova pasta", "New folder");
    kbPrompt_ = T("Nome da pasta:", "Folder name:");
    kbError_.clear();
    kbPurpose_ = KbPurpose::NewFolder;
    kbTarget_ = panels_[active_].path;
    resetKeyboardBlink();
    mode_ = Mode::Keyboard;
}

void App::resetKeyboardBlink() {
    kbBlinkStartMs_ = 0;
    kbBlinkInit_ = false;
    kbCursorVisible_ = true;
}

bool App::handleKeyboard(Action a) {
    switch (a) {
        case Action::Up:
            kb_.moveUp();
            resetKeyboardBlink();
            return true;
        case Action::Down:
            kb_.moveDown();
            resetKeyboardBlink();
            return true;
        case Action::Left:
            kb_.moveLeft();
            resetKeyboardBlink();
            return true;
        case Action::Right:
            kb_.moveRight();
            resetKeyboardBlink();
            return true;
        case Action::PageUp:
            kb_.caretLeft();
            resetKeyboardBlink();
            return true;
        case Action::PageDown:
            kb_.caretRight();
            resetKeyboardBlink();
            return true;
        case Action::Ok: {
            KbResult r = kb_.activate();
            resetKeyboardBlink();
            if (r == KbResult::Submit) {
                submitKeyboard();
            } else if (r == KbResult::Cancel) {
                mode_ = Mode::Main;
                message_ = T("Operacao cancelada.", "Operation cancelled.");
                messageIsError_ = false;
            }
            return true;
        }
        case Action::Back:
            mode_ = Mode::Main;
            message_ = T("Operacao cancelada.", "Operation cancelled.");
            messageIsError_ = false;
            resetKeyboardBlink();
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
            message_ = T("Nada alterado.", "Nothing changed.");
            messageIsError_ = false;
            return;
        }
        std::string err;
        if (!validateName(name, isFatLike(parentDir), err, lang_)) {
            kbError_ = err;
            return;
        }
        std::string dst = pathutil::join(parentDir, name);
        std::string reason;
        if (!policy_.isWritable(oldPath, reason, lang_)) {
            mode_ = Mode::Main;
            showError(T("Operacao nao permitida", "Operation not allowed"), {reason});
            return;
        }
        if (!policy_.isWritable(dst, reason, lang_)) {
            mode_ = Mode::Main;
            showError(T("Operacao nao permitida", "Operation not allowed"), {reason});
            return;
        }
        FsResult r = renamePath(oldPath, dst, lang_);
        if (!r.ok) {
            mode_ = Mode::Main;
            refreshAfterActive("");
            showError(T("Nao foi possivel renomear", "Could not rename"), {r.error});
            return;
        }
        mode_ = Mode::Main;
        refreshAfterActive(name);
        message_ = std::string(T("Renomeado para: ", "Renamed to: ")) + name;
        messageIsError_ = false;
        return;
    }
    if (kbPurpose_ == KbPurpose::NewFolder) {
        std::string dir = kbTarget_;
        std::string err;
        if (!validateName(name, isFatLike(dir), err, lang_)) {
            kbError_ = err;
            return;
        }
        std::string dst = pathutil::join(dir, name);
        std::string reason;
        if (!policy_.isWritable(dst, reason, lang_)) {
            mode_ = Mode::Main;
            showError(T("Operacao nao permitida", "Operation not allowed"), {reason});
            return;
        }
        FsResult r = createDirectory(dst, lang_);
        if (!r.ok) {
            mode_ = Mode::Main;
            refreshAfterActive("");
            showError(T("Nao foi possivel criar a pasta", "Could not create folder"), {r.error});
            return;
        }
        mode_ = Mode::Main;
        refreshAfterActive(name);
        message_ = std::string(T("Pasta criada: ", "Folder created: ")) + name;
        messageIsError_ = false;
        return;
    }
    mode_ = Mode::Main;
}

void App::toggleLanguage() {
    lang_ = (lang_ == Lang::Pt) ? Lang::En : Lang::Pt;
    detailAnimKey_.clear();
    detailOffset_ = 0;
    // Regera mensagens de erro de lista (openError) no idioma novo.
    refreshBoth(selectedName(0), selectedName(1));
    if (languageHook_) languageHook_(lang_);
    message_ = T("Idioma alterado para Portugues.", "Language changed to English.");
    messageIsError_ = false;
}

std::string App::detailLineText() const {
    if (!selectedName(active_).empty()) {
        const DirEntry& e = panels_[active_].entries[panels_[active_].selected];
        return std::string(T("Selecionado: ", "Selected: ")) + e.name + (e.isDir ? "/" : "");
    }
    return T("Selecionado: (nenhum)", "Selected: (none)");
}

std::string App::idleInfoText() const {
    const Panel& p = panels_[active_];
    if (selectedName(active_).empty()) {
        return T("Pasta vazia. B volta ou Start abre o menu.",
                 "Empty folder. B goes back or Start opens the menu.");
    }
    const DirEntry& e = p.entries[p.selected];
    const char* tipo = e.isDir ? T("pasta", "folder")
                       : e.isSymlink ? T("link", "link")
                       : e.isRegular ? T("arquivo", "file")
                                     : T("outro", "other");
    std::string out = std::string(T("Tipo: ", "Type: ")) + tipo;
    if (!e.isDir) {
        out += std::string(T(" | Tam: ", " | Size: ")) + pathutil::formatSize(e.size);
    }
    out += std::string(T(" | Modificado: ", " | Modified: ")) +
           pathutil::formatDateTime(e.mtime);
    return out;
}

bool App::animatingDetail() const {
    if (mode_ != Mode::Main || progress_.active) return false;
    return pathutil::displayWidth(detailLineText()) > static_cast<size_t>(viewCols_ < 1 ? 1 : viewCols_);
}

bool App::animating() const {
    return animatingDetail() || mode_ == Mode::Keyboard;
}

bool App::tickAnimation(uint64_t nowMs) {
    if (mode_ == Mode::Keyboard) {
        detailAnimKey_.clear();
        detailOffset_ = 0;
        if (!kbBlinkInit_) {
            kbBlinkInit_ = true;
            kbBlinkStartMs_ = nowMs;
            kbCursorVisible_ = true;
            return false;
        }
        uint64_t elapsed = nowMs >= kbBlinkStartMs_ ? nowMs - kbBlinkStartMs_ : 0;
        bool visible = ((elapsed / kCursorBlinkMs) % 2ULL) == 0;
        if (visible != kbCursorVisible_) {
            kbCursorVisible_ = visible;
            return true;
        }
        return false;
    }
    if (mode_ != Mode::Main || progress_.active) {
        detailAnimKey_.clear();
        detailOffset_ = 0;
        return false;
    }
    std::string text = detailLineText();
    std::string key = text + "\x1f" + std::to_string(viewCols_);
    if (key != detailAnimKey_) {
        detailAnimKey_ = key;
        detailStartMs_ = nowMs;
        detailOffset_ = 0;
        return false;
    }
    size_t total = pathutil::displayWidth(text);
    size_t width = static_cast<size_t>(viewCols_ < 1 ? 1 : viewCols_);
    if (total <= width) {
        if (detailOffset_ != 0) {
            detailOffset_ = 0;
            return true;
        }
        return false;
    }
    int maxOff = static_cast<int>(total - width);
    uint64_t elapsed = nowMs >= detailStartMs_ ? nowMs - detailStartMs_ : 0;
    uint64_t scrollMs = static_cast<uint64_t>(maxOff) * kMarqueeStepMs;
    uint64_t cycle = kMarqueeStartMs + scrollMs + kMarqueeEndMs;
    uint64_t phase = cycle == 0 ? 0 : elapsed % cycle;
    int off = 0;
    if (phase < kMarqueeStartMs) {
        off = 0;
    } else if (phase < kMarqueeStartMs + scrollMs) {
        off = static_cast<int>((phase - kMarqueeStartMs) / kMarqueeStepMs);
    } else {
        off = maxOff;
    }
    if (off != detailOffset_) {
        detailOffset_ = off;
        return true;
    }
    return false;
}

bool App::requireWritable(const std::string& path, const std::string& title) {
    std::string reason;
    if (!policy_.isWritable(path, reason, lang_)) {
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
    if (!requireWritable(target, T("Operacao nao permitida", "Operation not allowed"))) return;
    pending_.kind = PendingOp::Delete;
    pending_.src = target;
    pending_.dst.clear();
    pending_.srcMount = mountIdentityAt(target);
    pending_.dstMount.clear();
    confirmTitle_ = T("Apagar", "Delete");
    confirmLines_.clear();
    if (e.isDir) {
        confirmLines_.push_back(T("Apagar a pasta e TODO o contenido:",
                                  "Delete the folder and ALL of its contents:"));
    } else {
        confirmLines_.push_back(T("Apagar o arquivo:", "Delete the file:"));
    }
    confirmLines_.push_back(e.name);
    confirmLines_.push_back(T("Sem lixeira. Nao pode ser desfeito.",
                              "No trash. This cannot be undone."));
    confirmButtons_ = {T("Cancelar", "Cancel"), T("Apagar", "Delete")};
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
    uint64_t total = treeSize(src, err, 64, lang_);
    if (total == UINT64_MAX) {
        showError(move ? T("Mover", "Move") : T("Copiar", "Copy"),
                  {err.empty() ? T("Nao foi possivel ler a origem.", "Could not read the source.")
                               : err});
        return false;
    }
    VolumeInfo vol;
    if (!statVolume(pathutil::parent(dst), vol, err, lang_)) {
        showError(move ? T("Mover", "Move") : T("Copiar", "Copy"), {err});
        return false;
    }
    if (total > vol.freeAvail) {
        showError(T("Espaco insuficiente", "Not enough space"),
                  {std::string(T("Precisa: ", "Need: ")) + pathutil::formatSize(total),
                   std::string(T("Livre: ", "Free: ")) + pathutil::formatSize(vol.freeAvail)});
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
        message_ = T("Origem e destino iguais.", "Source and destination are the same.");
        messageIsError_ = true;
        return;
    }
    if (!dstP.openError.empty()) {
        showError(move ? T("Mover", "Move") : T("Copiar", "Copy"),
                  {T("O painel de destino nao esta disponivel:",
                     "The destination panel is not available:"),
                   dstP.openError});
        return;
    }
    std::string reason;
    if (!policy_.isWritable(dst, reason, lang_)) {
        showError(T("Operacao nao permitida", "Operation not allowed"), {reason});
        return;
    }
    if (move && !policy_.isWritable(src, reason, lang_)) {
        showError(T("Operacao nao permitida", "Operation not allowed"), {reason});
        return;
    }
    struct stat dstSt;
    bool dstExists = (lstat(dst.c_str(), &dstSt) == 0);
    if (dstExists) {
        // Pasta no destino nunca e substituida automaticamente; recusa antes de
        // pedir confirmacao (inclusive quando a origem e um arquivo).
        if (e.isDir || S_ISDIR(dstSt.st_mode)) {
            showError(move ? T("Mover", "Move") : T("Copiar", "Copy"),
                      {T("Destino ja existe:", "Destination already exists:"), dst,
                       T("Apague ou renomeie o destino antes.",
                         "Delete or rename the destination first.")});
            return;
        }
        if (!checkSpace(src, dst, move, e)) return;
        pending_.kind = move ? PendingOp::OverwriteMove : PendingOp::OverwriteCopy;
        pending_.src = src;
        pending_.dst = dst;
        pending_.srcMount = mountIdentityAt(src);
        pending_.dstMount = mountIdentityAt(dst);
        confirmTitle_ = move ? T("Mover", "Move") : T("Copiar", "Copy");
        confirmLines_ = {T("Destino ja existe:", "Destination already exists:"),
                         pathutil::base(dst), T("Substituir o arquivo?", "Replace the file?")};
        confirmButtons_ = {T("Cancelar", "Cancel"), T("Substituir", "Replace")};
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
    if (!policy_.isWritable(dst, reason, lang_) ||
        (move && !policy_.isWritable(src, reason, lang_))) {
        std::string l = selectedName(0);
        std::string r = selectedName(1);
        refreshBoth(l, r);
        showError(T("Operacao nao permitida", "Operation not allowed"), {reason});
        return;
    }
    progress_.active = true;
    progress_.title = move ? T("Movendo", "Moving") : T("Copiando", "Copying");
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

    FsResult r = move ? movePath(src, dst, overwrite, cb, false, lang_)
                       : copyPath(src, dst, overwrite, cb, lang_);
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
        message_ = std::string(move ? T("Movido: ", "Moved: ") : T("Copiado: ", "Copied: ")) +
                   dstName;
        messageIsError_ = false;
    } else if (r.cancelled) {
        message_ = T("Operacao cancelada.", "Operation cancelled.");
        messageIsError_ = false;
    } else {
        showError(move ? T("Mover", "Move") : T("Copiar", "Copy"), {r.error});
    }
}

void App::executeDelete(const std::string& target) {
    std::string reason;
    if (!policy_.isWritable(target, reason, lang_)) {
        refreshBoth(selectedName(0), selectedName(1));
        showError(T("Operacao nao permitida", "Operation not allowed"), {reason});
        return;
    }
    std::string name = pathutil::base(target);
    FsResult r = removePath(target, lang_);
    refreshAfterActive("");
    if (r.ok) {
        message_ = std::string(T("Apagado: ", "Deleted: ")) + name;
        messageIsError_ = false;
    } else {
        showError(T("Apagar", "Delete"), {r.error});
    }
}

void App::executeZipExtract() {
    const char* title = T("Extrair ZIP", "Extract ZIP");
    if (selectedName(active_).empty()) return;
    const Panel& p = panels_[active_];
    const DirEntry& e = p.entries[p.selected];
    std::string src = selectedPath(active_);
    std::string dest = p.path;
    std::string srcName = e.name;
    if (!e.isRegular || !endsWithZip(srcName)) {
        showError(title, {T("Selecione um arquivo .zip.", "Select a .zip file.")});
        return;
    }
    {
        std::string reason;
        if (!policy_.isWritable(pathutil::join(dest, ".glosfiles-zip-probe"), reason, lang_)) {
            showError(title, {reason});
            return;
        }
    }

    progress_.active = true;
    progress_.title = T("Extraindo ZIP", "Extracting ZIP");
    progress_.current = srcName;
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
    FsResult r = extractZip(src, dest, cb, lang_);
    progress_.active = false;

    if (r.ok) {
        refreshAfterActive(srcName);
        message_ = std::string(T("Extraido: ", "Extracted: ")) + srcName;
        messageIsError_ = false;
    } else if (r.cancelled) {
        refreshAfterActive(srcName);
        message_ = T("Operacao cancelada.", "Operation cancelled.");
        messageIsError_ = false;
    } else {
        refreshAfterActive(srcName);
        showError(title, {r.error});
    }
}

void App::executeZipCreate() {
    const char* title = T("Compactar em ZIP", "Compress to ZIP");
    if (selectedName(active_).empty()) return;
    const Panel& p = panels_[active_];
    const DirEntry& e = p.entries[p.selected];
    if (e.isSymlink || (!e.isRegular && !e.isDir)) {
        showError(title, {T("Selecione um arquivo ou uma pasta.",
                            "Select a file or a folder.")});
        return;
    }
    std::string src = selectedPath(active_);
    std::string srcName = e.name;
    std::string dstName = srcName + ".zip";
    std::string dst = pathutil::join(p.path, dstName);
    if (!requireWritable(dst, title)) return;
    struct stat st;
    if (lstat(dst.c_str(), &st) == 0) {
        showError(title, {T("Destino ja existe:", "Destination already exists:"), dstName,
                          T("Apague ou renomeie o destino antes.",
                            "Delete or rename the destination first.")});
        return;
    }

    progress_.active = true;
    progress_.title = T("Compactando", "Compressing");
    progress_.current = srcName;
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
    FsResult r = createZip(src, dst, cb, lang_);
    progress_.active = false;

    if (r.ok) {
        refreshAfterActive(dstName);
        message_ = std::string(T("ZIP criado: ", "ZIP created: ")) + dstName;
        messageIsError_ = false;
    } else if (r.cancelled) {
        refreshAfterActive(srcName);
        message_ = T("Operacao cancelada.", "Operation cancelled.");
        messageIsError_ = false;
    } else {
        refreshAfterActive(srcName);
        showError(title, {r.error});
    }
}

bool App::tick() {
    bool changed = false;
    if (policy_.isMounted(cfg_.externalPath)) return false;
    for (int i = 0; i < 2; ++i) {
        if (pathutil::isUnder(panels_[i].path, cfg_.externalPath)) {
            std::string err;
            if (!navigatePanel(i, cfg_.home, "", err)) navigatePanel(i, "/", "", err);
            message_ = T("Cartao TF-2 removido. Painel voltou para Home.",
                         "TF-2 card removed. Panel returned to Home.");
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
        message_ = T("Cartao TF-2 removido. Operacao cancelada por seguranca.",
                         "TF-2 card removed. Operation cancelled for safety.");
        messageIsError_ = true;
        changed = true;
    }
    if (mode_ == Mode::Viewer && pathutil::isUnder(viewerPath_, cfg_.externalPath)) {
        closeViewer();
        message_ = T("Cartao TF-2 removido. Leitor fechado.",
                     "TF-2 card removed. Viewer closed.");
        messageIsError_ = true;
        changed = true;
    }
    return changed;
}

void App::draw(Canvas& c) const {
    c.clear();
    if (mode_ == Mode::Viewer) {
        drawViewer(c);
        return;
    }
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
    std::string freeText = T("Livre: ?", "Free: ?");
    if (ap.vol.ok) freeText = std::string(T("Livre: ", "Free: ")) + pathutil::formatSize(ap.vol.freeAvail);
    std::string titleLeft = T(" Explorador R36S - goodluckOS", " R36S File Explorer - goodluckOS");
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
            writable = policy_.isWritable(pathutil::join(p.path, ".glosfiles-probe"), reason, lang_);
        }
        std::string hdr = std::string(idx == active_ ? "* " : "  ") + (idx == 0 ? "A" : "B") +
                          ": " + p.path;
        if (!writable) hdr += " [RO]";
        uint8_t hstyle = (idx == active_) ? (ST_INVERSE | ST_BOLD) : (ST_CYAN | ST_BOLD);
        c.fillRect(x, 1, w, 1, ' ', hstyle);
        c.text(x, 1, pathutil::fitLeft(hdr, static_cast<size_t>(w)), hstyle, w);

        int nameW = w - 19;
        if (nameW < 1) nameW = 1;
        std::string cols = pathutil::padRight(T("Nome", "Name"), static_cast<size_t>(nameW)) +
                           " T " + pathutil::padLeft(T("Tam", "Size"), 7) + " " +
                           pathutil::padRight(T("Data", "Date"), 8);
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
                    c.text(x, y,
                           pathutil::fitRight(std::string(T("(erro) ", "(error) ")) + p.openError,
                                              static_cast<size_t>(w)),
                           ST_RED, w);
                } else {
                    c.text(x, y, T("(vazio)", "(empty)"), ST_DIM, w);
                }
            }
        }
    };

    drawPanel(0, 0, leftW);
    for (int y = 1; y < H - 2; ++y) {
        if (leftW < W) c.set(leftW, y, '|', ST_DIM);
    }
    drawPanel(1, leftW + 1, rightW);

    // Linha de detalhes: nome completo rola como letreiro quando nao cabe.
    int detailY = H - 3;
    if (detailY >= 0) {
        std::string detail = detailLineText();
        std::string key = detail + "\x1f" + std::to_string(viewCols_);
        int off = (detailAnimKey_ == key) ? detailOffset_ : 0;
        std::string shown = pathutil::sliceColumns(detail, static_cast<size_t>(std::max(0, off)),
                                                   static_cast<size_t>(W));
        c.fillRect(0, detailY, W, 1, ' ', ST_DIM);
        c.text(0, detailY, pathutil::padRight(shown, static_cast<size_t>(W)), ST_DIM, W);
    }

    // Linha de mensagem: acao recente ou, quando nada aconteceu, os dados do item.
    int msgY = H - 2;
    if (msgY >= 0) {
        c.fillRect(0, msgY, W, 1, ' ', ST_NONE);
        if (!message_.empty()) {
            uint8_t st = messageIsError_ ? ST_RED : ST_GREEN;
            c.text(0, msgY, pathutil::fitRight(message_, static_cast<size_t>(W)), st, W);
        } else {
            c.text(0, msgY, pathutil::fitRight(idleInfoText(), static_cast<size_t>(W)), ST_DIM, W);
        }
    }

    // Dicas
    int hintY = H - 1;
    if (hintY >= 0) {
        std::string hints = T(
            "A Abrir  B Voltar  X Copiar  Y Mover  L/R Pagina  Select Locais  Start Menu",
            "A Open  B Back  X Copy  Y Move  L/R Page  Select Places  Start Menu");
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
    drawBox(c, x, y, boxW, boxH,
            menuKind_ == MenuKind::Start ? "Menu" : T("Locais", "Places"));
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
    c.text(x + 2, y + boxH - 2,
           pathutil::fitRight(T("A Escolher   B Fechar", "A Choose   B Close"),
                              static_cast<size_t>(boxW - 4)),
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
        c.text(x + 2, y + 1 + static_cast<int>(i),
               pathutil::fitRight(lines[i], static_cast<size_t>(innerW)), ST_NONE, innerW);
    }
    c.text(x + 2, y + boxH - 2,
           centerText(T("A Continuar", "A Continue"), innerW), ST_YELLOW, innerW);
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
    c.text(x + 2, y + boxH - 2,
           centerText(T("A Confirma   B Cancela", "A Confirm   B Cancel"), innerW), ST_DIM, innerW);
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
    std::string shown = fieldAroundCaret(full, caret, static_cast<size_t>(innerW),
                                         kbCursorVisible_);
    c.fillRect(tx, y + 2, innerW, 1, ' ', ST_INVERSE);
    c.text(tx, y + 2, shown, ST_INVERSE, innerW);

    std::string status;
    uint8_t st = ST_CYAN;
    if (!kbError_.empty()) {
        status = kbError_;
        st = ST_RED;
    } else if (kb_.shift()) {
        status = T("MAIUSCULAS", "CAPS");
        st = ST_YELLOW;
    } else if (kb_.page() == 1) {
        status = T("Simbolos", "Symbols");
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
               pathutil::fitRight(T("A Teclar  B Cancelar  Setas navegam  L1/R1 cursor",
                                    "A Type  B Cancel  Arrows move  L1/R1 cursor"),
                                  static_cast<size_t>(innerW)),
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
    c.text(x + 2, y + 5, centerText(T("B Cancela", "B Cancel"), innerW), ST_YELLOW, innerW);
}

void App::drawViewer(Canvas& c) const {
    int W = c.width();
    int H = c.height();
    int bodyRows = std::max(1, H - 2);
    size_t total = viewerLines_.size();
    int top = viewTop_;
    if (top < 0) top = 0;
    int maxTop = static_cast<int>(total) - bodyRows;
    if (maxTop < 0) maxTop = 0;
    if (top > maxTop) top = maxTop;

    std::string status;
    if (total <= 1) {
        status = T("Linha 1/1", "Line 1/1");
    } else {
        int first = top + 1;
        int last = std::min<int>(static_cast<int>(total), top + bodyRows);
        if (first >= last) {
            if (lang_ == Lang::En) status = "Line " + std::to_string(first) + " of " + std::to_string(total);
            else status = "Linha " + std::to_string(first) + " de " + std::to_string(total);
        } else if (lang_ == Lang::En) {
            status = "Lines " + std::to_string(first) + "-" + std::to_string(last) +
                     " of " + std::to_string(total);
        } else {
            status = "Linha " + std::to_string(first) + "-" + std::to_string(last) +
                     " de " + std::to_string(total);
        }
    }
    int sw = static_cast<int>(pathutil::displayWidth(status));
    std::string title = std::string(T("Leitor: ", "Viewer: ")) + viewerName_;
    c.fillRect(0, 0, W, 1, ' ', ST_INVERSE | ST_BOLD);
    int titleW = W;
    if (W > sw + 2) titleW = W - sw - 2;
    c.text(0, 0, pathutil::fitRight(title, static_cast<size_t>(titleW)),
           ST_INVERSE | ST_BOLD, titleW);
    if (W > sw + 1) {
        c.text(W - sw - 1, 0, status, ST_INVERSE | ST_BOLD, sw);
    }

    bool empty = viewerLines_.size() == 1 && viewerLines_[0].empty();
    for (int r = 0; r < bodyRows; ++r) {
        int y = 1 + r;
        if (y >= H - 1) break;
        if (empty) {
            if (r == 0) {
                c.text(0, y, pathutil::fitRight(T("(arquivo vazio)", "(empty file)"),
                                                static_cast<size_t>(W)),
                       ST_DIM, W);
            }
            continue;
        }
        int idx = top + r;
        if (idx < static_cast<int>(total)) {
            c.text(0, y, pathutil::fitRight(viewerLines_[idx], static_cast<size_t>(W)),
                   ST_NONE, W);
        }
    }

    std::string hints = T("Cima/Baixo rola  L1/R1 pagina  B Voltar",
                          "Up/Down scroll  L1/R1 page  B Back");
    c.fillRect(0, H - 1, W, 1, ' ', ST_INVERSE);
    c.text(0, H - 1, pathutil::fitRight(hints, static_cast<size_t>(W)), ST_INVERSE, W);
}
