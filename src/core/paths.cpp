// ============================================================================
//  paths.cpp — 运行时路径解析实现
// ============================================================================
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "paths.h"
#include "log.h"

#include <windows.h>
#include <vector>

namespace bt {
namespace paths {

std::wstring toWide(const std::string &utf8) {
    if (utf8.empty()) return std::wstring();
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(),
                                      static_cast<int>(utf8.size()), nullptr, 0);
    if (n <= 0) return std::wstring();
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()),
                        &w[0], n);
    return w;
}

std::string toUtf8(const std::wstring &wide) {
    if (wide.empty()) return std::string();
    const int n = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(),
                                      static_cast<int>(wide.size()),
                                      nullptr, 0, nullptr, nullptr);
    if (n <= 0) return std::string();
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()),
                        &s[0], n, nullptr, nullptr);
    return s;
}

// 用系统 API 把路径规范化：消除 ".."、统一分隔符，日志里看着干净
std::string normalizePath(const std::string &p) {
    const std::wstring w = toWide(p);
    if (w.empty()) return p;
    wchar_t buf[MAX_PATH * 2] = {};
    const DWORD n = GetFullPathNameW(w.c_str(), MAX_PATH * 2, buf, nullptr);
    if (n == 0 || n >= MAX_PATH * 2) return p;
    return toUtf8(std::wstring(buf, n));
}

std::string join(const std::string &a, const std::string &b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    std::string r = a;
    const char last = r[r.size() - 1];
    if (last != '/' && last != '\\') r += '/';
    // b 若以分隔符开头则去掉，避免出现双斜杠
    size_t i = 0;
    while (i < b.size() && (b[i] == '/' || b[i] == '\\')) ++i;
    r += b.substr(i);
    return r;
}

std::string dirName(const std::string &path) {
    const size_t p = path.find_last_of("/\\");
    if (p == std::string::npos) return std::string();
    return path.substr(0, p);
}

bool fileExists(const std::string &utf8Path) {
    const std::wstring w = toWide(utf8Path);
    if (w.empty()) return false;
    const DWORD attr = GetFileAttributesW(w.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

bool dirExists(const std::string &utf8Path) {
    const std::wstring w = toWide(utf8Path);
    if (w.empty()) return false;
    const DWORD attr = GetFileAttributesW(w.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY);
}

std::string exeDir() {
    wchar_t buf[MAX_PATH * 2] = {};
    const DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH * 2);
    if (n == 0 || n >= MAX_PATH * 2) return std::string();
    std::wstring w(buf, n);
    const size_t p = w.find_last_of(L"/\\");
    if (p != std::wstring::npos) w = w.substr(0, p);
    return toUtf8(w);
}

std::string assetRoot() {
    std::vector<std::string> roots;
    const std::string exe = exeDir();
    if (!exe.empty()) {
        std::string base = exe;
        for (int up = 0; up < 3; ++up) {            // exe / .. / ../..
            roots.push_back(join(base, "assets"));
            base = join(base, "..");
        }
    }
    wchar_t cwd[MAX_PATH * 2] = {};
    if (GetCurrentDirectoryW(MAX_PATH * 2, cwd) != 0)
        roots.push_back(join(toUtf8(cwd), "assets"));

    for (const std::string &r : roots)
        if (dirExists(r)) return normalizePath(r);

    BT_WARN("assets/ not found; probing order was:");
    for (const std::string &r : roots) BT_WARN("    %s", normalizePath(r).c_str());
    return normalizePath(join(exe, "assets"));
}

std::string resolveAsset(const std::string &relative) {
    const std::string full = join(assetRoot(), relative);
    if (fileExists(full)) return full;
    return full;    // 不存在的也返回约定路径，交由调用方决定是否报错
}

} // namespace paths
} // namespace bt
