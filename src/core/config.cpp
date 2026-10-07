// ============================================================================
//  config.cpp — 玩家设置持久化实现（极简 key=value，便于人工查看与手改）
// ============================================================================
#include "config.h"
#include "log.h"
#include "version.h"

#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace bt {
namespace config {

namespace {

bool appDataDir(char *buf, int n) {
    wchar_t wide[MAX_PATH] = {};
    const DWORD len = GetEnvironmentVariableW(L"APPDATA", wide, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return false;

    char narrow[MAX_PATH * 2] = {};
    WideCharToMultiByte(CP_ACP, 0, wide, -1, narrow, sizeof(narrow) - 1, nullptr, nullptr);
    std::snprintf(buf, static_cast<size_t>(n), "%s\\%s", narrow, BT_PROJECT_ID);
    return true;
}

void ensureDir(const char *dir) {
    CreateDirectoryA(dir, nullptr);
}

float clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

} // namespace

bool filePath(char *buf, int n) {
    char dir[MAX_PATH * 2] = {};
    if (!appDataDir(dir, sizeof(dir))) return false;
    std::snprintf(buf, static_cast<size_t>(n), "%s\\config.ini", dir);
    return true;
}

bool load(GameSettings &s) {
    char path[MAX_PATH * 2] = {};
    if (!filePath(path, sizeof(path))) return false;

    FILE *fp = std::fopen(path, "rb");
    if (!fp) {
        BT_INFO("config: no %s yet, using defaults", path);
        return false;
    }

    char line[256];
    while (std::fgets(line, sizeof(line), fp)) {
        char *eq = std::strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        const char *key = line;
        const char *val = eq + 1;

        if (std::strcmp(key, "brightness") == 0)      s.brightness = clampf(static_cast<float>(std::atof(val)), 0.60f, 1.60f);
        else if (std::strcmp(key, "volume") == 0)     s.volume     = clampf(static_cast<float>(std::atof(val)), 0.00f, 1.00f);
    }
    std::fclose(fp);
    BT_INFO("config loaded: %s (brightness=%.2f volume=%.2f)", path, s.brightness, s.volume);
    return true;
}

bool save(const GameSettings &s) {
    char dir[MAX_PATH * 2] = {};
    if (!appDataDir(dir, sizeof(dir))) return false;
    ensureDir(dir);

    char path[MAX_PATH * 2] = {};
    if (!filePath(path, sizeof(path))) return false;

    FILE *fp = std::fopen(path, "wb");
    if (!fp) {
        BT_WARN("config: cannot write %s", path);
        return false;
    }
    std::fprintf(fp, "# %s settings\n", BT_PROJECT_TITLE);
    std::fprintf(fp, "brightness=%.2f\n", s.brightness);
    std::fprintf(fp, "volume=%.2f\n", s.volume);
    std::fclose(fp);
    return true;
}

} // namespace config
} // namespace bt
