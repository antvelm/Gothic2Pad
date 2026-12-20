#pragma once
#include <windows.h>
#include <dinput.h>
#include <Xinput.h>
#include <algorithm>
#include <array>
#include <cmath>

namespace pad {
using Keys = std::array<BYTE, 256>;
enum Binding {
    A, B, X, Y, LB, RB, LT, RT, RTExtra, View, Menu, LS, RS,
    Forward, Back, StrafeLeft, StrafeRight,
    QuickUp, QuickLeft, QuickRight, QuickDown, QuickX, QuickY, Melee, Ranged, Count
};
inline constexpr const char* names[Count] = {
    "A","B","X","Y","LB","RB","LT","RT","RTExtra","View","Menu","LS","RS",
    "Forward","Back","StrafeLeft","StrafeRight",
    "QuickUp","QuickLeft","QuickRight","QuickDown","QuickX","QuickY","Melee","Ranged"
};

struct Settings {
    int slot = -1;
    double move = .24, look = .18, trigger = .15;
    int speedX = 1400, speedY = 950;
    bool invert = false, enabled = true, centerWindow = false;
    BYTE key[Count] = {
        DIK_RETURN, DIK_ESCAPE, DIK_SPACE, DIK_LALT, DIK_LSHIFT, DIK_LCONTROL,
        DIK_LCONTROL, DIK_LCONTROL, DIK_UP, DIK_TAB, DIK_ESCAPE, DIK_X, DIK_F,
        DIK_UP, DIK_DOWN, DIK_A, DIK_D, DIK_M, DIK_LEFT, DIK_RIGHT, DIK_H,
        DIK_N, DIK_B, DIK_1, DIK_2
    };
};

// Choose the binding on button-down and keep it through release. Lifting
// LB before a menu arrow must not switch weapons.
struct Chords {
    WORD previous = 0, shortcuts = 0;
    bool walking = false;
    void update(WORD buttons) {
        constexpr WORD eligible = XINPUT_GAMEPAD_X | XINPUT_GAMEPAD_Y |
            XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_DOWN |
            XINPUT_GAMEPAD_DPAD_LEFT | XINPUT_GAMEPAD_DPAD_RIGHT;
        shortcuts &= buttons;
        if (buttons & XINPUT_GAMEPAD_LEFT_SHOULDER) {
            if (!(previous & XINPUT_GAMEPAD_LEFT_SHOULDER)) walking = true;
            shortcuts |= WORD(buttons & ~previous & eligible);
            if (shortcuts) walking = false;
        } else walking = false;
        previous = buttons;
    }
};

inline Keys map(const Settings& s, const XINPUT_GAMEPAD& p, Chords& chords) {
    Keys keys{};
    auto press = [&](BYTE code) { if (code) keys[code] = 0x80; };
    auto bind = [&](Binding b) { press(s.key[b]); };
    const WORD buttons = p.wButtons;
    chords.update(buttons);
    const WORD quick = chords.shortcuts;
    if (buttons & XINPUT_GAMEPAD_A) bind(A);
    if (buttons & XINPUT_GAMEPAD_B) bind(B);
    if (buttons & XINPUT_GAMEPAD_X) bind((quick & XINPUT_GAMEPAD_X) ? QuickX : X);
    if (buttons & XINPUT_GAMEPAD_Y) bind((quick & XINPUT_GAMEPAD_Y) ? QuickY : Y);
    if (buttons & XINPUT_GAMEPAD_RIGHT_SHOULDER) bind(RB);
    if (buttons & XINPUT_GAMEPAD_START) bind(Menu);
    if (buttons & XINPUT_GAMEPAD_BACK) bind(View);
    if (buttons & XINPUT_GAMEPAD_LEFT_THUMB) bind(LS);
    if (buttons & XINPUT_GAMEPAD_RIGHT_THUMB) bind(RS);
    if (p.bLeftTrigger >= s.trigger * 255) bind(LT);
    if (p.bRightTrigger >= s.trigger * 255) {
        bind(RT);
        bind(RTExtra);
    }
    if (chords.walking) bind(LB);
    auto direction = [&](WORD bit, Binding shortcut, BYTE normal) {
        if (buttons & bit) press((quick & bit) ? s.key[shortcut] : normal);
    };
    direction(XINPUT_GAMEPAD_DPAD_UP,QuickUp,DIK_UP);
    direction(XINPUT_GAMEPAD_DPAD_LEFT,QuickLeft,s.key[Melee]);
    direction(XINPUT_GAMEPAD_DPAD_RIGHT,QuickRight,s.key[Ranged]);
    direction(XINPUT_GAMEPAD_DPAD_DOWN,QuickDown,DIK_DOWN);

    // Keep diagonals, but avoid sideways steps near the cardinal axes.
    const double x = p.sThumbLX / 32768., y = p.sThumbLY / 32768.;
    const double radius = std::hypot(x, y);
    if (radius > s.move) {
        if (std::abs(y) > radius * .38) bind(y > 0 ? Forward : Back);
        if (std::abs(x) > radius * .38) {
            if (keys[DIK_LCONTROL]) press(x < 0 ? DIK_LEFT : DIK_RIGHT);
            else bind(x < 0 ? StrafeLeft : StrafeRight);
        }
    }
    return keys;
}

// DirectInput mouse axes are relative counts. Carry fractions between reads.
struct Camera {
    double rx = 0, ry = 0;
    POINT step(const Settings& s, const XINPUT_GAMEPAD& p, double seconds) {
        const double x = p.sThumbRX / 32768., y = p.sThumbRY / 32768.;
        const double r = std::hypot(x, y);
        if (r <= s.look) { rx = ry = 0; return {}; }
        const double t = (std::min(1., r) - s.look) / (1. - s.look);
        const double scale = (.35 + .65*t) * t / r * std::clamp(seconds, 0., .05);
        rx += x * scale * s.speedX;
        ry += y * scale * s.speedY * (s.invert ? 1 : -1);
        POINT delta{static_cast<LONG>(rx), static_cast<LONG>(ry)};
        rx -= delta.x;
        ry -= delta.y;
        return delta;
    }
};

// Key transitions for buffered input. Keep unconsumed edges for small reads.
// Order Ctrl before movement on press, after movement on release.
struct Events {
    Keys physical{}, virtualKeys{};
    std::array<DIDEVICEOBJECTDATA, 512> queue{};
    DWORD count = 0, sequence = 0;
    void append(DWORD offset, DWORD value, DWORD time) {
        if (count < queue.size()) queue[count++] = {offset, value, time, ++sequence};
    }
    void update(const Keys& now, DWORD time) {
        auto edge = [&](int i) {
            if (now[i] != virtualKeys[i] && !physical[i]) append(i, now[i], time);
        };
        // Release walk before a shortcut is pressed.
        if (!now[DIK_LSHIFT]) edge(DIK_LSHIFT);
        if (now[DIK_LCONTROL]) edge(DIK_LCONTROL);
        for (int i = 1; i < 256; ++i)
            if (i != DIK_LCONTROL && i != DIK_LSHIFT) edge(i);
        if (now[DIK_LSHIFT]) edge(DIK_LSHIFT);
        if (!now[DIK_LCONTROL]) edge(DIK_LCONTROL);
        virtualKeys = now;
    }
    DWORD read(DIDEVICEOBJECTDATA* out, DWORD limit, bool peek) {
        DWORD n = std::min(count, limit);
        if (out) std::copy_n(queue.begin(), n, out);
        if (!peek && n) {
            std::move(queue.begin()+n, queue.begin()+count, queue.begin());
            count -= n;
        }
        return n;
    }
};
} // namespace pad
