// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 Guilherme de Menezes Furtado

#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "actions.hpp"
#include "canvas.hpp"
#include "fsops.hpp"
#include "i18n.hpp"
#include "keyboard.hpp"
#include "policy.hpp"
#include "textview.hpp"

struct AppConfig {
    std::string home = "/home/player";
    std::vector<std::string> writableRoots = {"/home/player", "/media/external"};
    std::string leftPath;
    std::string rightPath;
    std::string externalPath = "/media/external";
    std::function<bool(const std::string&)> isMounted;
    bool showHidden = false;
    Lang lang = Lang::Pt;
};

class App {
public:
    enum class Mode { Main, Menu, Confirm, Message, Keyboard, Viewer };

    explicit App(AppConfig cfg);

    void setHooks(std::function<void()> repaint, std::function<bool()> cancelCheck);
    void setTerminalSize(int cols, int rows);

    // Processa uma acao. Retorna true se algo mudou (precisa redesenhar).
    bool handle(Action action);
    // Verificacao periodica (TF-2 removido). Retorna true se mudou.
    bool tick();
    // Animacao do letreiro do nome selecionado e do cursor do teclado.
    bool tickAnimation(uint64_t nowMs);
    bool animatingDetail() const;
    bool animating() const;
    void draw(Canvas& canvas) const;

    Lang language() const { return lang_; }
    void setLanguageHook(std::function<void(Lang)> hook);

    bool running() const { return running_; }
    Mode mode() const { return mode_; }
    int activePanel() const { return active_; }
    const std::string& panelPath(int i) const { return panels_[i].path; }
    const std::vector<DirEntry>& panelEntries(int i) const { return panels_[i].entries; }
    int panelSelected(int i) const { return panels_[i].selected; }
    std::string selectedPath(int i) const;
    std::string selectedName(int i) const;

    const std::string& message() const { return message_; }
    bool messageIsError() const { return messageIsError_; }
    const std::string& messageTitle() const { return msgTitle_; }
    const std::vector<std::string>& messageLines() const { return msgLines_; }

    const std::vector<std::string>& menuLabels() const { return menuLabelsView_; }
    int menuSelected() const { return menuSel_; }
    const std::vector<std::string>& confirmButtons() const { return confirmButtons_; }
    int confirmSelected() const { return confirmSel_; }
    const VirtualKeyboard& keyboard() const { return kb_; }
    const std::string& keyboardTitle() const { return kbTitle_; }
    const std::string& keyboardError() const { return kbError_; }

    bool progressActive() const { return progress_.active; }
    int viewerTop() const { return viewTop_; }

    // Utilitarios para testes.
    bool selectByName(int panel, const std::string& name);

private:
    struct Panel {
        std::string path;
        std::vector<DirEntry> entries;
        int selected = 0;
        int scroll = 0;
        VolumeInfo vol;
        std::string openError;
    };

    enum class MenuAct {
        None,
        CopyOther,
        MoveOther,
        Rename,
        NewFolder,
        Delete,
        ExtractZip,
        CompressZip,
        ToggleHidden,
        Places,
        ToggleLanguage,
        Help,
        Quit,
        GoHome,
        GoRoms,
        GoSaves,
        GoStates,
        GoTF2,
        GoRoot,
        Close
    };
    struct MenuItem {
        std::string label;
        MenuAct act = MenuAct::None;
    };
    enum class MenuKind { None, Start, Places };
    struct PendingOp {
        enum Kind { None, Delete, OverwriteCopy, OverwriteMove } kind = None;
        std::string src;
        std::string dst;
        std::string srcMount;
        std::string dstMount;
    };
    struct ProgressState {
        bool active = false;
        std::string title;
        std::string current;
        uint64_t done = 0;
        uint64_t total = 0;
    };
    enum class KbPurpose { None, Rename, NewFolder };

    AppConfig cfg_;
    Policy policy_;
    Panel panels_[2];
    int active_ = 0;
    Mode mode_ = Mode::Main;
    bool running_ = true;
    bool showHidden_ = false;
    Lang lang_ = Lang::Pt;
    int termCols_ = 80;
    int viewCols_ = 80;
    int termRows_ = 30;

    std::string message_;
    bool messageIsError_ = false;

    std::string msgTitle_;
    std::vector<std::string> msgLines_;

    PendingOp pending_;
    std::string confirmTitle_;
    std::vector<std::string> confirmLines_;
    std::vector<std::string> confirmButtons_;
    int confirmSel_ = 0;

    MenuKind menuKind_ = MenuKind::None;
    std::vector<MenuItem> menuItems_;
    std::vector<std::string> menuLabelsView_;
    int menuSel_ = 0;

    VirtualKeyboard kb_;
    std::string kbTitle_;
    std::string kbPrompt_;
    std::string kbError_;
    KbPurpose kbPurpose_ = KbPurpose::None;
    std::string kbTarget_;

    TextDocument textDoc_;
    std::vector<std::string> viewerLines_;
    int viewTop_ = 0;
    std::string viewerName_;
    std::string viewerPath_;

    ProgressState progress_;
    std::function<void()> repaintHook_;
    std::function<bool()> cancelHook_;
    std::function<void(Lang)> languageHook_;
    uint64_t lastRepaintMs_ = 0;
    std::string detailAnimKey_;
    uint64_t detailStartMs_ = 0;
    int detailOffset_ = 0;
    uint64_t kbBlinkStartMs_ = 0;
    bool kbBlinkInit_ = false;
    bool kbCursorVisible_ = true;

    void refreshPanel(int idx, const std::string& selectName = "");
    void refreshBoth(const std::string& selectLeft = "", const std::string& selectRight = "");
    void refreshAfterActive(const std::string& selectName);
    bool navigatePanel(int idx, const std::string& path, const std::string& selectName,
                       std::string& error);
    bool goParent();
    void ensureSelectionVisible(int idx);
    int listRows() const;
    bool isFatLike(const std::string& path) const;

    bool handleMain(Action a);
    bool handleMenu(Action a);
    bool handleConfirm(Action a);
    bool handleMessage(Action a);
    bool handleKeyboard(Action a);
    bool handleViewer(Action a);

    void moveSelection(int delta);
    void jumpPage(int dir);
    void openStartMenu();
    void openPlacesMenu();
    void executeMenu(MenuAct act);
    bool goPlace(const std::string& path, const std::string& title);
    void showError(const std::string& title, const std::vector<std::string>& lines);
    void showHelp();
    void openViewer();
    void closeViewer();
    bool refreshViewerLines();
    int viewerBodyRows() const;
    void openRename();
    void openNewFolder();
    void resetKeyboardBlink();
    void submitKeyboard();
    void toggleLanguage();
    const char* T(const char* pt, const char* en) const { return i18n::tr(lang_, pt, en); }
    std::string detailLineText() const;
    std::string idleInfoText() const;

    bool requireWritable(const std::string& path, const std::string& title);
    bool validatePendingMounts(const PendingOp& op);
    void cancelPendingForMountChange();
    void initiateTransfer(bool move);
    void initiateDelete();
    bool checkSpace(const std::string& src, const std::string& dst, bool move,
                    const DirEntry& entry);
    void executeTransfer(bool move, const std::string& src, const std::string& dst,
                         bool overwrite);
    void executeDelete(const std::string& target);
    void executeZipExtract();
    void executeZipCreate();

    void drawMain(Canvas& c) const;
    void drawMenu(Canvas& c) const;
    void drawMessage(Canvas& c) const;
    void drawConfirm(Canvas& c) const;
    void drawKeyboard(Canvas& c) const;
    void drawProgress(Canvas& c) const;
    void drawViewer(Canvas& c) const;
};
