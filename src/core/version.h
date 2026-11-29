// ============================================================================
//  version.h — 版本号体系（《技术架构设计文档》第 2 节 · 铁律）
//
//  三段式 X.Y.Z
//    X = 阶段（0 = Alpha，1 = Official …），顺序不可逆回
//    Y = 核心版本号 —— 联机兼容的唯一判定依据
//    Z = 修订号 —— 热修，不影响联机兼容
//
//  同 X.Y 可联机（Z 差异在握手时忽略）；跨 X.Y 禁止联机。
//  Y 递增只有两类触发：① 协议新增功能  ② 协议破坏性变更。
//
//  发布目录约定：
//    releases/<阶段>/<阶段X.Y>/<阶段X.Y.Z>/
//      X.Y.0 为「核心」——携带完整源码 + 可运行应用
//      X.Y.1 / X.Y.2 / … 为该核心下的增量，只放相对 X.Y.0 变化的文件
// ============================================================================
#pragma once
#include <cstdint>
#include <cstdio>

// ---------------------------------------------------------------------------
//  当前版本：alpha0.2.4   （核心版本 alpha0.2）
//  ⚠ 递增 Y 前请确认是否属于「协议新增功能 / 协议破坏性变更 / 重大机制改动」三类之一。
//  ⚠ 每次发布增量都要把 Z 同步 +1，并把本文件一并放进增量（否则核心应用仍报旧版本号）。
// ---------------------------------------------------------------------------
#define BT_VER_MAJOR   0
#define BT_VER_MINOR   2
#define BT_VER_PATCH   4
#define BT_VER_STAGE   "alpha"

#define BT_VERSION_STRING  BT_VER_STAGE "0.2.4"   // alpha0.2.4
#define BT_CORE_STRING     BT_VER_STAGE "0.2"     // alpha0.2

// ---------------------------------------------------------------------------
//  项目标识（正式游戏名未定，以下均为占位）
//  BT_PROJECT_ID    用于注册表键名、安装目录、配置目录 —— 必须与 EXE 名一致
//  BT_PROJECT_TITLE 用于窗口标题与主界面标题 —— 定名后只改这一处
// ---------------------------------------------------------------------------
#define BT_PROJECT_ID     "border_task"
#define BT_PROJECT_IDW    L"border_task"
#define BT_PROJECT_EXEW   L"border_task.exe"
#define BT_PROJECT_TITLE  "BORDER TASK"
#define BT_PROJECT_TITLEW L"BORDER TASK"

namespace bt {

struct Version {
    int major = BT_VER_MAJOR;
    int minor = BT_VER_MINOR;
    int patch = BT_VER_PATCH;
};

// 核心版本号(X.Y) 打包成 32 位：高 16 位 X，低 16 位 Y
inline uint32_t coreId(int x, int y) {
    return (uint32_t(x & 0xFFFF) << 16) | uint32_t(y & 0xFFFF);
}

inline uint32_t currentCoreId() {
    return coreId(BT_VER_MAJOR, BT_VER_MINOR);
}

// 联机兼容判定：核心版本号必须完全一致（X.Y 相同即可，Z 不参与）
inline bool canConnect(uint32_t localCore, uint32_t remoteCore) {
    return localCore == remoteCore;
}

inline const char *versionString() { return BT_VERSION_STRING; }
inline const char *coreString()    { return BT_CORE_STRING; }

inline void formatVersion(char *buf, int n) {
    std::snprintf(buf, n, "%s%d.%d.%d", BT_VER_STAGE, BT_VER_MAJOR, BT_VER_MINOR, BT_VER_PATCH);
}

inline void formatCore(char *buf, int n) {
    std::snprintf(buf, n, "%s%d.%d", BT_VER_STAGE, BT_VER_MAJOR, BT_VER_MINOR);
}

} // namespace bt
