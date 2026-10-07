// ============================================================================
//  input.h — 输入状态（键盘 + 鼠标）
//  窗口层只负责把 Win32 消息翻译成这里的原语；游戏层只读状态，不碰消息。
// ============================================================================
#pragma once

namespace bt {

// ---------------------------------------------------------------------------
//  按键码 —— 取值与 Win32 虚拟键码一致，但游戏层只依赖本枚举，
//  不直接 include <windows.h>（保持 game/ 与平台层解耦）
// ---------------------------------------------------------------------------
namespace Key {
enum {
    Backspace = 0x08, Tab = 0x09, Enter = 0x0D,
    Shift = 0x10, Ctrl = 0x11, Alt = 0x12,
    Escape = 0x1B, Space = 0x20,
    PageUp = 0x21, PageDown = 0x22, End = 0x23, Home = 0x24,
    Left = 0x25, Up = 0x26, Right = 0x27, Down = 0x28,
    Num0 = 0x30, Num1, Num2, Num3, Num4, Num5, Num6, Num7, Num8, Num9,
    A = 0x41, B, C, D, E, F, G, H, I, J, K, L, M,
    N, O, P, Q, R, S, T, U, V, W, X, Y, Z,
    F1 = 0x70, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12
};
} // namespace Key

// 注意：不能叫 MB_LEFT / MB_RIGHT —— winuser.h 里已有同名 MessageBox 宏
enum MouseButton {
    MOUSE_LEFT   = 0,
    MOUSE_RIGHT  = 1,
    MOUSE_MIDDLE = 2,
    MOUSE_BUTTON_COUNT = 3
};

class Input {
public:
    static const int MAX_KEYS = 256;

    // ---- 窗口层写入 ----
    void onKeyDown(int vk) {
        if (vk < 0 || vk >= MAX_KEYS) return;
        if (!m_keyDown[vk]) m_keyPressed[vk] = true;
        m_keyDown[vk] = true;
    }

    void onKeyUp(int vk) {
        if (vk < 0 || vk >= MAX_KEYS) return;
        m_keyDown[vk]    = false;
        m_keyReleased[vk] = true;
    }

    void onMouseButton(int btn, bool down) {
        if (btn < 0 || btn >= MOUSE_BUTTON_COUNT) return;
        if (down && !m_mouseDown[btn]) m_mousePressed[btn] = true;
        if (!down && m_mouseDown[btn]) m_mouseReleased[btn] = true;
        m_mouseDown[btn] = down;
    }

    void onMouseDelta(int dx, int dy) {
        m_mouseDX += dx;
        m_mouseDY += dy;
    }

    void onWheel(int delta) { m_wheel += delta; }

    // ---- 游戏层读取 ----
    bool keyDown(int vk) const {
        return (vk >= 0 && vk < MAX_KEYS) ? m_keyDown[vk] : false;
    }
    bool keyPressed(int vk) const {
        return (vk >= 0 && vk < MAX_KEYS) ? m_keyPressed[vk] : false;
    }
    bool keyReleased(int vk) const {
        return (vk >= 0 && vk < MAX_KEYS) ? m_keyReleased[vk] : false;
    }
    bool mouseDown(int btn) const {
        return (btn >= 0 && btn < MOUSE_BUTTON_COUNT) ? m_mouseDown[btn] : false;
    }
    bool mousePressed(int btn) const {
        return (btn >= 0 && btn < MOUSE_BUTTON_COUNT) ? m_mousePressed[btn] : false;
    }

    int mouseDX() const { return m_mouseDX; }
    int mouseDY() const { return m_mouseDY; }
    int wheel()   const { return m_wheel; }

    // 每帧渲染完成后调用：清掉「一次性」状态
    void endFrame() {
        for (int i = 0; i < MAX_KEYS; ++i) { m_keyPressed[i] = false; m_keyReleased[i] = false; }
        for (int i = 0; i < MOUSE_BUTTON_COUNT; ++i) { m_mousePressed[i] = false; m_mouseReleased[i] = false; }
        m_mouseDX = 0;
        m_mouseDY = 0;
        m_wheel   = 0;
    }

private:
    bool m_keyDown[MAX_KEYS]     = {};
    bool m_keyPressed[MAX_KEYS]  = {};
    bool m_keyReleased[MAX_KEYS] = {};

    bool m_mouseDown[MOUSE_BUTTON_COUNT]     = {};
    bool m_mousePressed[MOUSE_BUTTON_COUNT]  = {};
    bool m_mouseReleased[MOUSE_BUTTON_COUNT] = {};

    int m_mouseDX = 0;
    int m_mouseDY = 0;
    int m_wheel   = 0;
};

} // namespace bt
