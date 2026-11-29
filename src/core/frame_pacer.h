// ============================================================================
//  frame_pacer.h — 60 FPS 帧调度（高精度定时器 + 末端自旋）
//
//  为什么需要它：
//    垂直同步只能把帧率钉在「显示器刷新率」上。60Hz 屏是 60，但 144/240Hz 屏
//    会跑到 144/240，CPU/GPU 长期满载、风扇吵、功耗高，帧间隔也不稳定。
//    本项目把「稳定 60」作为基线，所以在 SwapBuffers 之后再补一次精确等待。
//
//  为什么不用 Sleep：
//    Sleep 受系统定时器粒度与合并影响，实测在 240Hz 屏上偶尔会过冲 1~2ms，
//    正好错过一个垂直同步周期，帧时间从 16.7ms 跳到 20.8/31ms，观感就是掉帧。
//    这里优先用 Windows 10 1803+ 的「高精度可等待定时器」，睡到截止前 0.8ms，
//    最后不到 1ms 用 YieldProcessor 自旋，保证稳定落在同一个刷新周期内。
//
//  注意：
//    - 垂直同步已经等满一帧时（60Hz 屏），remain <= 0，这里不会二次等待，
//      因此不会出现「vsync 16.7ms + sleep 16.7ms = 30 帧」的经典事故；
//    - --uncapped 调试开关会跳过本调度，用于测原始性能，不随玩家包默认启用。
// ============================================================================
#pragma once
#include <windows.h>

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

namespace bt {

class FramePacer {
public:
    FramePacer() = default;

    FramePacer(const FramePacer &) = delete;
    FramePacer &operator=(const FramePacer &) = delete;

    ~FramePacer() {
        if (m_timer) CloseHandle(m_timer);
    }

    void init(double targetHz) {
        QueryPerformanceFrequency(&m_freq);
        m_period = (targetHz > 1.0) ? (1.0 / targetHz) : 0.0;

        // 先要高精度定时器；老系统（Win10 1803 之前）退回普通可等待定时器
        m_timer = CreateWaitableTimerExW(nullptr, nullptr,
                                        CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                        TIMER_ALL_ACCESS);
        if (!m_timer) m_timer = CreateWaitableTimerW(nullptr, FALSE, nullptr);

        markStart();
    }

    // 每帧开始时调用（在读取输入/更新逻辑之前）
    void markStart() { QueryPerformanceCounter(&m_start); }

    double targetHz() const { return m_period > 0.0 ? (1.0 / m_period) : 0.0; }

    // 每帧结束时调用：等到「本帧起点 + 目标帧长」
    void waitUntilNext() {
        if (m_period <= 0.0 || m_freq.QuadPart <= 0) return;

        for (;;) {
            LARGE_INTEGER now;
            QueryPerformanceCounter(&now);
            const double elapsed =
                static_cast<double>(now.QuadPart - m_start.QuadPart) /
                static_cast<double>(m_freq.QuadPart);
            const double remain = m_period - elapsed;

            if (remain <= 0.0001) return;

            // 留 0.8ms 给「定时器唤醒 → 回到这里」的调度误差，剩下自旋
            if (remain > 0.0012) {
                const double sleepSec = remain - 0.0008;
                LARGE_INTEGER due;
                due.QuadPart = -static_cast<LONGLONG>(sleepSec * 10000000.0);

                bool slept = false;
                if (m_timer) {
                    if (SetWaitableTimer(m_timer, &due, 0, nullptr, nullptr, FALSE)) {
                        WaitForSingleObject(m_timer, INFINITE);
                        slept = true;
                    }
                }
                if (!slept) {
                    const DWORD ms = static_cast<DWORD>(sleepSec * 1000.0);
                    if (ms > 0) Sleep(ms);
                }
                continue;
            }
            YieldProcessor();
        }
    }

private:
    LARGE_INTEGER m_freq{};
    LARGE_INTEGER m_start{};
    double        m_period = 1.0 / 60.0;
    HANDLE        m_timer  = nullptr;
};

} // namespace bt
