// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 Guilherme de Menezes Furtado

#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "actions.hpp"

struct RawInputEvent {
    Action action = Action::None;
    bool pressed = false;
};

// Traduz eventos evdev brutos do controle para Acoes. E puro e testavel.
// O mapeamento padrao segue o perfil oficial do goodluckOS:
//   botao fisico A = BTN_B, botao fisico B = BTN_A
// Por isso o padrao trata BTN_B como Ok e BTN_A como Back. swapAB inverte.
class GamepadDecoder {
public:
    explicit GamepadDecoder(bool swapAB = false);

    void setAxisRange(int absCode, int minVal, int maxVal);
    void onEvent(int type, int code, int value, std::vector<RawInputEvent>& out);
    void releaseAll(std::vector<RawInputEvent>& out);

    Action actionForKeyCode(int code) const;

private:
    bool swapAB_ = false;
    std::set<int> keysDown_;
    int xMin_ = -32768, xMax_ = 32767;
    int yMin_ = -32768, yMax_ = 32767;
    int stickX_ = 0, stickY_ = 0;
    Action stickDir_ = Action::None;
    int hatX_ = 0, hatY_ = 0;
    std::vector<Action> hatActions_;

    void updateStick(std::vector<RawInputEvent>& out);
    void updateHat(std::vector<RawInputEvent>& out);
    int normalizeAxis(int v, int minVal, int maxVal) const;
};

// Aplica repeticao automatica so as direcoes: 350 ms de espera, depois a cada
// 60 ms e, apos 6 repeticoes seguidas, acelera para 25 ms.
class RepeatFilter {
public:
    static constexpr uint64_t kDelayMs = 350;
    static constexpr uint64_t kRateMs = 60;
    static constexpr uint64_t kFastRateMs = 25;
    static constexpr int kAccelAfter = 6;

    std::vector<Action> process(const RawInputEvent& ev, uint64_t nowMs);
    std::vector<Action> tick(uint64_t nowMs);
    void reset();
    bool active() const { return heldDir_ != Action::None; }

private:
    std::map<Action, int> counts_;
    Action heldDir_ = Action::None;
    uint64_t repeatAt_ = 0;
    int repeats_ = 0;
};

// Leitura real: gamepad em /dev/input/event* + teclado do terminal como fallback.
class Input {
public:
    explicit Input(bool swapAB = false);
    ~Input();

    Input(const Input&) = delete;
    Input& operator=(const Input&) = delete;

    void init();
    std::vector<Action> wait(int timeoutMs);
    bool cancelRequested();
    bool hasGamepad() const { return padFd_ >= 0; }
    const std::string& gamepadName() const { return padName_; }

private:
    bool swapAB_ = false;
    GamepadDecoder decoder_;
    RepeatFilter repeat_;
    int padFd_ = -1;
    std::string padName_;
    uint64_t nextScanAt_ = 0;
    bool scanTried_ = false;

    bool keyboardEnabled_ = true;
    bool keyboardEof_ = false;
    int kbState_ = 0;  // 0 normal, 1 ESC recebido, 2 sequencia CSI
    std::vector<char> kbSeq_;
    uint64_t escDeadline_ = 0;

    bool tryOpenGamepad();
    void closeGamepad();
    void readGamepad(uint64_t nowMs, std::vector<RawInputEvent>& raws);
    std::vector<Action> readKeyboard(uint64_t nowMs);
    void feedBytes(const char* data, size_t len, uint64_t nowMs, std::vector<Action>& out);
    void checkEscTimeout(uint64_t nowMs, std::vector<Action>& out);
};
