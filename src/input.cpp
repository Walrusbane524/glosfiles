// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 Guilherme de Menezes Furtado

#include "input.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace {

uint64_t nowMs() {
    using namespace std::chrono;
    return static_cast<uint64_t>(
        duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

bool isDirection(Action a) {
    return a == Action::Up || a == Action::Down || a == Action::Left || a == Action::Right;
}

bool bitSet(const unsigned char* bits, int idx) {
    return (bits[idx / 8] & (1u << (idx % 8))) != 0;
}

std::string lowerAscii(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

}  // namespace

GamepadDecoder::GamepadDecoder(bool swapAB) : swapAB_(swapAB) {}

Action GamepadDecoder::actionForKeyCode(int code) const {
    switch (code) {
        case BTN_DPAD_UP:
            return Action::Up;
        case BTN_DPAD_DOWN:
            return Action::Down;
        case BTN_DPAD_LEFT:
            return Action::Left;
        case BTN_DPAD_RIGHT:
            return Action::Right;
        // O perfil oficial do goodluckOS (SDL_GAMECONTROLLERCONFIG) mapeia
        // o botao fisico A para o codigo evdev BTN_B, e o B para BTN_A.
        case BTN_A:
            return swapAB_ ? Action::Ok : Action::Back;
        case BTN_B:
            return swapAB_ ? Action::Back : Action::Ok;
        case BTN_X:
            return Action::Copy;
        case BTN_Y:
            return Action::Move;
        case BTN_TL:
            return Action::PageUp;
        case BTN_TR:
            return Action::PageDown;
        case BTN_SELECT:
            return Action::Places;
        case BTN_START:
            return Action::Menu;
        default:
            return Action::None;
    }
}

void GamepadDecoder::setAxisRange(int absCode, int minVal, int maxVal) {
    if (absCode == ABS_X) {
        xMin_ = minVal;
        xMax_ = maxVal;
    } else if (absCode == ABS_Y) {
        yMin_ = minVal;
        yMax_ = maxVal;
    }
}

int GamepadDecoder::normalizeAxis(int v, int minVal, int maxVal) const {
    if (maxVal <= minVal) return 0;
    if (minVal == -32768 && maxVal == 32767) return std::max(-32768, std::min(32767, v));
    int center = (minVal + maxVal) / 2;
    int out = 0;
    if (v >= center) {
        int denom = std::max(1, maxVal - center);
        out = static_cast<int>((static_cast<long long>(v - center) * 32767LL) / denom);
        out = std::min(32767, out);
    } else {
        int denom = std::max(1, center - minVal);
        out = static_cast<int>((static_cast<long long>(v - center) * 32768LL) / denom);
        out = std::max(-32768, out);
    }
    return out;
}

void GamepadDecoder::updateStick(std::vector<RawInputEvent>& out) {
    int ax = std::abs(stickX_);
    int ay = std::abs(stickY_);
    bool xMajor = ax >= ay;
    Action dir = xMajor ? (stickX_ < 0 ? Action::Left : Action::Right)
                        : (stickY_ < 0 ? Action::Up : Action::Down);
    int pushed = std::max(ax, ay);
    Action next = stickDir_;
    if (stickDir_ != Action::None) {
        if (dir != stickDir_ && pushed >= 16000) {
            next = dir;
        } else {
            int along = 0;
            switch (stickDir_) {
                case Action::Left:
                    along = -stickX_;
                    break;
                case Action::Right:
                    along = stickX_;
                    break;
                case Action::Up:
                    along = -stickY_;
                    break;
                case Action::Down:
                    along = stickY_;
                    break;
                default:
                    along = 0;
                    break;
            }
            next = (along >= 8000) ? stickDir_ : Action::None;
        }
    } else if (pushed >= 16000) {
        next = dir;
    }
    if (next != stickDir_) {
        if (stickDir_ != Action::None) out.push_back({stickDir_, false});
        if (next != Action::None) out.push_back({next, true});
        stickDir_ = next;
    }
}

void GamepadDecoder::updateHat(std::vector<RawInputEvent>& out) {
    std::vector<Action> now;
    if (hatX_ < 0) now.push_back(Action::Left);
    if (hatX_ > 0) now.push_back(Action::Right);
    if (hatY_ < 0) now.push_back(Action::Up);
    if (hatY_ > 0) now.push_back(Action::Down);
    for (Action old : hatActions_) {
        if (std::find(now.begin(), now.end(), old) == now.end()) {
            out.push_back({old, false});
        }
    }
    for (Action cur : now) {
        if (std::find(hatActions_.begin(), hatActions_.end(), cur) == hatActions_.end()) {
            out.push_back({cur, true});
        }
    }
    hatActions_ = now;
}

void GamepadDecoder::onEvent(int type, int code, int value, std::vector<RawInputEvent>& out) {
    if (type == EV_KEY) {
        Action a = actionForKeyCode(code);
        if (a == Action::None) return;
        if (value == 1) {
            if (keysDown_.insert(code).second) out.push_back({a, true});
        } else if (value == 0) {
            if (keysDown_.erase(code) > 0) out.push_back({a, false});
        }
    } else if (type == EV_ABS) {
        if (code == ABS_X) {
            stickX_ = normalizeAxis(value, xMin_, xMax_);
            updateStick(out);
        } else if (code == ABS_Y) {
            stickY_ = normalizeAxis(value, yMin_, yMax_);
            updateStick(out);
        } else if (code == ABS_HAT0X) {
            hatX_ = value;
            updateHat(out);
        } else if (code == ABS_HAT0Y) {
            hatY_ = value;
            updateHat(out);
        }
    }
}

void GamepadDecoder::releaseAll(std::vector<RawInputEvent>& out) {
    for (int code : keysDown_) {
        Action a = actionForKeyCode(code);
        if (a != Action::None) out.push_back({a, false});
    }
    keysDown_.clear();
    if (stickDir_ != Action::None) {
        out.push_back({stickDir_, false});
        stickDir_ = Action::None;
    }
    for (Action a : hatActions_) out.push_back({a, false});
    hatActions_.clear();
}

std::vector<Action> RepeatFilter::process(const RawInputEvent& ev, uint64_t nowMs) {
    std::vector<Action> out;
    if (ev.action == Action::None) return out;
    if (!isDirection(ev.action)) {
        if (ev.pressed) out.push_back(ev.action);
        return out;
    }
    if (ev.pressed) {
        int& c = counts_[ev.action];
        bool wasZero = (c == 0);
        ++c;
        if (wasZero) {
            heldDir_ = ev.action;
            repeatAt_ = nowMs + kDelayMs;
            repeats_ = 0;
            out.push_back(ev.action);
        }
    } else {
        auto it = counts_.find(ev.action);
        if (it == counts_.end() || it->second <= 0) return out;
        --it->second;
        if (it->second == 0 && heldDir_ == ev.action) {
            Action next = Action::None;
            for (const auto& kv : counts_) {
                if (kv.second > 0 && isDirection(kv.first)) {
                    next = kv.first;
                    break;
                }
            }
            heldDir_ = next;
            repeats_ = 0;
            if (next != Action::None) {
                repeatAt_ = nowMs + kDelayMs;
                out.push_back(next);
            }
        }
    }
    return out;
}

std::vector<Action> RepeatFilter::tick(uint64_t nowMs) {
    std::vector<Action> out;
    if (heldDir_ != Action::None && nowMs >= repeatAt_) {
        bool fast = repeats_ >= kAccelAfter;
        repeatAt_ = nowMs + (fast ? kFastRateMs : kRateMs);
        if (repeats_ < kAccelAfter) ++repeats_;
        out.push_back(heldDir_);
    }
    return out;
}

void RepeatFilter::reset() {
    counts_.clear();
    heldDir_ = Action::None;
    repeatAt_ = 0;
    repeats_ = 0;
}

Input::Input(bool swapAB) : swapAB_(swapAB), decoder_(swapAB) {}

Input::~Input() { closeGamepad(); }

void Input::init() {
    if (!tryOpenGamepad()) nextScanAt_ = nowMs() + 1000;
    scanTried_ = true;
}

bool Input::tryOpenGamepad() {
    if (padFd_ >= 0) return true;
    int bestFd = -1;
    int bestScore = 0;
    std::string bestName;
    for (int i = 0; i < 32; ++i) {
        std::string path = "/dev/input/event" + std::to_string(i);
        int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        char nameBuf[256] = {0};
        std::string name;
        if (ioctl(fd, EVIOCGNAME(sizeof(nameBuf) - 1), nameBuf) >= 0) name = nameBuf;
        std::string low = lowerAscii(name);
        int score = 0;
        if (low.find("ga36") != std::string::npos) score += 8;
        if (low.find("gamepad") != std::string::npos) score += 4;
        if (low.find("joystick") != std::string::npos ||
            low.find("controller") != std::string::npos) {
            score += 1;
        }
        unsigned char evbits[(EV_MAX + 7) / 8] = {0};
        unsigned char keybits[(KEY_MAX + 7) / 8] = {0};
        bool evOk = ioctl(fd, EVIOCGBIT(0, sizeof(evbits)), evbits) >= 0;
        bool keyOk = ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keybits)), keybits) >= 0;
        if (evOk && keyOk && bitSet(evbits, EV_KEY) && bitSet(evbits, EV_ABS)) {
            if (bitSet(keybits, BTN_DPAD_UP) || bitSet(keybits, BTN_DPAD_DOWN)) score += 3;
            if (bitSet(keybits, BTN_A) && bitSet(keybits, BTN_B)) score += 2;
            if (bitSet(keybits, BTN_X) && bitSet(keybits, BTN_Y)) score += 1;
            if (bitSet(keybits, BTN_START) && bitSet(keybits, BTN_SELECT)) score += 1;
        }
        // Um dispositivo chamado "gamepad" sem os botoes usados pelo app nao
        // pode esconder um controle de verdade encontrado depois.
        if (score > bestScore) {
            if (bestFd >= 0) close(bestFd);
            bestFd = fd;
            bestScore = score;
            bestName = name;
        } else {
            close(fd);
        }
    }
    if (bestFd < 0) return false;
    padFd_ = bestFd;
    padName_ = bestName;
    decoder_ = GamepadDecoder(swapAB_);
    repeat_.reset();
    struct input_absinfo ai;
    if (ioctl(padFd_, EVIOCGABS(ABS_X), &ai) == 0) {
        decoder_.setAxisRange(ABS_X, ai.minimum, ai.maximum);
    }
    if (ioctl(padFd_, EVIOCGABS(ABS_Y), &ai) == 0) {
        decoder_.setAxisRange(ABS_Y, ai.minimum, ai.maximum);
    }
    return true;
}

void Input::closeGamepad() {
    if (padFd_ >= 0) {
        close(padFd_);
        padFd_ = -1;
    }
    padName_.clear();
    decoder_ = GamepadDecoder(swapAB_);
    repeat_.reset();
    nextScanAt_ = nowMs() + 1000;
}

void Input::readGamepad(uint64_t nowMsVal, std::vector<RawInputEvent>& raws) {
    (void)nowMsVal;
    if (padFd_ < 0) return;
    struct input_event evs[64];
    for (;;) {
        ssize_t n = read(padFd_, evs, sizeof(evs));
        if (n < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            closeGamepad();
            break;
        }
        if (n == 0) {
            closeGamepad();
            break;
        }
        size_t count = static_cast<size_t>(n) / sizeof(struct input_event);
        for (size_t i = 0; i < count; ++i) {
            decoder_.onEvent(evs[i].type, evs[i].code, evs[i].value, raws);
        }
        if (static_cast<size_t>(n) < sizeof(evs)) break;
    }
}

void Input::checkEscTimeout(uint64_t nowMsVal, std::vector<Action>& out) {
    if (kbState_ == 1 && nowMsVal >= escDeadline_) {
        out.push_back(Action::Back);
        kbState_ = 0;
    }
}

void Input::feedBytes(const char* data, size_t len, uint64_t nowMsVal, std::vector<Action>& out) {
    auto mapChar = [&out](unsigned char c) {
        if (c == '\r' || c == '\n') {
            out.push_back(Action::Ok);
        } else if (c == 'x' || c == 'X') {
            out.push_back(Action::Copy);
        } else if (c == 'y' || c == 'Y') {
            out.push_back(Action::Move);
        } else if (c == 'm' || c == 'M') {
            out.push_back(Action::Menu);
        } else if (c == '\t') {
            out.push_back(Action::Places);
        }
    };
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = static_cast<unsigned char>(data[i]);
        if (kbState_ == 0) {
            if (c == 0x1B) {
                kbState_ = 1;
                escDeadline_ = nowMsVal + 35;
            } else {
                mapChar(c);
            }
        } else if (kbState_ == 1) {
            if (c == '[' || c == 'O') {
                kbState_ = 2;
                kbSeq_.clear();
                kbSeq_.push_back(static_cast<char>(c));
            } else {
                out.push_back(Action::Back);
                kbState_ = 0;
                if (c == 0x1B) {
                    kbState_ = 1;
                    escDeadline_ = nowMsVal + 35;
                } else {
                    mapChar(c);
                }
            }
        } else if (kbState_ == 2) {
            kbSeq_.push_back(static_cast<char>(c));
            bool final = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '~';
            if (final) {
                std::string seq(kbSeq_.begin() + 1, kbSeq_.end());
                if (seq == "A") out.push_back(Action::Up);
                else if (seq == "B") out.push_back(Action::Down);
                else if (seq == "C") out.push_back(Action::Right);
                else if (seq == "D") out.push_back(Action::Left);
                else if (seq == "5~") out.push_back(Action::PageUp);
                else if (seq == "6~") out.push_back(Action::PageDown);
                kbState_ = 0;
                kbSeq_.clear();
            } else if (kbSeq_.size() > 16) {
                kbState_ = 0;
                kbSeq_.clear();
            }
        }
    }
}

std::vector<Action> Input::wait(int timeoutMs) {
    std::vector<Action> actions;
    uint64_t now = nowMs();
    if (padFd_ < 0 && now >= nextScanAt_) {
        if (!tryOpenGamepad()) nextScanAt_ = now + 1000;
    }
    checkEscTimeout(now, actions);
    int waitMs = timeoutMs < 0 ? 0 : timeoutMs;
    // Enquanto uma direcao esta segurada, acorda a tempo de aplicar a repeticao
    // (o timeout normal de 200 ms deixava a rolagem lenta demais).
    if (repeat_.active() && waitMs > 10) waitMs = 10;
    if (kbState_ == 1) {
        uint64_t n2 = nowMs();
        if (n2 >= escDeadline_) {
            actions.push_back(Action::Back);
            kbState_ = 0;
            waitMs = 0;
        } else {
            int left = static_cast<int>(escDeadline_ - n2) + 1;
            if (left < waitMs) waitMs = left;
        }
    }
    struct pollfd fds[2];
    int nf = 0;
    int stdinIdx = -1, padIdx = -1;
    if (keyboardEnabled_ && !keyboardEof_) {
        fds[nf].fd = STDIN_FILENO;
        fds[nf].events = POLLIN;
        fds[nf].revents = 0;
        stdinIdx = nf++;
    }
    if (padFd_ >= 0) {
        fds[nf].fd = padFd_;
        fds[nf].events = POLLIN;
        fds[nf].revents = 0;
        padIdx = nf++;
    }
    int pr = poll(fds, static_cast<nfds_t>(nf), waitMs);
    now = nowMs();
    if (pr > 0) {
        if (stdinIdx >= 0 && (fds[stdinIdx].revents & (POLLIN | POLLHUP | POLLERR))) {
            for (;;) {
                char buf[256];
                ssize_t n = read(STDIN_FILENO, buf, sizeof(buf));
                if (n > 0) {
                    feedBytes(buf, static_cast<size_t>(n), now, actions);
                    continue;
                }
                if (n == 0) keyboardEof_ = true;
                break;
            }
        }
        if (padIdx >= 0 && (fds[padIdx].revents & (POLLIN | POLLHUP | POLLERR))) {
            std::vector<RawInputEvent> raws;
            readGamepad(now, raws);
            for (const auto& raw : raws) {
                std::vector<Action> a = repeat_.process(raw, now);
                actions.insert(actions.end(), a.begin(), a.end());
            }
        }
    }
    checkEscTimeout(now, actions);
    std::vector<Action> rep = repeat_.tick(now);
    actions.insert(actions.end(), rep.begin(), rep.end());
    return actions;
}

bool Input::cancelRequested() {
    bool cancel = false;
    uint64_t now = nowMs();
    std::vector<Action> kacts;
    for (;;) {
        char buf[256];
        ssize_t n = read(STDIN_FILENO, buf, sizeof(buf));
        if (n > 0) {
            feedBytes(buf, static_cast<size_t>(n), now, kacts);
            continue;
        }
        if (n == 0) keyboardEof_ = true;
        break;
    }
    checkEscTimeout(now, kacts);
    for (Action a : kacts) {
        if (a == Action::Back) cancel = true;
    }
    if (padFd_ >= 0) {
        std::vector<RawInputEvent> raws;
        readGamepad(now, raws);
        for (const auto& raw : raws) {
            if (raw.action == Action::Back && raw.pressed) cancel = true;
            repeat_.process(raw, now);
        }
    }
    return cancel;
}
