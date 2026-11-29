// ============================================================================
//  shell_modern.cpp — 现代风格全屏主界面与设置界面实现【UITest 原型】
//
//  视觉规则（改配色 / 尺寸前先读这段）：
//    - 底色是单一奶油纯色（kBg），不再有泥土平铺与上下渐变；
//    - 控件一律是「纯色圆角矩形 + 无描边」，靠填充色深浅表达悬停 / 按压三态；
//    - 所有文字不带阴影，颜色只有「主黑 / 次级灰 / 陶土橙」三档；
//    - 字体走抗锯齿通道（微软雅黑），textScale 跟随窗口高度连续缩放
//      （点阵时代「只允许整数倍」的规则在这条通道上不适用）。
//
//  交互语义与原 Shell（src/ui/shell.cpp）逐行对齐：
//    - 主菜单：悬停高亮、按压加深、松开生效、点击音、回车 = 直接开单人游戏
//    - 设置页：滑块拖动（含命中区放宽）、音量实时生效并随松开提示音、
//              回车 = 完成、Esc = 返回主菜单（经 escape() 由上层调用）
//    - 原版滑块命中区公式按 40px 高控件设计，这里视觉轨道只有 6px，
//      故 pad 公式改为「轨道高度 × 2.5」，保证命中手感不缩水（差异已在 README 记录）
// ============================================================================
#include "shell_modern.h"
#include "../core/log.h"
#include "../core/version.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace bt {

namespace {

// 与 config.cpp 的亮度钳制范围保持一致（原 Shell 同款，禁止改动）
const float kBrightLo = 0.60f;
const float kBrightHi = 1.60f;

// ---------------------------------------------------------------------------
//  配色 —— Claude 官网风格的暖色浅主题：奶油底 + 陶土橙点缀
//  所有颜色集中在这里，改色只动这一段；十六进制标注便于与设计稿对拍
// ---------------------------------------------------------------------------
const Color kBg             (0.957f, 0.949f, 0.929f);   // #F4F2ED 页面底色
const Color kCard           (1.000f, 1.000f, 1.000f);   // #FFFFFF 卡片 / 次级按钮底
const Color kTextPrimary    (0.122f, 0.118f, 0.114f);   // #1F1E1D 主文字
const Color kTextSecondary  (0.431f, 0.416f, 0.369f);   // #6E6A5E 次级文字 / 脚注
const Color kAccent         (0.851f, 0.467f, 0.341f);   // #D97757 陶土橙（主行动色）
const Color kAccentHover    (0.886f, 0.522f, 0.384f);   // #E28562 悬停亮一档
const Color kAccentPress    (0.769f, 0.396f, 0.278f);   // #C46547 按压暗一档
const Color kAccentDeep     (0.706f, 0.322f, 0.184f);   // #B4522F 悬停文字（深橙）
const Color kTextOnAccent   (1.000f, 1.000f, 1.000f);   // 主按钮上的白字
const Color kSecondaryHover (0.961f, 0.941f, 0.910f);   // #F5F0E8 次级按钮悬停
const Color kSecondaryPress (0.925f, 0.906f, 0.871f);   // #ECE7DE 次级按钮按压
const Color kTrack          (0.906f, 0.890f, 0.855f);   // #E7E3DA 滑块轨道
const Color kTrackFill      (0.898f, 0.780f, 0.710f);   // 轨道已填充段（轨道色与主橙的混色）
const Color kDivider        (0.925f, 0.914f, 0.882f);   // #ECE9E1 设置行分隔线
const Color kRowHover       (0.980f, 0.973f, 0.953f);   // #FAF8F3 设置行悬停底
const Color kRowPress       (0.957f, 0.945f, 0.918f);   // #F4F1EA 设置行按压底
const Color kTagFill        (0.945f, 0.929f, 0.894f);   // #F1EDE4 占位标签底
const Color kTagText        (0.604f, 0.584f, 0.541f);   // #9A958A 占位标签文字
const Color kShadow         (0.000f, 0.000f, 0.000f, 0.05f);  // 卡片软阴影（一层，克制）

// 原版底部提示文案（默认态，禁止改动）
const char *kNoteDefault = "更多设置项后续版本开放";
// 占位反馈文案（点击「按键绑定」/「语言」后临时替换默认提示，仅此而已）
const char *kNoteOverrides[2] = {
    "「按键绑定」功能开发中，敬请期待",
    "「语言」功能开发中，敬请期待",
};

// 圆角半径统一取整 —— 亚像素圆角会出现一列错位的半透明格，宁可硬取整
inline float quantRadius(float r, float w, float h) {
    if (r > w * 0.5f) r = w * 0.5f;
    if (r > h * 0.5f) r = h * 0.5f;
    if (r < 1.0f) return 0.0f;
    return std::floor(r + 0.5f);
}

// 圆角矩形：中带一个矩形 + 上下各 R 条按圆弧收进的水平条。
// 当前批次渲染器只有矩形图元，圆角靠「逐行收进」近似；R ≤ 16 时每块
// 最多 33 个 quad，整帧 UI 总量仍在两位数 draw call、千级顶点以内，开销可忽略。
void roundRect(UIRenderer &ui, float x, float y, float w, float h,
               float r, const Color &c) {
    if (w <= 0.0f || h <= 0.0f) return;
    const float rf = quantRadius(r, w, h);
    if (rf < 1.0f) { ui.rect(x, y, w, h, c); return; }

    const int R = static_cast<int>(rf);
    if (h - 2.0f * rf > 0.0f) ui.rect(x, y + rf, w, h - 2.0f * rf, c);
    for (int j = 0; j < R; ++j) {
        // 用行外缘到圆心的距离算收进量（保守），行内少许过绘与中带同色，无害
        const float dy = static_cast<float>(R - j);
        const float hc = std::sqrt(std::max(0.0f, rf * rf - dy * dy));
        const float in = rf - hc;
        if (w - 2.0f * in <= 0.0f) continue;
        ui.rect(x + in, y + static_cast<float>(j), w - 2.0f * in, 1.0f, c);
        ui.rect(x + in, y + h - static_cast<float>(j) - 1.0f, w - 2.0f * in, 1.0f, c);
    }
}

// 文字基线：把一行字视觉居中在矩形里（抗锯齿通道用 0.36 系数）
float baselineAt(const Rect &r, const Font &f, float s) {
    return r.centerY() + static_cast<float>(f.pixelHeight()) * s * 0.36f;
}

// 滑块命中区：视觉轨道只有 6px 高，命中区上下各放宽轨道高 × 2.5、
// 左右各放宽其半 —— 对应原版 40px 高控件时代的 max(6, h*0.35) 公式。
Rect sliderHitRect(const Rect &track) {
    const float pad = std::max(6.0f, track.h * 2.5f);
    return Rect{track.x - pad * 0.5f, track.y - pad,
                track.w + pad, track.h + pad * 2.0f};
}

} // namespace

// ---------------------------------------------------------------------------
//  缩放与布局
// ---------------------------------------------------------------------------
float ShellModern::uiScale(int height) {
    float s = static_cast<float>(height) / 720.0f;
    if (s < 0.80f) s = 0.80f;
    if (s > 2.20f) s = 2.20f;
    return s;
}

ShellModern::MenuLayout ShellModern::menuLayout(int width, int height) {
    const float s = uiScale(height);

    MenuLayout L;
    L.titleBase = static_cast<float>(height) * 0.26f;
    L.ruleY     = L.titleBase + 26.0f * s;

    const float bw  = 320.0f * s;
    const float bh  = 52.0f * s;
    const float gap = 16.0f * s;
    const float bx  = (static_cast<float>(width) - bw) * 0.5f;

    float by = static_cast<float>(height) * 0.40f;
    for (int i = 0; i < BTN_COUNT; ++i) {
        L.buttons[i] = Rect{bx, by, bw, bh};
        by += bh + gap;
    }
    return L;
}

ShellModern::SettingsLayout ShellModern::settingsLayout(int width, int height) {
    const float s = uiScale(height);

    SettingsLayout L;
    L.titleBase = static_cast<float>(height) * 0.16f;

    const float pw = 560.0f * s;
    const float px = (static_cast<float>(width) - pw) * 0.5f;
    const float pad   = 28.0f * s;      // 卡片内边距
    const float rowH  = 54.0f * s;      // 单行高度
    const float btnH  = 46.0f * s;
    const float btnGap = 22.0f * s;     // 最后一行与完成按钮的间距

    L.panel = Rect{px, static_cast<float>(height) * 0.225f,
                   pw, pad * 2.0f + rowH * 4.0f + btnGap + btnH};

    // 四行：0 亮度 / 1 音量 / 2 按键绑定 / 3 语言
    for (int i = 0; i < kSettingsRows; ++i) {
        L.rows[i] = Rect{px + 8.0f * s,
                         L.panel.y + pad + static_cast<float>(i) * rowH,
                         pw - 16.0f * s, rowH};
    }

    // 滑块轨道：行内左侧留标签区（130*s），右侧留数值区（74*s）
    for (int i = 0; i < 2; ++i) {
        const Rect &row = L.rows[i];
        const float tw = row.w - 130.0f * s - 74.0f * s;
        L.tracks[i] = Rect{row.x + 130.0f * s, row.centerY() - 3.0f * s, tw, 6.0f * s};
    }

    L.done = Rect{px + 28.0f * s, L.panel.y + pad + rowH * 4.0f + btnGap,
                  pw - 56.0f * s, btnH};
    L.noteBase = L.panel.y + L.panel.h + 26.0f * s;
    return L;
}

Rect ShellModern::menuButtonRect(int index, int width, int height) {
    const MenuLayout L = menuLayout(width, height);
    return L.buttons[std::min(BTN_COUNT - 1, std::max(0, index))];
}

Rect ShellModern::settingsSliderRect(int index, int width, int height) {
    const SettingsLayout L = settingsLayout(width, height);
    return L.tracks[(index == 1) ? 1 : 0];
}

Rect ShellModern::settingsRowRect(int index, int width, int height) {
    const SettingsLayout L = settingsLayout(width, height);
    return L.rows[2 + std::min(ROW_COUNT - 1, std::max(0, index))];
}

// ---------------------------------------------------------------------------
//  生命周期
// ---------------------------------------------------------------------------
bool ShellModern::init(const GameSettings &s, Audio *audio) {
    m_settings = s;
    m_audio    = audio;

    // 抗锯齿通道（第二参数 false）：微软雅黑 + GL_LINEAR，是「清晰克制」观感的根基。
    // 字号上限 48px（Font 内部钳制）；更大字号靠 textScale 连续放大，代价是轻微插值软化。
    if (!m_fontText.init(22, false)) {
        BT_ERR("modern shell: text font init failed");
        return false;
    }
    if (!m_fontTitle.init(48, false)) {
        BT_ERR("modern shell: title font init failed");
        m_fontText.shutdown();
        return false;
    }
    if (!m_fontSmall.init(16, false)) {
        BT_ERR("modern shell: small font init failed");
        m_fontTitle.shutdown();
        m_fontText.shutdown();
        return false;
    }

    m_screen       = Screen::MainMenu;
    m_noteOverride = 0;
    BT_INFO("modern shell ready: flat cream theme, aa fonts 48/22/16");
    return true;
}

void ShellModern::shutdown() {
    m_fontSmall.shutdown();
    m_fontTitle.shutdown();
    m_fontText.shutdown();
}

void ShellModern::openMainMenu() { m_screen = Screen::MainMenu; }

void ShellModern::openSettings() {
    m_screen       = Screen::Settings;
    m_activeSlider = -1;
    m_noteOverride = 0;
}

void ShellModern::hide() { m_screen = Screen::Hidden; }

bool ShellModern::escape() {
    if (m_screen == Screen::Settings) {
        m_screen       = Screen::MainMenu;
        m_activeSlider = -1;
        m_noteOverride = 0;
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
//  交互
// ---------------------------------------------------------------------------
bool ShellModern::runSlider(int index, const Rect &track, float &value, float lo, float hi,
                            bool hovered, bool pressed, bool held) {
    (void)hovered;
    const Rect hit = sliderHitRect(track);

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

ShellAction ShellModern::update(const Input &in, int mouseX, int mouseY,
                                int width, int height) {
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
        case BTN_SETTINGS: openSettings(); break;
        case BTN_QUIT:     action = ShellAction::Quit; break;
        default: break;
        }
        return action;
    }

    // ---------------- 设置页 ----------------
    const SettingsLayout L = settingsLayout(width, height);

    m_hoverSlider = -1;
    for (int i = 0; i < 2; ++i) {
        if (sliderHitRect(L.tracks[i]).has(fx, fy)) { m_hoverSlider = i; break; }
    }

    const int prevActive = m_activeSlider;

    const bool chB = runSlider(0, L.tracks[0], m_settings.brightness,
                               kBrightLo, kBrightHi, m_hoverSlider == 0, pressed, held);
    const bool chV = runSlider(1, L.tracks[1], m_settings.volume,
                               0.0f, 1.0f, m_hoverSlider == 1, pressed, held);

    if (chB || chV) m_settingsChanged = true;
    if (chV && m_audio) m_audio->setVolume(m_settings.volume);
    // 松开音量滑块时给一声，让玩家立刻听到当前音量
    if (prevActive == 1 && m_activeSlider != 1 && m_audio) m_audio->playClick();

    // 占位行（按键绑定 / 语言）：只做入口与占位反馈，不实现任何逻辑
    m_hoverRow = -1;
    for (int i = 0; i < ROW_COUNT; ++i) {
        if (L.rows[2 + i].has(fx, fy)) { m_hoverRow = i; break; }
    }
    if (pressed && m_hoverRow >= 0) {
        m_pressButton = kRowButton + m_hoverRow;
        if (m_audio) m_audio->playClick();
    }

    // 完成按钮
    const bool doneHover = L.done.has(fx, fy);
    if (pressed && doneHover) {
        m_pressButton = kDoneButton;
        if (m_audio) m_audio->playClick();
    }

    bool done = false;
    if (!held) {
        if (m_pressButton >= kRowButton && m_hoverRow >= 0 &&
            m_pressButton == kRowButton + m_hoverRow) {
            m_noteOverride = m_hoverRow + 1;   // 占位反馈：仅切换底部提示文案
        }
        if (m_pressButton == kDoneButton && doneHover) done = true;
        m_pressButton = -1;
    }
    if (confirm) done = true;

    if (done) {
        m_screen       = Screen::MainMenu;
        m_activeSlider = -1;
        m_noteOverride = 0;
    }

    return action;
}

// ---------------------------------------------------------------------------
//  绘制
// ---------------------------------------------------------------------------
void ShellModern::render(UIRenderer &ui, int width, int height) {
    if (m_screen == Screen::Hidden) return;

    ui.begin(width, height, m_fontText);
    renderBackdrop(ui, width, height);

    if (m_screen == Screen::MainMenu) renderMainMenu(ui, width, height);
    else                              renderSettings(ui, width, height);

    ui.end();
}

void ShellModern::renderBackdrop(UIRenderer &ui, int w, int h) {
    ui.rect(0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h), kBg);
}

void ShellModern::drawButton(UIRenderer &ui, const Rect &r, const char *label,
                            bool primary, bool hovered, bool pressed, float s) {
    Color fill;
    Color fg;
    if (primary) {
        // 主行动按钮（单人游戏 / 完成）：陶土橙实底 + 白字
        fill = pressed ? kAccentPress : (hovered ? kAccentHover : kAccent);
        fg   = kTextOnAccent;
    } else {
        // 次级按钮（设置 / 退出游戏）：白实底，悬停文字转深橙
        fill = pressed ? kSecondaryPress : (hovered ? kSecondaryHover : kCard);
        fg   = hovered ? kAccentDeep : kTextPrimary;
    }

    roundRect(ui, r.x, r.y, r.w, r.h, 10.0f * s, fill);

    ui.setFont(m_fontText);
    ui.setTextScale(s);
    ui.textCentered(r.centerX(), baselineAt(r, m_fontText, s), label, fg);
}

void ShellModern::drawSliderRow(UIRenderer &ui, const Rect &row, const Rect &track,
                                const char *label, const char *valueText, float t,
                                bool hovered, bool active, float s) {
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;

    ui.setFont(m_fontText);
    ui.setTextScale(s);
    const float baseline = baselineAt(row, m_fontText, s);
    ui.text(row.x + 18.0f * s, baseline, label, kTextPrimary);

    // 轨道（浅灰胶囊）+ 已填充段（暖橙沙色胶囊）
    roundRect(ui, track.x, track.y, track.w, track.h, track.h * 0.5f, kTrack);
    const float hw  = 18.0f * s;
    const float hx  = track.x + (track.w - hw) * t;
    const float fillW = std::min(track.w, (hx + hw * 0.5f) - track.x);
    if (fillW > track.h) {
        roundRect(ui, track.x, track.y, fillW, track.h, track.h * 0.5f, kTrackFill);
    }

    // 手柄：圆形，悬停 / 拖动时亮一档
    const Color hc = (hovered || active) ? kAccentHover : kAccent;
    roundRect(ui, hx, track.centerY() - hw * 0.5f, hw, hw, hw * 0.5f, hc);

    // 数值右对齐（沿用原版「%.0f%%」格式）
    ui.textRight(row.x + row.w - 18.0f * s, baseline, valueText, kTextSecondary);
}

void ShellModern::drawTag(UIRenderer &ui, float rightX, float centerY,
                          const char *text, float s) {
    ui.setFont(m_fontSmall);
    ui.setTextScale(s);
    const float tw   = ui.textWidth(text);
    const float padX = 10.0f * s;
    const float h    = 24.0f * s;
    const float w    = tw + padX * 2.0f;
    const float x    = rightX - w;

    roundRect(ui, x, centerY - h * 0.5f, w, h, h * 0.5f, kTagFill);
    ui.text(x + padX, centerY + static_cast<float>(m_fontSmall.pixelHeight()) * s * 0.36f,
            text, kTagText);
}

void ShellModern::drawPlaceholderRow(UIRenderer &ui, const Rect &row, const char *label,
                                     bool hovered, bool pressed, float s) {
    if (hovered) {
        roundRect(ui, row.x, row.y, row.w, row.h, 8.0f * s,
                  pressed ? kRowPress : kRowHover);
    }

    ui.setFont(m_fontText);
    ui.setTextScale(s);
    ui.text(row.x + 18.0f * s, baselineAt(row, m_fontText, s), label, kTextPrimary);

    drawTag(ui, row.x + row.w - 18.0f * s, row.centerY(), "即将开放", s);
}

void ShellModern::drawCornerText(UIRenderer &ui, int w, int h, const char *rightText, float s) {
    ui.setFont(m_fontSmall);
    ui.setTextScale(s);
    const float base = static_cast<float>(h) - 12.0f * s;

    // 左下角版本信息 —— 文案与原版逐字一致，禁止改动
    char ver[128];
    std::snprintf(ver, sizeof(ver), "%s   核心 %s", BT_VERSION_STRING, coreString());
    ui.text(12.0f * s, base, ver, kTextSecondary);

    if (rightText && rightText[0]) {
        ui.textRight(static_cast<float>(w) - 12.0f * s, base, rightText, kTextSecondary);
    }
}

void ShellModern::renderMainMenu(UIRenderer &ui, int w, int h) {
    const MenuLayout L  = menuLayout(w, h);
    const float      s  = uiScale(h);
    const float      cx = static_cast<float>(w) * 0.5f;

    // 标题：抗锯齿大字，无阴影、无斜标语（原版彩蛋随像素风一并移除，见 README）
    ui.setFont(m_fontTitle);
    ui.setTextScale(s);
    ui.textCentered(cx, L.titleBase, BT_PROJECT_TITLE, kTextPrimary);

    // 标题下的陶土橙短线：唯一的点缀，宽度克制
    roundRect(ui, cx - 28.0f * s, L.ruleY, 56.0f * s, 3.0f * s, 1.0f, kAccent);

    // 按钮 —— 名称、顺序、行为与原版完全一致
    static const char *kLabels[BTN_COUNT] = { "单人游戏", "设置", "退出游戏" };
    for (int i = 0; i < BTN_COUNT; ++i) {
        const bool hovered = (i == m_hoverButton);
        const bool pressed = (i == m_pressButton) && hovered;
        drawButton(ui, L.buttons[i], kLabels[i], i == BTN_PLAY, hovered, pressed, s);
    }

    drawCornerText(ui, w, h, "版权所有 © 2026 · 保留所有权利", s);
}

void ShellModern::renderSettings(UIRenderer &ui, int w, int h) {
    const SettingsLayout L = settingsLayout(w, h);
    const float         s = uiScale(h);

    // 页面标题（文案「设置」，禁止改名）
    ui.setFont(m_fontTitle);
    ui.setTextScale(s);
    ui.textCentered(static_cast<float>(w) * 0.5f, L.titleBase, "设置", kTextPrimary);

    // 卡片软阴影（一层，很淡）+ 白色圆角卡片
    roundRect(ui, L.panel.x, L.panel.y + 3.0f * s, L.panel.w, L.panel.h,
              14.0f * s, kShadow);
    roundRect(ui, L.panel.x, L.panel.y, L.panel.w, L.panel.h, 14.0f * s, kCard);

    // 行悬停底（滑块行与占位行共用同一套反馈）
    for (int i = 0; i < 2; ++i) {
        if (m_hoverSlider == i || m_activeSlider == i) {
            roundRect(ui, L.rows[i].x, L.rows[i].y, L.rows[i].w, L.rows[i].h,
                      8.0f * s, kRowHover);
        }
    }

    // 滑块行：亮度 / 音量（名称、范围、数值格式与原版一致）
    char buf[32];
    const float tB = (m_settings.brightness - kBrightLo) / (kBrightHi - kBrightLo);
    std::snprintf(buf, sizeof(buf), "%.0f%%",
                  static_cast<double>(m_settings.brightness * 100.0f));
    drawSliderRow(ui, L.rows[0], L.tracks[0], "亮度", buf, tB,
                  m_hoverSlider == 0, m_activeSlider == 0, s);

    std::snprintf(buf, sizeof(buf), "%.0f%%", static_cast<double>(m_settings.volume * 100.0f));
    drawSliderRow(ui, L.rows[1], L.tracks[1], "音量", buf, m_settings.volume,
                  m_hoverSlider == 1, m_activeSlider == 1, s);

    // 占位行：按键绑定 / 语言（新增入口，仅占位 —— 逻辑留给后续 agent）
    for (int i = 0; i < ROW_COUNT; ++i) {
        const bool hovered = (m_hoverRow == i);
        const bool pressed = (m_pressButton == kRowButton + i) && hovered;
        drawPlaceholderRow(ui, L.rows[2 + i],
                           i == ROW_KEYBIND ? "按键绑定" : "语言",
                           hovered, pressed, s);
    }

    // 行间分隔线
    const float dwh = std::max(1.0f, std::floor(s));
    for (int i = 0; i < kSettingsRows - 1; ++i) {
        ui.rect(L.panel.x + 28.0f * s, L.rows[i].y + L.rows[i].h,
                L.panel.w - 56.0f * s, dwh, kDivider);
    }

    // 完成按钮（主行动样式）
    const bool doneHover = L.done.has(static_cast<float>(m_mouseX),
                                      static_cast<float>(m_mouseY));
    const bool donePress = (m_pressButton == kDoneButton) && doneHover;
    drawButton(ui, L.done, "完成", true, doneHover, donePress, s);

    // 底部提示行：默认文案与原版一致；点击占位行后临时显示开发中提示
    const char *note = kNoteDefault;
    if (m_noteOverride == 1)      note = kNoteOverrides[0];
    else if (m_noteOverride == 2) note = kNoteOverrides[1];
    ui.setFont(m_fontSmall);
    ui.setTextScale(s);
    ui.textCentered(static_cast<float>(w) * 0.5f, L.noteBase, note, kTextSecondary);

    drawCornerText(ui, w, h, "Esc 返回", s);
}

} // namespace bt
