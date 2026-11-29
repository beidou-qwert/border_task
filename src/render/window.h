// ============================================================================
//  window.h — Win32 窗口与 OpenGL 上下文
//  职责边界：只负责「窗口 + 上下文 + 消息泵 + 鼠标锁定」，不含任何渲染逻辑。
// ============================================================================
#pragma once
#include <windows.h>
#include "../core/input.h"

namespace bt {

struct WindowDesc {
    int            width  = 1280;
    int            height = 720;
    const wchar_t *title  = L"border_task";
};

class Window {
public:
    bool create(const WindowDesc &desc, Input *input);
    void destroy();

    // 抽干消息队列；返回 false 表示收到退出请求
    bool pump();
    void swapBuffers();

    // 显示器当前刷新率（Hz）；查询失败按 60 处理。
    // 帧率调度用它判断「垂直同步是否已经足够把帧率压到 60」。
    int  refreshHz() const { return m_refreshHz; }

    // 垂直同步开关；驱动不支持 WGL_EXT_swap_control 时是空操作。
    // 注意：--uncapped 调试模式会关掉它，正式玩家包始终开启。
    void setVsync(bool on);
    bool vsync() const { return m_vsync; }

    void setCursorCaptured(bool on);
    bool cursorCaptured() const { return m_captured; }

    int  width()  const { return m_width; }
    int  height() const { return m_height; }

    // 鼠标在客户区的位置（像素）；菜单等界面用它做命中检测
    int  mouseX() const { return m_mouseX; }
    int  mouseY() const { return m_mouseY; }

    // 消费一次「尺寸已变化」标记
    bool consumeResized() {
        bool r = m_resized;
        m_resized = false;
        return r;
    }
    bool minimized() const { return m_minimized; }

    HWND hwnd() const { return m_hwnd; }
    HDC  hdc()  const { return m_hdc; }

private:
    static LRESULT CALLBACK wndProcThunk(HWND, UINT, WPARAM, LPARAM);
    LRESULT handleMessage(HWND, UINT, WPARAM, LPARAM);

    bool buildGLContext();
    void centerCursor();
    void requestQuit() { m_running = false; }

    HWND      m_hwnd  = nullptr;
    HDC       m_hdc   = nullptr;
    HGLRC     m_glrc  = nullptr;
    HINSTANCE m_hinst = nullptr;
    Input    *m_input = nullptr;

    int  m_width     = 0;
    int  m_height    = 0;
    bool m_resized   = false;
    bool m_running   = true;
    bool m_minimized = false;
    bool m_captured  = false;
    bool m_vsync     = false;
    int  m_refreshHz = 60;
    int  m_centerX   = 0;
    int  m_centerY   = 0;
    int  m_mouseX    = 0;
    int  m_mouseY    = 0;
};

} // namespace bt
