// ============================================================================
//  shell.cpp — 全屏主界面与设置界面实现（Minecraft 风格）
//
//  视觉规则（改配色/尺寸前先读这段）：
//    - 底纹是「全屏平铺的泥土」压暗 + 上下渐变，任何时候都不出现浮窗面板
//    - 控件一律是「石质底 + 1px 黑描边 + 高光/暗边斜面」；凹陷（滑块槽）斜面反向
//    - 所有文字都带 1 格偏移的硬阴影，偏移量 = 当前文字放大倍数
//    - 文字放大只用整数倍：点阵字体放大非整数倍会把像素格切碎、边缘发毛
// ============================================================================
#include "shell.h"
#include "../core/log.h"
#include "../core/version.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>

namespace bt {

namespace {

const float kBrightLo = 0.60f;     // 与 config.cpp 的亮度钳制范围保持一致
const float kBrightHi = 1.60f;

// ---- 配色 ----
const Color kDirtTint      (0.460f, 0.440f, 0.500f);            // 泥土整体压暗系数
const Color kShade         (0.000f, 0.000f, 0.000f, 0.45f);     // 上下渐变压暗

const Color kText          (1.000f, 1.000f, 1.000f);
const Color kTextHover     (1.000f, 1.000f, 0.627f);            // MC 悬停的淡黄
const Color kTextDim       (0.620f, 0.620f, 0.620f);
const Color kTextShadow    (0.130f, 0.130f, 0.150f, 1.0f);

const Color kSplashColor   (1.000f, 1.000f, 0.000f);
const Color kSplashShadow  (0.250f, 0.250f, 0.000f);

const Color kBtnTint       (0.560f, 0.560f, 0.560f);
const Color kBtnTintHover  (0.780f, 0.820f, 0.980f);            // 悬停偏冷蓝
const Color kBtnTintPress  (0.420f, 0.450f, 0.560f);
const Color kSliderTint    (0.340f, 0.340f, 0.340f);
const Color kSliderTintHov (0.440f, 0.440f, 0.440f);
const Color kHandleTint    (0.760f, 0.760f, 0.760f);

const Color kOutline       (0.000f, 0.000f, 0.000f, 1.00f);
const Color kBevelLight    (1.000f, 1.000f, 1.000f, 0.50f);
const Color kBevelDark     (0.000f, 0.000f, 0.000f, 0.50f);

// 斜标语（Minecraft 的彩蛋位；启动时随机挑一条）
const char *kSplashes[] = {
    "零第三方库！",
    "C++ 手写光栅器！",
    "别按 Esc！",
    "纯天然无添加！",
    "一个像素一个像素画！",
    "没有引擎，只有骨气！",
};
const int kSplashCount = static_cast<int>(sizeof(kSplashes) / sizeof(kSplashes[0]));

// 文字基线：把一行字视觉居中在矩形里
float baselineIn(const UIRenderer &ui, const Font &f, const Rect &r) {
    return r.centerY() + static_cast<float>(f.pixelHeight()) * ui.textScale() * 0.42f;
}

// 控件底：石质渐变 + 黑描边 + 斜面。inset = true 画成凹陷（滑块槽）
void drawWidgetFrame(UIRenderer &ui, const UIGfx &gfx, const Rect &r,
                     const Color &tint, bool inset) {
    // 纹理自上而下由亮到暗，而 GL 的 v=0 在底部，所以顶点 UV 的 v 是 1 -> 0
    ui.texQuad(gfx.widget, r.x, r.y, r.w, r.h, 0.0f, 1.0f, 1.0f, 0.0f, tint);
    ui.rectOutline(r.x, r.y, r.w, r.h, 1.0f, kOutline);

    const float b = std::max(1.0f, std::floor(r.h / 40.0f));
    const Color tl = inset ? kBevelDark  : kBevelLight;
    const Color br = inset ? kBevelLight : kBevelDark;

    ui.rect(r.x + 1.0f, r.y + 1.0f, r.w - 2.0f, b, tl);                   // 上
    ui.rect(r.x + 1.0f, r.y + 1.0f, b, r.h - 2.0f, tl);                   // 左
    ui.rect(r.x + 1.0f, r.y + r.h - 1.0f - b, r.w - 2.0f, b, br);         // 下
    ui.rect(r.x + r.w - 1.0f - b, r.y + 1.0f, b, r.h - 2.0f, br);         // 右
}

// 带阴影的文字：同一行画两遍、错开一格。Minecraft 的辨识度一半来自这个偏移
void drawShadowText(UIRenderer &ui, float x, float baselineY, const char *utf8,
                    const Color &c) {
    const float off = ui.textScale();
    ui.text(x + off, baselineY + off, utf8, kTextShadow);
    ui.text(x, baselineY, utf8, c);
}

void drawShadowTextCentered(UIRenderer &ui, float centerX, float baselineY,
                            const char *utf8, const Color &c) {
    const float off = ui.textScale();
    ui.textCentered(centerX + off, baselineY + off, utf8, kTextShadow);
    ui.textCentered(centerX, baselineY, utf8, c);
}

void drawShadowTextRight(UIRenderer &ui, float rightX, float baselineY,
                         const char *utf8, const Color &c) {
    const float off = ui.textScale();
    ui.textRight(rightX + off, baselineY + off, utf8, kTextShadow);
    ui.textRight(rightX, baselineY, utf8, c);
}

} // namespace

// ---------------------------------------------------------------------------
//  缩放与布局
// ---------------------------------------------------------------------------
float Shell::uiScale(int height) {
    float s = static_cast<float>(height) / 720.0f;
    if (s < 0.80f) s = 0.80f;
    if (s > 2.20f) s = 2.20f;
    return s;
}

// 点阵字体只按整数倍放大，否则像素格对不齐
int Shell::labelScale(int height) {
    const int k = static_cast<int>(std::floor(uiScale(height) * 2.0f + 0.5f));
    return std::min(4, std::max(1, k));
}

int Shell::titleScale(int height) {
    const int k = static_cast<int>(std::floor(uiScale(height) * 4.0f + 0.5f));
    return std::min(8, std::max(2, k));
}

Shell::MenuLayout Shell::menuLayout(int width, int height) {
    const float s = uiScale(height);

    MenuLayout L;
    L.titleBase = static_cast<float>(height) * 0.19f;

    const float bw  = 400.0f * s;
    const float bh  = 40.0f * s;
    const float gap = 8.0f * s;
    const float bx  = (static_cast<float>(width) - bw) * 0.5f;

    float by = static_cast<float>(height) * 0.36f;
    for (int i = 0; i < BTN_COUNT; ++i) {
        L.buttons[i] = Rect{bx, by, bw, bh};
        by += bh + gap;
    }
    return L;
}

Shell::SettingsLayout Shell::settingsLayout(int width, int height) {
    const float s = uiScale(height);
    const float fw = static_cast<float>(width);

    SettingsLayout L;
    L.titleBase = static_cast<float>(height) * 0.19f;

    const float bw = 400.0f * s;
    const float bh = 40.0f * s;
    const float bx = (fw - bw) * 0.5f;

    float y = static_cast<float>(height) * 0.34f;
    L.sliders[0] = Rect{bx, y, bw, bh};   y += bh + 12.0f * s;
    L.sliders[1] = Rect{bx, y, bw, bh};   y += bh + 40.0f * s;
    L.done       = Rect{bx, y, bw, bh};   y += bh + 30.0f * s;
    L.noteBase   = y;
    return L;
}

Rect Shell::menuButtonRect(int index, int width, int height) {
    const MenuLayout L = menuLayout(width, height);
    return L.buttons[std::min(BTN_COUNT - 1, std::max(0, index))];
}

Rect Shell::settingsSliderRect(int index, int width, int height) {
    const SettingsLayout L = settingsLayout(width, height);
    return L.sliders[(index == 1) ? 1 : 0];
}

// ---------------------------------------------------------------------------
//  生命周期
// ---------------------------------------------------------------------------
bool Shell::init(const GameSettings &s, Audio *audio) {
    m_settings = s;
    m_audio    = audio;

    // 16px 是宋体内嵌点阵的档位之一：这个尺寸下关掉抗锯齿就是硬边点阵字，
    // 再靠整数倍放大得到像素风；换别的字号会退化成「被裁掉的轮廓字」。
    if (!m_fontUi.init(16, true)) {
        BT_ERR("shell: pixel font init failed");
        return false;
    }
    if (!m_gfx.init()) {
        BT_ERR("shell: ui texture init failed");
        m_fontUi.shutdown();
        return false;
    }

    m_screen      = Screen::MainMenu;
    m_splashIndex = static_cast<int>(std::time(nullptr) % kSplashCount);
    BT_INFO("shell ready: fullscreen minecraft-style menu + settings");
    return true;
}

void Shell::shutdown() {
    m_gfx.shutdown();
    m_fontUi.shutdown();
}

void Shell::openMainMenu() { m_screen = Screen::MainMenu; }
void Shell::openSettings() { m_screen = Screen::Settings; }
void Shell::hide()         { m_screen = Screen::Hidden; }

bool Shell::escape() {
    if (m_screen == Screen::Settings) {
        m_screen = Screen::MainMenu;
        m_activeSlider = -1;
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
//  交互
// ---------------------------------------------------------------------------
bool Shell::runSlider(int index, const Rect &track, float &value, float lo, float hi,
                      bool hovered, bool pressed, bool held) {
    (void)hovered;
    const float pad = std::max(6.0f, track.h * 0.35f);
    const Rect hit{track.x - pad, track.y - pad * 0.5f,
                   track.w + pad * 2.0f, track.h + pad};

    if (pressed && hit.has(static_cast<float>(m_mouseX), static_cast<float>(m_mouseY))) {
        m_activeSlider = index;
    }

    bool changed = false;
    if (m_activeSlider == index && held) {
        float t = (static_cast<float>(m_mouseX) - track.x) / track.w;
        if (t < 0.0f) t = 0.0f;
        if (t > 1.0f) t = 1.0f;
        const float nv = lo + t * (hi - lo);
        if (std::fabs(nv - value) > 1e-4f) {
            value   = nv;
            changed = true;
        }
    }
    if (!held && m_activeSlider == index) m_activeSlider = -1;
    return changed;
}

ShellAction Shell::update(const Input &in, int mouseX, int mouseY, int width, int height) {
    m_mouseX = mouseX;
    m_mouseY = mouseY;

    if (m_screen == Screen::Hidden) return ShellAction::None;

    const bool  held    = in.mouseDown(MOUSE_LEFT);
    const bool  pressed = in.mousePressed(MOUSE_LEFT);
    const bool  confirm = in.keyPressed(Key::Enter);
    const float fx = static_cast<float>(mouseX);
    const float fy = static_cast<float>(mouseY);

    ShellAction action = ShellAction::None;

    // ---------------- 主界面 ----------------
    if (m_screen == Screen::MainMenu) {
        const MenuLayout L = menuLayout(width, height);

        m_hoverButton = -1;
        for (int i = 0; i < BTN_COUNT; ++i) {
            if (L.buttons[i].has(fx, fy)) { m_hoverButton = i; break; }
        }

        if (pressed && m_hoverButton >= 0) {
            m_pressButton = m_hoverButton;
            if (m_audio) m_audio->playClick();
        }

        int activate = -1;
        if (!held) {
            if (m_pressButton >= 0 && m_pressButton == m_hoverButton) activate = m_pressButton;
            m_pressButton = -1;
        }
        if (confirm && activate < 0) activate = BTN_PLAY;    // 回车 = 直接开单人游戏

        switch (activate) {
        case BTN_PLAY:     action = ShellAction::StartSinglePlayer; break;
        case BTN_SETTINGS: m_screen = Screen::Settings; m_activeSlider = -1; break;
        case BTN_QUIT:     action = ShellAction::Quit; break;
        default: break;
        }
        return action;
    }

    // ---------------- 设置页 ----------------
    const SettingsLayout L = settingsLayout(width, height);

    m_hoverSlider = -1;
    for (int i = 0; i < 2; ++i) {
        if (L.sliders[i].has(fx, fy)) { m_hoverSlider = i; break; }
    }

    const int prevActive = m_activeSlider;

    const bool chB = runSlider(0, L.sliders[0], m_settings.brightness, kBrightLo, kBrightHi,
                               m_hoverSlider == 0, pressed, held);
    const bool chV = runSlider(1, L.sliders[1], m_settings.volume, 0.0f, 1.0f,
                               m_hoverSlider == 1, pressed, held);

    if (chB || chV) m_settingsChanged = true;
    if (chV && m_audio) m_audio->setVolume(m_settings.volume);
    // 松开音量滑块时给一声，让玩家立刻听到当前音量
    if (prevActive == 1 && m_activeSlider != 1 && m_audio) m_audio->playClick();

    // 完成按钮
    const bool doneHover = L.done.has(fx, fy);
    if (pressed && doneHover) {
        m_pressButton = kDoneButton;
        if (m_audio) m_audio->playClick();
    }
    bool done = false;
    if (!held) {
        if (m_pressButton == kDoneButton && doneHover) done = true;
        m_pressButton = -1;
    }
    if (confirm) done = true;

    if (done) {
        m_screen = Screen::MainMenu;
        m_activeSlider = -1;
    }

    return action;
}

// ---------------------------------------------------------------------------
//  绘制
// ---------------------------------------------------------------------------
void Shell::render(UIRenderer &ui, int width, int height) {
    if (m_screen == Screen::Hidden) return;

    ui.begin(width, height, m_fontUi);
    renderBackdrop(ui, width, height);

    if (m_screen == Screen::MainMenu) renderMainMenu(ui, width, height);
    else                              renderSettings(ui, width, height);

    ui.end();
}

void Shell::renderBackdrop(UIRenderer &ui, int w, int h) {
    const float fw = static_cast<float>(w);
    const float fh = static_cast<float>(h);

    // 泥土按「每个泥点 cell 像素」放大平铺；cell 跟随窗口高度，观感不随分辨率漂移
    const float cell = 32.0f * uiScale(h);
    ui.texQuad(m_gfx.dirt, 0.0f, 0.0f, fw, fh,
               0.0f, 0.0f, fw / cell, fh / cell, kDirtTint);

    // 上下各压一层渐变，做出 Minecraft 主菜单那种「中间略亮」的纵深
    const float band = fh * 0.30f;
    ui.texQuad(m_gfx.fade, 0.0f, 0.0f, fw, band, 0.0f, 1.0f, 1.0f, 0.0f, kShade);
    ui.texQuad(m_gfx.fade, 0.0f, fh - band, fw, band, 0.0f, 0.0f, 1.0f, 1.0f, kShade);
}

void Shell::drawButton(UIRenderer &ui, const Rect &r, const char *label,
                       bool hovered, bool pressed, bool enabled) {
    Color tint = kBtnTint;
    if (!enabled)     tint = kBtnTint.scaled(0.55f);
    else if (pressed) tint = kBtnTintPress;
    else if (hovered) tint = kBtnTintHover;

    drawWidgetFrame(ui, m_gfx, r, tint, false);

    const Color fg = !enabled ? kTextDim : (hovered ? kTextHover : kText);
    drawShadowTextCentered(ui, r.centerX(), baselineIn(ui, m_fontUi, r), label, fg);
}

void Shell::drawSlider(UIRenderer &ui, const Rect &track, const char *label,
                       const char *valueText, float t, bool hovered, bool active) {
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;

    drawWidgetFrame(ui, m_gfx, track, (hovered || active) ? kSliderTintHov : kSliderTint, true);

    // 手柄：宽度按槽高取，贴到两端时也不会越界
    const float hw = std::max(8.0f, track.h * 0.32f);
    const Rect  handle{track.x + (track.w - hw) * t, track.y, hw, track.h};
    drawWidgetFrame(ui, m_gfx, handle,
                    (hovered || active) ? kHandleTint : kHandleTint.scaled(0.85f), false);

    // 标签压在滑道上 —— Minecraft 的选项就是这么写的
    char buf[128];
    std::snprintf(buf, sizeof(buf), "%s：%s", label, valueText);
    drawShadowTextCentered(ui, track.centerX(), baselineIn(ui, m_fontUi, track), buf, kText);
}

void Shell::drawCornerText(UIRenderer &ui, int w, int h, const char *rightText) {
    ui.setTextScale(1.0f);
    const float base = static_cast<float>(h) - 9.0f;

    char ver[128];
    std::snprintf(ver, sizeof(ver), "%s   核心 %s", BT_VERSION_STRING, coreString());
    drawShadowText(ui, 6.0f, base, ver, kText);

    if (rightText && rightText[0]) {
        drawShadowTextRight(ui, static_cast<float>(w) - 6.0f, base, rightText, kText);
    }
}

void Shell::renderMainMenu(UIRenderer &ui, int w, int h) {
    const MenuLayout L  = menuLayout(w, h);
    const float      fw = static_cast<float>(w);
    const float      cx = fw * 0.5f;

    // 标题
    ui.setTextScale(static_cast<float>(titleScale(h)));
    const float titleW = ui.textWidth(BT_PROJECT_TITLE);
    drawShadowTextCentered(ui, cx, L.titleBase, BT_PROJECT_TITLE, kText);

    // 黄色斜标语：压在标题右端之外，别糊到字上
    ui.setTextScale(static_cast<float>(labelScale(h)));
    const char *splash = kSplashes[m_splashIndex];
    const float sx = cx + titleW * 0.5f + 96.0f * uiScale(h);
    const float sy = L.titleBase - 34.0f * uiScale(h);
    ui.textRotated(sx + 2.0f, sy + 2.0f, -20.0f, splash, kSplashShadow);
    ui.textRotated(sx, sy, -20.0f, splash, kSplashColor);

    // 按钮
    static const char *kLabels[BTN_COUNT] = { "单人游戏", "设置", "退出游戏" };
    for (int i = 0; i < BTN_COUNT; ++i) {
        const bool hovered = (i == m_hoverButton);
        const bool pressed = (i == m_pressButton) && hovered;
        drawButton(ui, L.buttons[i], kLabels[i], hovered, pressed, true);
    }

    drawCornerText(ui, w, h, "版权所有 © 2026 · 保留所有权利");
}

void Shell::renderSettings(UIRenderer &ui, int w, int h) {
    const SettingsLayout L  = settingsLayout(w, h);
    const float          fw = static_cast<float>(w);

    ui.setTextScale(static_cast<float>(std::max(2, titleScale(h) - 1)));
    drawShadowTextCentered(ui, fw * 0.5f, L.titleBase, "设置", kText);

    ui.setTextScale(static_cast<float>(labelScale(h)));

    char buf[32];
    const float tB = (m_settings.brightness - kBrightLo) / (kBrightHi - kBrightLo);
    std::snprintf(buf, sizeof(buf), "%.0f%%", static_cast<double>(m_settings.brightness * 100.0f));
    drawSlider(ui, L.sliders[0], "亮度", buf, tB, m_hoverSlider == 0, m_activeSlider == 0);

    std::snprintf(buf, sizeof(buf), "%.0f%%", static_cast<double>(m_settings.volume * 100.0f));
    drawSlider(ui, L.sliders[1], "音量", buf, m_settings.volume,
               m_hoverSlider == 1, m_activeSlider == 1);

    const bool doneHover = L.done.has(static_cast<float>(m_mouseX),
                                      static_cast<float>(m_mouseY));
    const bool donePress = (m_pressButton == kDoneButton) && doneHover;
    drawButton(ui, L.done, "完成", doneHover, donePress, true);

    ui.setTextScale(1.0f);
    drawShadowTextCentered(ui, fw * 0.5f, L.noteBase, "更多设置项后续版本开放", kTextDim);

    drawCornerText(ui, w, h, "Esc 返回");
}

} // namespace bt
