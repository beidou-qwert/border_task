// ============================================================================
//  main.cpp — 程序入口与主循环
//
//  主循环结构：固定步长逻辑更新（1/60 s）+ 可变步长渲染。
//  这是后续接入物理（Bullet 确定性模式）与联机（房主权威 + 客户端预测）
//  的必要前提：确定性模拟必须跑在固定步长上。
//
//  应用状态：
//    Menu     —— 主界面 / 设置界面（鼠标自由，场景冻结当背景）
//    Playing  —— 第一人称游玩（鼠标锁定）
//
//  命令行：
//    --autotest <秒>        脚本化玩一局：自动前进/转向/跳跃，每秒打印状态
//    --shots 1,4,7          在指定时刻导出帧缓冲
//    --shotdir DIR          导出目录（默认 shots）
//    --uitest               界面自测：主界面 → 设置，各导出一帧后退出
//    --log-file PATH        日志同时写入文件（Windows 子系统下没有控制台时用）
//    --uncapped             关闭垂直同步与 60 帧调度，仅用于性能测量
// ============================================================================
#include <windows.h>
#include <mmsystem.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>

#include "../core/version.h"
#include "../core/log.h"
#include "../core/input.h"
#include "../core/config.h"
#include "../core/audio.h"
#include "../core/frame_pacer.h"
#include "../render/window.h"
#include "../render/renderer.h"
#include "../render/ui_renderer.h"
#include "../render/font.h"
#include "../game/game.h"
#include "../ui/shell_modern.h"

using namespace bt;

namespace {

const double kFixedDt   = 1.0 / 60.0;   // 逻辑步长
const double kMaxFrame  = 0.25;         // 单帧最大补偿时长，防「死亡螺旋」
const int    kMaxSubSteps = 8;

const double kTargetFps   = 60.0;       // 稳定帧率目标
const double kSlowFrameMs = 17.5;       // 超过这个值视为「掉出 60 帧」

// ---------------------------------------------------------------------------
//  帧时间窗口：滚动保存最近 600 帧，用来报告 avg / p99 / max。
//  只看平均 fps 会掩盖卡顿，p99 与 max 才能说明「稳不稳」。
// ---------------------------------------------------------------------------
struct FrameWindow {
    static const int kCapacity = 600;

    double ms[kCapacity] = {};
    int    pos   = 0;
    int    count = 0;
    int    over  = 0;

    void add(double seconds) {
        const double v = seconds * 1000.0;
        ms[pos] = v;
        pos = (pos + 1) % kCapacity;
        if (count < kCapacity) ++count;
        if (v > kSlowFrameMs) ++over;
    }

    double average() const {
        if (count == 0) return 0.0;
        double sum = 0.0;
        for (int i = 0; i < count; ++i) sum += ms[i];
        return sum / static_cast<double>(count);
    }

    double percentile(double p) const {
        if (count == 0) return 0.0;
        std::array<double, kCapacity> tmp{};
        for (int i = 0; i < count; ++i) tmp[static_cast<size_t>(i)] = ms[i];
        std::sort(tmp.begin(), tmp.begin() + count);
        int idx = static_cast<int>(p * (count - 1) + 0.5);
        if (idx < 0) idx = 0;
        if (idx >= count) idx = count - 1;
        return tmp[static_cast<size_t>(idx)];
    }

    double maximum() const {
        double m = 0.0;
        for (int i = 0; i < count; ++i) m = (ms[i] > m) ? ms[i] : m;
        return m;
    }

    void resetOver() { over = 0; }
};

// ---------------------------------------------------------------------------
//  自测驱动
// ---------------------------------------------------------------------------
struct AutoTest {
    bool   enabled  = false;
    bool   uiMode   = false;      // true = 驱动界面；false = 驱动游戏
    double duration = 0.0;
    double elapsed  = 0.0;
    int    lastSec  = -1;

    std::vector<double> shotTimes;      // 需要导出帧缓冲的时刻（秒）
    std::string         shotDir;
    size_t              nextShot = 0;

    bool shotDue() const {
        return nextShot < shotTimes.size() && elapsed >= shotTimes[nextShot];
    }

    void drive(Input &in) {
        in.onKeyDown(Key::W);            // 持续前进
        in.onMouseDelta(1, 0);        // 缓慢右转，验证视角解算

        const double phase = std::fmod(elapsed, 3.0);
        if (phase < 0.12) in.onKeyDown(Key::Space);
        else              in.onKeyUp(Key::Space);
    }

    // 界面自测演到第几步：0 = 主界面，1 = 设置，2 = 结束
    int uiStage() const {
        if (elapsed < 0.7) return 0;
        if (elapsed < 1.4) return 1;
        return 2;
    }
};

// ---------------------------------------------------------------------------
//  进程 DPI 感知
//  不做这件事时，高 DPI 显示器上 Windows 会把窗口位图整体放大，
//  画面明显发虚、鼠标采样也被缩放。必须在创建窗口之前调用。
// ---------------------------------------------------------------------------
void enableDpiAwareness() {
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    if (!u32) return;

    // Windows 10 1703+：Per-Monitor V2（DPI_AWARENESS_CONTEXT = -4）
    typedef BOOL (WINAPI *SetCtxFn)(void *);
    if (auto fn = reinterpret_cast<SetCtxFn>(
            reinterpret_cast<void *>(GetProcAddress(u32, "SetProcessDpiAwarenessContext")))) {
        if (fn(reinterpret_cast<void *>(static_cast<intptr_t>(-4)))) return;
    }

    // 回退：Vista+ 的系统级 DPI 感知
    typedef BOOL (WINAPI *SetAwareFn)(void);
    if (auto fn = reinterpret_cast<SetAwareFn>(
            reinterpret_cast<void *>(GetProcAddress(u32, "SetProcessDPIAware")))) {
        fn();
    }
}

// ---------------------------------------------------------------------------
//  控制台输出兼容
//  主程序已改为 Windows 子系统（双击不再弹黑窗）。从 cmd / PowerShell 启动时，
//  若 stdout 不是重定向的管道/文件，就附着到父进程控制台，日志仍能看到；
//  双击启动时 AttachConsole 失败，日志只走可选文件，不创建任何新窗口。
// ---------------------------------------------------------------------------
void attachParentConsole() {
    const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    const DWORD type = (out && out != INVALID_HANDLE_VALUE)
                           ? GetFileType(out)
                           : FILE_TYPE_UNKNOWN;
    if (type == FILE_TYPE_PIPE || type == FILE_TYPE_DISK) return;   // 已被重定向

    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        std::freopen("CONOUT$", "w", stdout);
        std::freopen("CONOUT$", "w", stderr);
    }
}

void printBanner() {
    char v[32];
    formatVersion(v, sizeof(v));
    BT_INFO("============================================================");
    BT_INFO("  %s", BT_PROJECT_TITLE);
    BT_INFO("  version   : %s   (core version: %s)", v, coreString());
    BT_INFO("  core id   : 0x%08X   <-- 联机兼容判定唯一依据", currentCoreId());
    BT_INFO("  build     : %s %s", __DATE__, __TIME__);
    BT_INFO("  compiler  : g++ %d.%d.%d", __GNUC__, __GNUC_MINOR__, __GNUC_PATCHLEVEL__);
    BT_INFO("============================================================");
}

// ---------------------------------------------------------------------------
//  帧缓冲导出（引擎内置截图）
//  直接 glReadPixels 读回 GPU 前缓冲，不依赖窗口可见性/桌面合成，
//  因此能被 CI、回归测试、批处理稳定复用。
//  输出 BMP（24 位，不压缩）：glReadPixels 自下而上返回，BMP 也自下而上存储，
//  两者行序天然一致，无需翻转。
// ---------------------------------------------------------------------------
bool saveFramebufferBMP(const char *path, int width, int height) {
    if (width <= 0 || height <= 0) return false;

    const int rowRaw     = width * 3;
    const int rowPadded  = (rowRaw + 3) & ~3;      // BMP 行按 4 字节对齐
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
    put32(10, 54);                                  // 像素数据偏移
    put32(14, 40);                                  // BITMAPINFOHEADER 大小
    put32(18, static_cast<unsigned>(width));
    put32(22, static_cast<unsigned>(height));
    header[26] = 1;                                 // planes
    header[28] = 24;                                // bpp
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

} // namespace

// ---------------------------------------------------------------------------
//  入口
// ---------------------------------------------------------------------------
int main(int argc, char **argv) {
    enableDpiAwareness();
    attachParentConsole();

    AutoTest autoTest;
    std::string logFilePath;
    bool uncapped = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--autotest") == 0 && i + 1 < argc) {
            autoTest.enabled  = true;
            autoTest.duration = std::atof(argv[++i]);
        } else if (std::strcmp(argv[i], "--uitest") == 0) {
            autoTest.enabled  = true;
            autoTest.uiMode   = true;
            autoTest.duration = 1.6;
        } else if (std::strcmp(argv[i], "--shots") == 0 && i + 1 < argc) {
            // 逗号分隔的时刻列表，例如 --shots 1,4,7,10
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
        } else if (std::strcmp(argv[i], "--log-file") == 0 && i + 1 < argc) {
            logFilePath = argv[++i];
        } else if (std::strcmp(argv[i], "--uncapped") == 0) {
            uncapped = true;
        }
    }

    // 日志落盘：Windows 子系统下双击启动没有控制台，文件是唯一可回收的现场
    FILE *logFile = nullptr;
    if (!logFilePath.empty()) {
        logFile = std::fopen(logFilePath.c_str(), "wb");
        if (logFile) logSetFile(logFile);
    }

    printBanner();
    if (autoTest.enabled) {
        if (autoTest.uiMode) {
            BT_INFO("UITEST mode: main menu -> settings");
            autoTest.duration = 1.6;
            if (autoTest.shotTimes.empty()) {
                autoTest.shotTimes.push_back(0.3);
                autoTest.shotTimes.push_back(1.0);
            }
        } else {
            BT_INFO("AUTOTEST mode: %.1f seconds of scripted input", autoTest.duration);
        }
        if (!autoTest.shotTimes.empty() && autoTest.shotDir.empty()) {
            autoTest.shotDir = "shots";
        }
        if (!autoTest.shotDir.empty()) {
            CreateDirectoryA(autoTest.shotDir.c_str(), nullptr);
            BT_INFO("frame dump dir: %s", autoTest.shotDir.c_str());
        }
    }

    Input input;

    WindowDesc wd;
    wd.width  = 1280;
    wd.height = 720;
    wd.title  = BT_PROJECT_TITLEW;

    Window window;
    if (!window.create(wd, &input)) {
        BT_ERR("window init failed - aborting");
        return 1;
    }

    if (uncapped) {
        window.setVsync(false);
        BT_INFO("uncapped mode: vsync off, frame pacing off (measurement only)");
    } else {
        // 垂直同步只有在「刷新率是 60 的整数倍」时才能稳定落在 60：
        // 60 / 120 / 240Hz 没问题；75 / 144 / 165Hz 会出现 3:2、2.4:1 的节拍抖动。
        // 这类屏幕关掉 vsync，交给帧调度钉 60，宁可容忍轻微撕裂也不让帧间隔乱跳。
        const int hz = window.refreshHz();
        const bool vsyncFriendly = (hz >= 58 && hz <= 62) || (hz >= 120 && hz % 60 == 0);
        if (!vsyncFriendly && window.vsync()) {
            window.setVsync(false);
            BT_INFO("refresh %d Hz is not a multiple of 60 - vsync off, frame pacing keeps 60 stable", hz);
        }
    }

    Renderer renderer;
    if (!renderer.init()) {
        BT_ERR("renderer init failed - aborting");
        window.destroy();
        return 1;
    }

    UIRenderer ui;
    if (!ui.init()) {
        BT_WARN("ui renderer init failed - menus will not be shown");
    }

    Audio audio;
    audio.init();

    GameSettings settings;
    config::load(settings);
    renderer.setBrightness(settings.brightness);
    audio.setVolume(settings.volume);

    ShellModern shell;
    if (!shell.init(settings, &audio)) {
        BT_ERR("shell init failed - aborting");
        ui.shutdown();
        renderer.shutdown();
        window.destroy();
        return 1;
    }

    Game game;
    if (!game.init()) {
        BT_ERR("game init failed - aborting");
        shell.shutdown();
        ui.shutdown();
        renderer.shutdown();
        window.destroy();
        return 1;
    }

    // 应用状态：自测「玩一局」时直接进游戏，其余情况先停在主界面
    AppScreen screen = (autoTest.enabled && !autoTest.uiMode) ? AppScreen::Playing
                                                             : AppScreen::Menu;
    if (screen == AppScreen::Playing) {
        shell.hide();
    } else {
        window.setCursorCaptured(false);
        BT_INFO("main menu ready. Click to start.");
    }
    if (!autoTest.enabled) {
        BT_INFO("controls: WASD move | SHIFT sprint | SPACE jump | R reset | ESC release/quit");
    }

    auto prev = std::chrono::steady_clock::now();
    double accumulator = 0.0;
    double fpsTimer    = 0.0;
    int    fpsFrames   = 0;
    long long totalSteps = 0;
    bool   running = true;

    // 60 帧调度：Sleep 粒度 1ms + 末端自旋；--uncapped 时仅测性能、不等待
    FramePacer pacer;
    pacer.init(kTargetFps);
    timeBeginPeriod(1);
    FrameWindow frameStats;
    BT_INFO("frame pacing: target %.0f fps (vsync=%s, refresh=%d Hz)",
            pacer.targetHz(), window.vsync() ? "on" : "off", window.refreshHz());

    // 从循环真正开始时重新计时，避免把初始化耗时算进第一帧
    prev = std::chrono::steady_clock::now();

    while (running && window.pump()) {
        if (window.minimized()) {
            Sleep(10);
            prev = std::chrono::steady_clock::now();
            continue;
        }

        pacer.markStart();
        const auto now = std::chrono::steady_clock::now();
        double frame = std::chrono::duration<double>(now - prev).count();
        prev = now;
        if (frame > kMaxFrame) frame = kMaxFrame;
        frameStats.add(frame);

        const int w = window.width();
        const int h = window.height();

        // ---------------- 鼠标位置 ----------------
        int mouseX = window.mouseX();
        int mouseY = window.mouseY();
        if (autoTest.enabled && autoTest.uiMode && w > 0 && h > 0) {
            // 界面自测：把指针停到控件中心，让截图里能看到悬停反馈。
            // 控件位置直接问 ShellModern 要，别再抄一份常量 —— 抄了迟早对不上。
            const Rect target = (autoTest.uiStage() == 0)
                                    ? ShellModern::menuButtonRect(0, w, h)
                                    : ShellModern::settingsSliderRect(0, w, h);
            mouseX = static_cast<int>(target.centerX());
            mouseY = static_cast<int>(target.centerY());
        }

        // ---------------- 应用状态 ----------------
        if (screen == AppScreen::Menu) {
            if (autoTest.enabled && autoTest.uiMode) {
                autoTest.elapsed += frame;
                if (autoTest.uiStage() == 1) shell.openSettings();
                if (autoTest.elapsed >= autoTest.duration) {
                    BT_INFO("UITEST finished");
                    break;
                }
            } else if (input.keyPressed(Key::Escape)) {
                shell.escape();     // 主界面按 Esc 不退出，避免误触
            }

            const ShellAction action = shell.update(input, mouseX, mouseY, w, h);
            input.endFrame();

            if (action == ShellAction::StartSinglePlayer) {
                shell.hide();
                screen = AppScreen::Playing;
                window.setCursorCaptured(true);
                BT_INFO("single player started. mouse captured.");
            } else if (action == ShellAction::Quit) {
                BT_INFO("quit requested from main menu");
                running = false;
                break;
            }
            accumulator = 0.0;
        } else {
            // ---------------- 游戏中交互 ----------------
            if (input.keyPressed(Key::R)) {
                game.resetPlayer();
            }

            if (!autoTest.enabled) {
                if (input.keyPressed(Key::Escape)) {
                    if (window.cursorCaptured()) {
                        window.setCursorCaptured(false);
                        BT_INFO("mouse released");
                    } else {
                        window.setCursorCaptured(false);
                        shell.openMainMenu();
                        screen = AppScreen::Menu;
                        BT_INFO("back to main menu");
                        input.endFrame();
                        accumulator = 0.0;
                        continue;
                    }
                }
                if (!window.cursorCaptured() && input.mousePressed(MOUSE_LEFT)) {
                    window.setCursorCaptured(true);
                    input.endFrame();
                }
            } else {
                autoTest.drive(input);
                autoTest.elapsed += frame;
            }

            // ---------------- 固定步长逻辑 ----------------
            accumulator += frame;
            int steps = 0;
            while (accumulator >= kFixedDt && steps < kMaxSubSteps) {
                game.update(static_cast<float>(kFixedDt), input);
                accumulator -= kFixedDt;
                ++steps;
                ++totalSteps;
                input.endFrame();     // 一次性状态每步清零；按键持续状态保留
            }
            if (steps >= kMaxSubSteps) accumulator = 0.0;   // 丢弃积压，防止雪崩
            if (steps == 0) input.endFrame();
        }

        // ---------------- 设置生效 ----------------
        const GameSettings &st = shell.settings();
        renderer.setBrightness(st.brightness);
        audio.setVolume(st.volume);
        if (shell.consumeSettingsChanged()) config::save(st);

        // ---------------- 渲染 ----------------
        if (w > 0 && h > 0) {
            const float aspect = static_cast<float>(w) / static_cast<float>(h);

            renderer.beginFrame(w, h, Vec3(0.045f, 0.052f, 0.070f));
            // 主界面底下压着全屏泥土，场景画了也看不见 —— 直接省掉这一帧的几何提交
            if (screen == AppScreen::Playing) {
                renderer.setCamera(game.camera().viewProjection(aspect));
                game.render(renderer);
            }
            renderer.endFrame();

            shell.render(ui, w, h);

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
            const RenderStats &rs = renderer.stats();
            const UIStats &us = ui.stats();
            BT_INFO("fps=%4.1f  frame_ms avg=%5.2f p99=%5.2f max=%5.2f over17=%d  draws=%d  tris=%6d  ui_quads=%4d ui_draws=%d  steps=%lld  screen=%s",
                    fpsFrames / fpsTimer,
                    frameStats.average(), frameStats.percentile(0.99), frameStats.maximum(),
                    frameStats.over,
                    rs.drawCalls, rs.triangles, us.quads, us.drawCalls,
                    totalSteps, screen == AppScreen::Playing ? "playing" : "menu");
            fpsFrames = 0;
            fpsTimer  = 0.0;
            frameStats.resetOver();
        }

        // ---------------- 自测回报 ----------------
        if (autoTest.enabled && !autoTest.uiMode) {
            const int sec = static_cast<int>(autoTest.elapsed);
            if (sec != autoTest.lastSec) {
                autoTest.lastSec = sec;
                const GameStats s = game.stats();
                BT_INFO("t=%02ds player=(%7.2f,%5.2f,%7.2f) spd=%4.2f grounded=%d yaw=%5.1fdeg | enemies=%d chase=%d nearest=%.2fm",
                        sec,
                        s.playerFeet.x, s.playerFeet.y, s.playerFeet.z,
                        s.playerSpeed, s.playerGrounded ? 1 : 0,
                        game.camera().yaw * 180.0 / 3.14159265,
                        s.enemyCount, s.enemiesChasing, s.nearestEnemyDist);

                for (const Enemy &e : game.enemies()) {
                    const Vec3 p = e.feetPosition();
                    BT_INFO("        enemy#%d  pos=(%7.2f,%5.2f,%7.2f)  state=%-6s dist=%.2fm",
                            e.id(), p.x, p.y, p.z, enemyStateName(e.state()),
                            e.distanceTo(game.player().feetPosition()));
                }
            }
            if (autoTest.elapsed >= autoTest.duration) {
                BT_INFO("AUTOTEST finished (%.1fs, %lld logic steps)", autoTest.elapsed, totalSteps);
                break;
            }
        }

        // ---------------- 60 帧调度 ----------------
        // 放在帧末：若垂直同步已经等满一帧，这里 remain <= 0，不会二次等待。
        if (!uncapped) pacer.waitUntilNext();
    }

    timeEndPeriod(1);

    BT_INFO("shutting down...");
    window.setCursorCaptured(false);
    shell.shutdown();
    ui.shutdown();
    audio.shutdown();
    game.shutdown();          // 释放模型显存 —— 必须在 GL 上下文销毁前
    renderer.shutdown();
    window.destroy();
    BT_INFO("bye.");
    logSetFile(nullptr);
    if (logFile) std::fclose(logFile);
    return 0;
}
