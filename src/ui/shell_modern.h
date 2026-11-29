// ============================================================================
//  shell_modern.h — 现代风格游戏外壳（主界面 / 设置）【UITest 原型】
//
//  与 src/ui/shell.h（Minecraft 风格）的关系：
//    - 公开接口逐一对应，主工程接入时只需「换 include + 换类型名」三行改动；
//    - 所有原有选项、文案、顺序、交互行为 100% 保留（约束清单见 UITest/README.md）；
//    - 视觉层完全重做：去泥土底纹 / 去石质斜面 / 去硬阴影 / 去点阵像素字 / 去黄色斜标语。
//
//  视觉语言（改样式前先读这段）：
//    - 奶油色纯色底 + 白色圆角卡片，禁止浮夸描边与斜面
//    - 字体走 Font::init(size, false) 抗锯齿通道（微软雅黑），禁用点阵模式
//    - 主行动色为陶土橙（#D97757，参考 Claude 官网），仅用于主按钮 / 滑块手柄 / 悬停文字
//    - 文字一律不带阴影，颜色收敛在「主黑 / 次级灰」两档
//
//  ⚠ 本文件重复定义了 bt::Rect 与 bt::ShellAction（与 shell.h 二进制布局一致），
//    两者不能被同一个翻译单元同时包含 —— 平替时必须删掉旧 include "../ui/shell.h"。
//
//  新增（占位，未实现逻辑）：
//    设置页新增「按键绑定」「语言」两个列表行入口，点击后仅在底部提示行
//    显示「功能开发中」占位文案。不做任何实际绑定 / 语言切换 —— 留给后续 agent。
// ============================================================================
#pragma once
#include "../core/audio.h"
#include "../core/config.h"
#include "../core/input.h"
#include "../render/font.h"
#include "../render/ui_renderer.h"

namespace bt {

// 屏幕矩形（像素，左上角原点）—— 与 shell.h 中同名结构保持一致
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

class ShellModern {
public:
    enum class Screen { MainMenu, Settings, Hidden };

    // —— 设置页占位行索引（按键绑定 / 语言），供测试与后续开发定位用 ——
    enum PlaceholderRow { ROW_KEYBIND = 0, ROW_LANGUAGE = 1, ROW_COUNT };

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

    // 画整个界面（含全屏底色）
    void render(UIRenderer &ui, int width, int height);

    const GameSettings &settings() const { return m_settings; }
    bool consumeSettingsChanged() {
        const bool c = m_settingsChanged;
        m_settingsChanged = false;
        return c;
    }

    // —— 字体访问（测试壳与后续扩展用；begin() 需要 Font&，故提供非 const 版本）——
    const Font &uiFont()  const { return m_fontText; }   // 兼容旧 Shell 接口
    Font &fontText()            { return m_fontText; }
    Font &fontTitle()           { return m_fontTitle; }
    Font &fontSmall()           { return m_fontSmall; }

    // 自测脚本定位控件用（屏幕像素坐标）
    static Rect menuButtonRect(int index, int width, int height);
    static Rect settingsSliderRect(int index, int width, int height);   // 滑块轨道
    static Rect settingsRowRect(int index, int width, int height);       // 0=按键绑定 1=语言

private:
    enum MenuButton { BTN_PLAY = 0, BTN_SETTINGS, BTN_QUIT, BTN_COUNT };
    static constexpr int kDoneButton = 100;          // 「完成」按钮的按压 id
    static constexpr int kRowButton  = 200;          // 占位行按压 id 基址：+0 按键绑定 +1 语言
    static constexpr int kSettingsRows = 4;          // 亮度 / 音量 / 按键绑定 / 语言

    // 以 720p 为基准等比缩放；控件尺寸跟随窗口高度（与原 Shell 相同的钳制范围）
    static float uiScale(int height);

    struct MenuLayout {
        float titleBase = 0.0f;
        float ruleY     = 0.0f;         // 标题下橙色短线的纵向位置
        Rect  buttons[BTN_COUNT];
    };
    struct SettingsLayout {
        float titleBase = 0.0f;
        Rect  panel = {};              // 白色圆角卡片
        Rect  rows[kSettingsRows];      // 0 亮度 / 1 音量 / 2 按键绑定 / 3 语言
        Rect  tracks[2];               // 滑块轨道（位于 rows[0] / rows[1] 内）
        Rect  done = {};
        float noteBase = 0.0f;         // 底部提示行基线
    };
    static MenuLayout     menuLayout(int width, int height);
    static SettingsLayout settingsLayout(int width, int height);

    // 返回是否发生改变（拖动语义与原 Shell 一致）
    bool runSlider(int index, const Rect &track, float &value, float lo, float hi,
                   bool hovered, bool pressed, bool held);

    // 绘制
    void drawButton(UIRenderer &ui, const Rect &r, const char *label, bool primary,
                    bool hovered, bool pressed, float s);
    void drawSliderRow(UIRenderer &ui, const Rect &row, const Rect &track, const char *label,
                       const char *valueText, float t, bool hovered, bool active, float s);
    void drawPlaceholderRow(UIRenderer &ui, const Rect &row, const char *label,
                            bool hovered, bool pressed, float s);
    void drawTag(UIRenderer &ui, float rightX, float centerY, const char *text, float s);
    void drawCornerText(UIRenderer &ui, int w, int h, const char *rightText, float s);

    void renderBackdrop(UIRenderer &ui, int w, int h);
    void renderMainMenu(UIRenderer &ui, int w, int h);
    void renderSettings(UIRenderer &ui, int w, int h);

    // 三档抗锯齿字体（微软雅黑）：标题 48px / 正文 22px / 脚注 16px。
    // 注意：抗锯齿通道（pixelated=false）与原 Shell 的 16px 点阵是两条完全不同的路。
    Font   m_fontTitle;                // 48px
    Font   m_fontText;                 // 22px
    Font   m_fontSmall;                // 16px
    Screen m_screen = Screen::MainMenu;
    Audio *m_audio  = nullptr;

    GameSettings m_settings;
    bool m_settingsChanged = false;

    int  m_mouseX = 0, m_mouseY = 0;
    int  m_activeSlider = -1;          // -1 无
    int  m_hoverButton  = -1;
    int  m_pressButton  = -1;
    int  m_hoverSlider  = -1;
    int  m_hoverRow     = -1;          // 设置页占位行：-1 无 / 0 按键绑定 / 1 语言
    int  m_noteOverride = 0;           // 底部提示文案：0 默认 / 1 按键绑定 / 2 语言
};

} // namespace bt
