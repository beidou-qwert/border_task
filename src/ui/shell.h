// ============================================================================
//  shell.h — 游戏外壳（全屏主界面 / 设置）
//
//  这一层只负责「界面 + 交互」，不碰游戏逻辑：
//    主界面：泥土底纹铺满整屏 + 像素标题 + 单人游戏 / 设置 / 退出游戏
//    设置  ：亮度、音量两个滑块 + 完成
//  上层（main）根据返回的 ShellAction 决定是否开一局、是否退出。
//
//  视觉走 Minecraft 风格：
//    - 底纹全屏平铺并整体压暗，不留「浮窗面板」
//    - 控件是石质凹槽 + 高光/暗边斜面，文字一律带 1 格偏移的硬阴影
//    - 文字用 16px 点阵字体按整数倍放大，放大后是硬边像素字
//
//  坐标：像素，左上角原点，与鼠标客户区坐标一致。
//  布局统一由 menuLayout()/settingsLayout() 推导 —— 交互与绘制共用同一份几何，
//  不会出现「看着在那儿、点不到」的偏差。
// ============================================================================
#pragma once
#include "../core/audio.h"
#include "../core/config.h"
#include "../core/input.h"
#include "../render/font.h"
#include "../render/ui_renderer.h"
#include "../render/uigfx.h"

namespace bt {

// 屏幕矩形（像素，左上角原点）
struct Rect {
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    bool has(float px, float py) const {
        return px >= x && px <= x + w && py >= y && py <= y + h;
    }
    float centerX() const { return x + w * 0.5f; }
    float centerY() const { return y + h * 0.5f; }
};

enum class ShellAction {
    None,
    StartSinglePlayer,
    Quit,
};

class Shell {
public:
    enum class Screen { MainMenu, Settings, Hidden };

    bool init(const GameSettings &s, Audio *audio);
    void shutdown();

    Screen screen() const { return m_screen; }
    bool   visible() const { return m_screen != Screen::Hidden; }

    void openMainMenu();
    void openSettings();
    void hide();

    // Esc：设置页 -> 主菜单并返回 true；主菜单 -> false（交给上层处理）
    bool escape();

    // 每帧调用一次；返回本帧要执行的动作
    ShellAction update(const Input &in, int mouseX, int mouseY, int width, int height);

    // 画整个界面（含全屏底纹）
    void render(UIRenderer &ui, int width, int height);

    const GameSettings &settings() const { return m_settings; }
    bool consumeSettingsChanged() {
        const bool c = m_settingsChanged;
        m_settingsChanged = false;
        return c;
    }

    const Font &uiFont() const { return m_fontUi; }

    // 自测脚本定位控件用（屏幕像素坐标）
    static Rect menuButtonRect(int index, int width, int height);
    static Rect settingsSliderRect(int index, int width, int height);

private:
    enum MenuButton { BTN_PLAY = 0, BTN_SETTINGS, BTN_QUIT, BTN_COUNT };
    static constexpr int kDoneButton = 100;

    // 以 720p 为基准等比缩放；控件尺寸跟随窗口高度
    static float uiScale(int height);
    static int   labelScale(int height);   // 普通文字放大倍数（整数）
    static int   titleScale(int height);   // 标题放大倍数（整数）

    struct MenuLayout {
        float titleBase = 0.0f;
        Rect  buttons[BTN_COUNT];
    };
    struct SettingsLayout {
        float titleBase = 0.0f;
        Rect  sliders[2];
        Rect  done;
        float noteBase = 0.0f;
    };
    static MenuLayout     menuLayout(int width, int height);
    static SettingsLayout settingsLayout(int width, int height);

    // 返回是否发生改变
    bool runSlider(int index, const Rect &track, float &value, float lo, float hi,
                   bool hovered, bool pressed, bool held);

    void drawButton(UIRenderer &ui, const Rect &r, const char *label,
                    bool hovered, bool pressed, bool enabled);
    void drawSlider(UIRenderer &ui, const Rect &track, const char *label,
                    const char *valueText, float t, bool hovered, bool active);
    void drawCornerText(UIRenderer &ui, int w, int h, const char *rightText);

    void renderBackdrop(UIRenderer &ui, int w, int h);
    void renderMainMenu(UIRenderer &ui, int w, int h);
    void renderSettings(UIRenderer &ui, int w, int h);

    UIGfx  m_gfx;
    Font   m_fontUi;                 // 16px 点阵字体，按整数倍放大使用
    Screen m_screen = Screen::MainMenu;
    Audio *m_audio  = nullptr;

    GameSettings m_settings;
    bool m_settingsChanged = false;

    int  m_mouseX = 0, m_mouseY = 0;
    int  m_activeSlider = -1;          // -1 无
    int  m_hoverButton  = -1;
    int  m_pressButton  = -1;
    int  m_hoverSlider  = -1;
    int  m_splashIndex  = 0;
};

} // namespace bt
