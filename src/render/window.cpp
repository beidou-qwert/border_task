// ============================================================================
//  window.cpp — Win32 窗口 + OpenGL 上下文创建实现
//
//  现代上下文创建必须走「临时窗口」两步法：
//    1) 先用一个隐藏窗口建一个 legacy 上下文，借此拿到 wglChoosePixelFormatARB /
//       wglCreateContextAttribsARB（这两个扩展只有在存在当前上下文时才可解析）
//    2) 销毁临时上下文，在正式窗口上用 ARB 选择像素格式，再创建 3.x core 上下文
// ============================================================================
#include "window.h"
#include "gl_api.h"
#include "../core/log.h"

namespace bt {

namespace {

const wchar_t *kDummyClass = L"bt_dummy_wndclass";
const wchar_t *kMainClass  = L"bt_main_wndclass";

HINSTANCE moduleInstance() { return GetModuleHandleW(nullptr); }

void *openglModule() {
    HMODULE m = GetModuleHandleW(L"opengl32.dll");
    if (!m) m = LoadLibraryW(L"opengl32.dll");
    return reinterpret_cast<void *>(m);
}

// 用临时窗口把 WGL 扩展入口点拉起来
bool bootstrapWGL() {
    WNDCLASSEXW wc = {};
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_OWNDC;
    wc.lpfnWndProc   = DefWindowProcW;
    wc.hInstance     = moduleInstance();
    wc.lpszClassName = kDummyClass;
    RegisterClassExW(&wc);

    HWND dummy = CreateWindowExW(0, kDummyClass, L"bt_dummy", WS_OVERLAPPEDWINDOW,
                                 0, 0, 64, 64, nullptr, nullptr, moduleInstance(), nullptr);
    if (!dummy) {
        BT_ERR("bootstrap: dummy window creation failed (err=%lu)", GetLastError());
        return false;
    }

    HDC ddc = GetDC(dummy);

    PIXELFORMATDESCRIPTOR pfd = {};
    pfd.nSize      = sizeof(pfd);
    pfd.nVersion   = 1;
    pfd.dwFlags    = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cDepthBits = 24;
    pfd.cStencilBits = 8;

    int pf = ChoosePixelFormat(ddc, &pfd);
    if (pf == 0 || !SetPixelFormat(ddc, pf, &pfd)) {
        BT_ERR("bootstrap: SetPixelFormat failed (err=%lu)", GetLastError());
        ReleaseDC(dummy, ddc);
        DestroyWindow(dummy);
        return false;
    }

    HGLRC drc = wglCreateContext(ddc);
    if (!drc || !wglMakeCurrent(ddc, drc)) {
        BT_ERR("bootstrap: legacy context creation failed (err=%lu)", GetLastError());
        if (drc) wglDeleteContext(drc);
        ReleaseDC(dummy, ddc);
        DestroyWindow(dummy);
        return false;
    }

    int missing = gl::loadAll(openglModule());
    BT_INFO("WGL bootstrap done, missing entries = %d", missing);

    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(drc);
    ReleaseDC(dummy, ddc);
    DestroyWindow(dummy);
    UnregisterClassW(kDummyClass, moduleInstance());

    return gl::wglCreateContextAttribsARB != nullptr;
}

} // namespace

// ---------------------------------------------------------------------------
//  创建窗口与上下文
// ---------------------------------------------------------------------------
bool Window::create(const WindowDesc &desc, Input *input) {
    m_input  = input;
    m_hinst  = moduleInstance();
    m_width  = desc.width;
    m_height = desc.height;

    // 显示器刷新率：用于判断垂直同步是否已足以锁定 60 帧
    DEVMODEW dm = {};
    dm.dmSize = sizeof(dm);
    if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &dm) && dm.dmDisplayFrequency > 1) {
        m_refreshHz = static_cast<int>(dm.dmDisplayFrequency);
    }

    if (!bootstrapWGL()) {
        BT_ERR("WGL bootstrap failed: no wglCreateContextAttribsARB (driver too old?)");
        return false;
    }

    WNDCLASSEXW wc = {};
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_OWNDC | CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = &Window::wndProcThunk;
    wc.hInstance     = m_hinst;
    wc.hCursor       = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));   // IDC_ARROW
    wc.lpszClassName = kMainClass;
    RegisterClassExW(&wc);

    // 按客户区尺寸反算窗口尺寸
    RECT rc = { 0, 0, desc.width, desc.height };
    DWORD style = WS_OVERLAPPEDWINDOW;
    AdjustWindowRect(&rc, style, FALSE);

    m_hwnd = CreateWindowExW(0, kMainClass, desc.title, style,
                             CW_USEDEFAULT, CW_USEDEFAULT,
                             rc.right - rc.left, rc.bottom - rc.top,
                             nullptr, nullptr, m_hinst, this);
    if (!m_hwnd) {
        BT_ERR("main window creation failed (err=%lu)", GetLastError());
        return false;
    }

    if (!buildGLContext()) {
        return false;
    }

    ShowWindow(m_hwnd, SW_SHOW);
    UpdateWindow(m_hwnd);

    BT_INFO("window ready: %dx%d  GL=%s  GLSL=%s",
            m_width, m_height,
            reinterpret_cast<const char *>(glGetString(GL_VERSION)),
            reinterpret_cast<const char *>(glGetString(0x8B8C /* GL_SHADING_LANGUAGE_VERSION */)));
    BT_INFO("display refresh: %d Hz  vsync=%s", m_refreshHz, m_vsync ? "on" : "off");
    return true;
}

bool Window::buildGLContext() {
    m_hdc = GetDC(m_hwnd);
    if (!m_hdc) {
        BT_ERR("GetDC failed");
        return false;
    }

    int pixelFormat = 0;
    if (gl::wglChoosePixelFormatARB) {
        const int attribs[] = {
            WGL_DRAW_TO_WINDOW_ARB, GL_TRUE,
            WGL_SUPPORT_OPENGL_ARB, GL_TRUE,
            WGL_DOUBLE_BUFFER_ARB,  GL_TRUE,
            WGL_ACCELERATION_ARB,   WGL_FULL_ACCELERATION_ARB,
            WGL_PIXEL_TYPE_ARB,     WGL_TYPE_RGBA_ARB,
            WGL_COLOR_BITS_ARB,     32,
            WGL_ALPHA_BITS_ARB,     8,
            WGL_DEPTH_BITS_ARB,     24,
            WGL_STENCIL_BITS_ARB,   8,
            WGL_SAMPLE_BUFFERS_ARB, 1,
            WGL_SAMPLES_ARB,        4,
            0
        };
        UINT numFormats = 0;
        if (!gl::wglChoosePixelFormatARB(m_hdc, attribs, nullptr, 1, &pixelFormat, &numFormats)
            || numFormats == 0) {
            // 退一步：不要 MSAA
            const int fallback[] = {
                WGL_DRAW_TO_WINDOW_ARB, GL_TRUE,
                WGL_SUPPORT_OPENGL_ARB, GL_TRUE,
                WGL_DOUBLE_BUFFER_ARB,  GL_TRUE,
                WGL_PIXEL_TYPE_ARB,     WGL_TYPE_RGBA_ARB,
                WGL_COLOR_BITS_ARB,     32,
                WGL_DEPTH_BITS_ARB,     24,
                0
            };
            if (!gl::wglChoosePixelFormatARB(m_hdc, fallback, nullptr, 1, &pixelFormat, &numFormats)
                || numFormats == 0) {
                BT_WARN("wglChoosePixelFormatARB failed, falling back to ChoosePixelFormat");
                pixelFormat = 0;
            }
        }
    }

    PIXELFORMATDESCRIPTOR pfd = {};
    if (pixelFormat == 0) {
        pfd.nSize      = sizeof(pfd);
        pfd.nVersion   = 1;
        pfd.dwFlags    = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
        pfd.iPixelType = PFD_TYPE_RGBA;
        pfd.cColorBits = 32;
        pfd.cDepthBits = 24;
        pfd.cStencilBits = 8;
        pixelFormat = ChoosePixelFormat(m_hdc, &pfd);
    } else {
        DescribePixelFormat(m_hdc, pixelFormat, sizeof(pfd), &pfd);
    }

    if (pixelFormat == 0 || !SetPixelFormat(m_hdc, pixelFormat, &pfd)) {
        BT_ERR("SetPixelFormat failed (err=%lu)", GetLastError());
        return false;
    }

    // 依次尝试 3.3 core -> 3.2 core -> 3.0，全部失败则回退 legacy 上下文
    struct Attempt { int major, minor; bool core; };
    const Attempt attempts[] = {
        { 3, 3, true },
        { 3, 2, true },
        { 3, 0, false },
    };

    for (const Attempt &a : attempts) {
        int attribs[16];
        int n = 0;
        attribs[n++] = WGL_CONTEXT_MAJOR_VERSION_ARB; attribs[n++] = a.major;
        attribs[n++] = WGL_CONTEXT_MINOR_VERSION_ARB; attribs[n++] = a.minor;
        if (a.core) {
            attribs[n++] = WGL_CONTEXT_PROFILE_MASK_ARB;
            attribs[n++] = WGL_CONTEXT_CORE_PROFILE_BIT_ARB;
        }
        attribs[n++] = 0;

        m_glrc = gl::wglCreateContextAttribsARB(m_hdc, nullptr, attribs);
        if (m_glrc) {
            BT_INFO("GL context created: %d.%d%s", a.major, a.minor, a.core ? " core" : "");
            break;
        }
        BT_WARN("GL %d.%d%s context rejected, trying next", a.major, a.minor, a.core ? " core" : "");
    }

    if (!m_glrc) {
        m_glrc = wglCreateContext(m_hdc);
        BT_WARN("falling back to legacy GL context");
    }
    if (!m_glrc) {
        BT_ERR("wglCreateContext failed (err=%lu)", GetLastError());
        return false;
    }
    if (!wglMakeCurrent(m_hdc, m_glrc)) {
        BT_ERR("wglMakeCurrent failed (err=%lu)", GetLastError());
        return false;
    }

    gl::loadAll(openglModule());
    if (gl::wglSwapIntervalEXT) {
        gl::wglSwapIntervalEXT(1);   // 垂直同步：无撕裂，且 60Hz 屏天然锁 60
        m_vsync = true;
    }
    return true;
}

void Window::setVsync(bool on) {
    if (!gl::wglSwapIntervalEXT) return;
    gl::wglSwapIntervalEXT(on ? 1 : 0);
    m_vsync = on;
}

void Window::destroy() {
    if (m_glrc) {
        wglMakeCurrent(nullptr, nullptr);
        wglDeleteContext(m_glrc);
        m_glrc = nullptr;
    }
    if (m_hdc && m_hwnd) {
        ReleaseDC(m_hwnd, m_hdc);
        m_hdc = nullptr;
    }
    if (m_hwnd) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
    UnregisterClassW(kMainClass, m_hinst);
}

// ---------------------------------------------------------------------------
//  消息泵
// ---------------------------------------------------------------------------
bool Window::pump() {
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
            m_running = false;
            break;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return m_running;
}

void Window::swapBuffers() {
    if (m_hdc) SwapBuffers(m_hdc);
}

// ---------------------------------------------------------------------------
//  鼠标锁定
// ---------------------------------------------------------------------------
void Window::centerCursor() {
    if (!m_hwnd) return;
    RECT rc;
    if (!GetClientRect(m_hwnd, &rc)) return;
    POINT c;
    c.x = (rc.left + rc.right) / 2;
    c.y = (rc.top + rc.bottom) / 2;
    ClientToScreen(m_hwnd, &c);
    m_centerX = c.x;
    m_centerY = c.y;
}

void Window::setCursorCaptured(bool on) {
    if (m_captured == on) return;
    m_captured = on;

    if (on) {
        centerCursor();
        SetCursorPos(m_centerX, m_centerY);
        ShowCursor(FALSE);
        SetCapture(m_hwnd);
        RECT rc;
        GetClientRect(m_hwnd, &rc);
        RECT clip = rc;
        ClientToScreen(m_hwnd, reinterpret_cast<POINT *>(&clip.left));
        ClientToScreen(m_hwnd, reinterpret_cast<POINT *>(&clip.right));
        ClipCursor(&clip);
    } else {
        ReleaseCapture();
        ClipCursor(nullptr);
        ShowCursor(TRUE);
    }
}

// ---------------------------------------------------------------------------
//  窗口过程
// ---------------------------------------------------------------------------
LRESULT CALLBACK Window::wndProcThunk(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        CREATESTRUCTW *cs = reinterpret_cast<CREATESTRUCTW *>(lp);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
    }
    Window *self = reinterpret_cast<Window *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self) return self->handleMessage(hwnd, msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT Window::handleMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CLOSE:
        requestQuit();
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;

    case WM_SIZE:
        if (wp == SIZE_MINIMIZED) {
            m_minimized = true;
        } else {
            m_minimized = false;
            m_width  = LOWORD(lp);
            m_height = HIWORD(lp);
            if (m_width > 0 && m_height > 0) m_resized = true;
        }
        return 0;

    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if (m_input) m_input->onKeyDown(static_cast<int>(wp));
        // Alt+F4 之类的系统键交给默认处理
        if (msg == WM_SYSKEYDOWN) break;
        return 0;

    case WM_KEYUP:
    case WM_SYSKEYUP:
        if (m_input) m_input->onKeyUp(static_cast<int>(wp));
        if (msg == WM_SYSKEYUP) break;
        return 0;

    case WM_LBUTTONDOWN: if (m_input) m_input->onMouseButton(MOUSE_LEFT, true);   return 0;
    case WM_LBUTTONUP:   if (m_input) m_input->onMouseButton(MOUSE_LEFT, false);  return 0;
    case WM_RBUTTONDOWN: if (m_input) m_input->onMouseButton(MOUSE_RIGHT, true);  return 0;
    case WM_RBUTTONUP:   if (m_input) m_input->onMouseButton(MOUSE_RIGHT, false); return 0;
    case WM_MBUTTONDOWN: if (m_input) m_input->onMouseButton(MOUSE_MIDDLE, true);  return 0;
    case WM_MBUTTONUP:   if (m_input) m_input->onMouseButton(MOUSE_MIDDLE, false); return 0;

    case WM_MOUSEWHEEL:
        if (m_input) m_input->onWheel(GET_WHEEL_DELTA_WPARAM(wp));
        return 0;

    case WM_MOUSEMOVE: {
        const int mx = static_cast<int>(static_cast<short>(LOWORD(lp)));
        const int my = static_cast<int>(static_cast<short>(HIWORD(lp)));
        m_mouseX = mx;
        m_mouseY = my;

        if (m_captured && m_input) {
            // 客户区中心
            RECT rc;
            GetClientRect(hwnd, &rc);
            const int cx = (rc.left + rc.right) / 2;
            const int cy = (rc.top + rc.bottom) / 2;

            const int dx = mx - cx;
            const int dy = my - cy;
            if (dx != 0 || dy != 0) {
                m_input->onMouseDelta(dx, dy);
                centerCursor();
                SetCursorPos(m_centerX, m_centerY);
            }
        }
        return 0;
    }

    case WM_ACTIVATEAPP:
        if (wp == FALSE) setCursorCaptured(false);
        return 0;

    case WM_KILLFOCUS:
        setCursorCaptured(false);
        return 0;

    case WM_ERASEBKGND:
        return 1;   // 由 OpenGL 全权负责绘制，禁止系统擦背景（防闪烁）

    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace bt
