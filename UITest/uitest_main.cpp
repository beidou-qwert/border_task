// ============================================================================
//  uitest_main.cpp — UITest 测试壳入口【独立可运行原型】
//
//  职责：只驱动 ShellModern（现代风格 UI），不含任何游戏逻辑。
//  行为对齐 src/core/main.cpp 的「菜单流程」，让 UI 原型能以与正式游戏
//  完全相同的调用序列被驱动与自测：
//    - 点击「单人游戏」-> hide() + 进入占位画面（按 Esc 返回菜单）
//    - 点击「退出游戏」-> 退出进程
//    - 设置实时生效：音量每帧同步；变更时 config::save 落盘
//    - --uitest：脚本化走「主界面 -> 设置」并导出两帧 BMP 截图后退出
//      （控件坐标直接向 ShellModern 索要，与正式游戏的 --uitest 同一套约定）
//
//  命令行：
//    --uitest            界面自测：主界面 -> 设置，各导出一帧后退出
//    --shots 0.3,1.0     指定导出时刻（秒）
//    --shotdir DIR       导出目录（默认 shots）
//
//  本文件复用的引擎模块（不修改）：window / gl_api / ui_renderer / font /
//  audio / config / log / version —— 编译清单见 build_uitest.sh。
// ============================================================================
#include <windows.h>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "../src/core/version.h"
#include "../src/core/log.h"
#include "../src/core/input.h"
#include "../src/core/config.h"
#include "../src/core/audio.h"
#include "../src/render/window.h"
#include "../src/render/ui_renderer.h"
#include "../src/render/font.h"
#include "../src/ui/shell_modern.h"

using namespace bt;

namespace {

// ---------------------------------------------------------------------------
//  自测驱动（字段与阶段划分和 src/core/main.cpp 保持一致，便于对照移植）
// ---------------------------------------------------------------------------
struct AutoTest {
    bool   enabled = false;
    double duration = 0.0;
    double elapsed = 0.0;

    std::vector<double> shotTimes;      // 需要导出帧缓冲的时刻（秒）
    std::string         shotDir;
    size_t              nextShot = 0;

    bool shotDue() const {
        return nextShot < shotTimes.size() && elapsed >= shotTimes[nextShot];
    }

    // 界面自测演到第几步：0 = 主界面，1 = 设置，2 = 结束
    int uiStage() const {
        if (elapsed < 0.7) return 0;
        if (elapsed < 1.4) return 1;
        return 2;
    }
};

// ---------------------------------------------------------------------------
//  进程 DPI 感知 —— 与 src/core/main.cpp 相同：不做这件事，高 DPI 显示器上
//  窗口位图会被系统整体放大发虚。必须在创建窗口之前调用。
// ---------------------------------------------------------------------------
void enableDpiAwareness() {
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    if (!u32) return;

    typedef BOOL (WINAPI *SetCtxFn)(void *);
    if (auto fn = reinterpret_cast<SetCtxFn>(
            reinterpret_cast<void *>(GetProcAddress(u32, "SetProcessDpiAwarenessContext")))) {
        if (fn(reinterpret_cast<void *>(static_cast<intptr_t>(-4)))) return;
    }
    typedef BOOL (WINAPI *SetAwareFn)(void);
    if (auto fn = reinterpret_cast<SetAwareFn>(
            reinterpret_cast<void *>(GetProcAddress(u32, "SetProcessDPIAware")))) {
        fn();
    }
}

// ---------------------------------------------------------------------------
//  帧缓冲导出 —— 复制自 src/core/main.cpp（保持 BMP 输出格式与正式游戏一致，
//  截图回归才有可比性）。改动时两处必须同步。
// ---------------------------------------------------------------------------
bool saveFramebufferBMP(const char *path, int width, int height) {
    if (width <= 0 || height <= 0) return false;

    const int rowRaw     = width * 3;
    const int rowPadded  = (rowRaw + 3) & ~3;
    const int imageBytes = rowPadded * height;
    const int fileBytes  = 14 + 40 + imageBytes;

    std::vector<unsigned char> pixels(static_cast<size_t>(rowRaw) * height);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());

    FILE *fp = std::fopen(path, "wb");
    if (!fp) return false;

    unsigned char header[54] = {};
    header[0] = 'B'; header[1] = 'M';
    auto put32 = [&](int off, unsigned v) {
        header[off + 0] = static_cast<unsigned char>(v & 0xFF);
        header[off + 1] = static_cast<unsigned char>((v >> 8) & 0xFF);
        header[off + 2] = static_cast<unsigned char>((v >> 16) & 0xFF);
        header[off + 3] = static_cast<unsigned char>((v >> 24) & 0xFF);
    };
    put32(2,  static_cast<unsigned>(fileBytes));
    put32(10, 54);
    put32(14, 40);
    put32(18, static_cast<unsigned>(width));
    put32(22, static_cast<unsigned>(height));
    header[26] = 1;
    header[28] = 24;
    put32(34, static_cast<unsigned>(imageBytes));

    std::fwrite(header, 1, 54, fp);

    std::vector<unsigned char> row(static_cast<size_t>(rowPadded), 0);
    for (int y = 0; y < height; ++y) {
        const unsigned char *src = pixels.data() + static_cast<size_t>(y) * rowRaw;
        for (int x = 0; x < width; ++x) {           // RGB -> BGR
            row[x * 3 + 0] = src[x * 3 + 2];
            row[x * 3 + 1] = src[x * 3 + 1];
            row[x * 3 + 2] = src[x * 3 + 0];
        }
        std::fwrite(row.data(), 1, static_cast<size_t>(rowPadded), fp);
    }
    std::fclose(fp);
    return true;
}

enum class AppScreen { Menu, Playing };

// 测试壳占位画面用色 —— 与 shell_modern.cpp 的 kBg / kTextPrimary / kTextSecondary
// 数值相同（此处复制一份，避免向 UI 层泄漏颜色常量；两处需人工保持同步）
const Color kShellBg    (0.957f, 0.949f, 0.929f);
const Color kShellInk   (0.122f, 0.118f, 0.114f);
const Color kShellMuted (0.431f, 0.416f, 0.369f);

} // namespace

// ---------------------------------------------------------------------------
//  入口
// ---------------------------------------------------------------------------
int main(int argc, char **argv) {
    enableDpiAwareness();

    AutoTest autoTest;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--uitest") == 0) {
            autoTest.enabled  = true;
            autoTest.duration = 1.6;
        } else if (std::strcmp(argv[i], "--shots") == 0 && i + 1 < argc) {
            std::string csv = argv[++i];
            size_t begin = 0;
            while (begin <= csv.size()) {
                const size_t comma = csv.find(',', begin);
                const std::string tok = csv.substr(begin, (comma == std::string::npos)
                                                          ? std::string::npos : comma - begin);
                if (!tok.empty()) autoTest.shotTimes.push_back(std::atof(tok.c_str()));
                if (comma == std::string::npos) break;
                begin = comma + 1;
            }
        } else if (std::strcmp(argv[i], "--shotdir") == 0 && i + 1 < argc) {
            autoTest.shotDir = argv[++i];
        }
    }

    BT_INFO("============================================================");
    BT_INFO("  UITest shell: modern UI prototype (no game logic)");
    BT_INFO("  project   : %s  version %s (core %s)",
            BT_PROJECT_TITLE, BT_VERSION_STRING, BT_CORE_STRING);
    BT_INFO("  build     : %s %s", __DATE__, __TIME__);
    BT_INFO("  compiler  : g++ %d.%d.%d", __GNUC__, __GNUC_MINOR__, __GNUC_PATCHLEVEL__);
    BT_INFO("============================================================");
    if (autoTest.enabled) {
        BT_INFO("UITEST mode: main menu -> settings");
        if (autoTest.shotTimes.empty()) {
            autoTest.shotTimes.push_back(0.3);
            autoTest.shotTimes.push_back(1.0);
        }
        if (autoTest.shotDir.empty()) autoTest.shotDir = "shots";
        CreateDirectoryA(autoTest.shotDir.c_str(), nullptr);
        BT_INFO("frame dump dir: %s", autoTest.shotDir.c_str());
    }

    Input input;

    WindowDesc wd;
    wd.width  = 1280;
    wd.height = 720;
    wd.title  = L"BORDER TASK UITest";

    Window window;
    if (!window.create(wd, &input)) {
        BT_ERR("window init failed - aborting");
        return 1;
    }

    UIRenderer ui;
    if (!ui.init()) {
        BT_ERR("ui renderer init failed - aborting");
        window.destroy();
        return 1;
    }

    Audio audio;
    audio.init();     // 无输出设备时只警告，不阻断

    GameSettings settings;
    config::load(settings);
    audio.setVolume(settings.volume);

    ShellModern shell;
    if (!shell.init(settings, &audio)) {
        BT_ERR("modern shell init failed - aborting");
        ui.shutdown();
        window.destroy();
        return 1;
    }

    AppScreen screen = AppScreen::Menu;
    window.setCursorCaptured(false);
    BT_INFO("modern menu ready.");

    auto prev = std::chrono::steady_clock::now();
    double fpsTimer  = 0.0;
    int    fpsFrames = 0;
    bool   running   = true;

    while (running && window.pump()) {
        if (window.minimized()) {
            Sleep(10);
            prev = std::chrono::steady_clock::now();
            continue;
        }

        const auto now = std::chrono::steady_clock::now();
        double frame = std::chrono::duration<double>(now - prev).count();
        prev = now;
        if (frame > 0.25) frame = 0.25;

        const int w = window.width();
        const int h = window.height();

        // ---------------- 鼠标位置 ----------------
        int mouseX = window.mouseX();
        int mouseY = window.mouseY();
        if (autoTest.enabled && w > 0 && h > 0) {
            // 界面自测：把指针停到控件中心，让截图里能看到悬停反馈。
            // 控件位置直接问 ShellModern 要，与正式游戏 --uitest 同一套约定。
            const Rect target = (autoTest.uiStage() == 0)
                                    ? ShellModern::menuButtonRect(0, w, h)
                                    : ShellModern::settingsSliderRect(0, w, h);
            mouseX = static_cast<int>(target.centerX());
            mouseY = static_cast<int>(target.centerY());
        }

        // ---------------- 应用状态 ----------------
        if (screen == AppScreen::Menu) {
            if (autoTest.enabled) {
                autoTest.elapsed += frame;
                if (autoTest.uiStage() == 1) shell.openSettings();
                if (autoTest.elapsed >= autoTest.duration) {
                    BT_INFO("UITEST finished");
                    break;
                }
            } else if (input.keyPressed(Key::Escape)) {
                shell.escape();     // 主界面按 Esc 不退出，与正式游戏一致
            }

            const ShellAction action = shell.update(input, mouseX, mouseY, w, h);
            input.endFrame();

            if (action == ShellAction::StartSinglePlayer) {
                shell.hide();
                screen = AppScreen::Playing;
                BT_INFO("single player requested (test shell: placeholder screen)");
            } else if (action == ShellAction::Quit) {
                BT_INFO("quit requested from main menu");
                running = false;
                break;
            }
        } else {
            // 测试壳无游戏逻辑：占位画面，Esc 返回主菜单（对齐正式游戏的退出路径）
            if (input.keyPressed(Key::Escape)) {
                shell.openMainMenu();
                screen = AppScreen::Menu;
                BT_INFO("back to main menu");
            }
            input.endFrame();
        }

        // ---------------- 设置生效 ----------------
        // 亮度作用于 3D 画面，测试壳没有 3D，这里只同步音量与持久化
        audio.setVolume(shell.settings().volume);
        if (shell.consumeSettingsChanged()) config::save(shell.settings());

        // ---------------- 渲染 ----------------
        if (w > 0 && h > 0) {
            glClearColor(0.957f, 0.949f, 0.929f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);

            if (shell.visible()) {
                shell.render(ui, w, h);
            } else {
                // 占位「游戏中」画面：证明 StartSinglePlayer 动作链路真实可用
                ui.begin(w, h, shell.fontText());
                ui.rect(0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h), kShellBg);
                ui.setTextScale(1.0f);
                ui.textCentered(static_cast<float>(w) * 0.5f,
                                static_cast<float>(h) * 0.5f - 12.0f,
                                "已进入游戏（UITest 测试壳，无游戏逻辑）", kShellInk);
                ui.textCentered(static_cast<float>(w) * 0.5f,
                                static_cast<float>(h) * 0.5f + 22.0f,
                                "按 Esc 返回主菜单", kShellMuted);
                ui.end();
            }

            // 帧缓冲导出必须在 SwapBuffers 之前 —— 此时后缓冲内容才确定有效
            if (autoTest.enabled && autoTest.shotDue() && !autoTest.shotDir.empty()) {
                char path[512];
                std::snprintf(path, sizeof(path), "%s/frame_%02zu.bmp",
                              autoTest.shotDir.c_str(), autoTest.nextShot);
                const bool ok = saveFramebufferBMP(path, w, h);
                BT_INFO("[shot] %s (%dx%d) %s", path, w, h, ok ? "ok" : "FAILED");
                ++autoTest.nextShot;
            }

            window.swapBuffers();
        }

        // ---------------- 统计 ----------------
        ++fpsFrames;
        fpsTimer += frame;
        if (fpsTimer >= 1.0) {
            const UIStats &us = ui.stats();
            BT_INFO("fps=%4.1f  ui_quads=%4d  screen=%s",
                    fpsFrames / fpsTimer, us.quads,
                    screen == AppScreen::Playing ? "playing" : "menu");
            fpsFrames = 0;
            fpsTimer  = 0.0;
        }
    }

    BT_INFO("shutting down...");
    shell.shutdown();
    ui.shutdown();
    audio.shutdown();
    window.destroy();
    BT_INFO("bye. exit=0");
    return 0;
}
