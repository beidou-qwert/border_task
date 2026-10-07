// ============================================================================
//  installer.cpp — border_task 安装程序
//
//  职责（《技术架构设计文档》五原则「零服务器成本 / 适度防盗」下的分发环节）：
//    1) 自动检测本机是否已安装「核心」（X.Y.0 那一版）
//         - 先查注册表 HKCU/Software/<项目ID> 的 InstallPath
//         - 再查默认安装目录（本用户目录下的 Programs/<项目ID>）
//    2) 检测到核心 -> 把本版本目录 installer/payload/ 里的文件装到核心上
//    3) 未检测到核心 -> 只有「核心版本」（X.Y.0）才允许全新安装；
//       增量版本会明确提示「请先安装核心版本 alphaX.Y.0」
//
//  目录约定（安装包结构）：
//    <发布目录>/installer/
//        install.exe          本程序
//        RELEASE_NOTES.txt    玩家向更新说明（第 1 行 = 版本号）
//        payload/             要装到核心上的文件，目录结构 = 核心内的结构
//
//  命令行：
//    （无参数）      显示图形界面
//    --silent        静默安装（供发布工具调用），只返回退出码并写 install.log
//    --target <dir>  覆盖安装目标目录（配合 --silent 使用；此模式下不写注册表，供发布工具自测）
// ============================================================================
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <shlobj.h>

#include <string>
#include <vector>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>

#include "../../src/core/version.h"

namespace {

// ---------------------------------------------------------------------------
//  控件 ID
// ---------------------------------------------------------------------------
enum {
    IDC_TITLE = 1001,
    IDC_VERSION,
    IDC_STATUS,
    IDC_NOTESLABEL,
    IDC_NOTES,
    IDC_PATHLABEL,
    IDC_PATH,
    IDC_BROWSE,
    IDC_LOG,
    IDC_INSTALL,
    IDC_QUIT,
};

HINSTANCE g_hinst = nullptr;
HWND g_hwnd        = nullptr;
HWND g_wndStatus   = nullptr;
HWND g_wndNotes    = nullptr;
HWND g_wndPath     = nullptr;
HWND g_wndLog      = nullptr;
HWND g_wndInstall  = nullptr;

HFONT g_font     = nullptr;
HFONT g_fontBold = nullptr;

bool g_installed = false;        // 本次会话是否已成功安装

// ---------------------------------------------------------------------------
//  上下文（从自身所在目录推导出来）
// ---------------------------------------------------------------------------
struct Context {
    std::wstring exeDir;
    std::wstring payloadDir;
    std::wstring notesPath;
    std::wstring notesText;
    std::wstring version;        // alpha0.2.0
    std::wstring core;           // alpha0.2
    int  patch  = -1;
    bool isCore = false;

    // 检测结果
    std::wstring targetDir;
    std::wstring targetOverride;   // --target 显式指定（发布工具自测用，不写注册表）
    bool coreFound = false;
    std::wstring foundVersion;
    std::wstring foundCore;
    bool coreMismatch = false;
};

Context g_ctx;

// ---------------------------------------------------------------------------
//  基础工具
// ---------------------------------------------------------------------------
std::wstring joinPath(const std::wstring &a, const std::wstring &b) {
    if (a.empty()) return b;
    std::wstring r = a;
    if (r.back() != L'\\' && r.back() != L'/') r.push_back(L'\\');
    return r + b;
}

bool fileExists(const std::wstring &p) {
    const DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

bool dirExists(const std::wstring &p) {
    const DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

void createDirs(const std::wstring &dir) {
    std::wstring cur;
    for (size_t i = 0; i < dir.size(); ++i) {
        cur.push_back(dir[i]);
        if (dir[i] == L'\\' || dir[i] == L'/') {
            if (cur.size() > 3) CreateDirectoryW(cur.c_str(), nullptr);
        }
    }
    if (!dir.empty()) CreateDirectoryW(dir.c_str(), nullptr);
}

std::wstring parentOf(const std::wstring &p) {
    const size_t s = p.find_last_of(L"\\/");
    return (s == std::wstring::npos) ? std::wstring() : p.substr(0, s);
}

std::wstring exeDirectory() {
    wchar_t buf[MAX_PATH * 2] = {};
    const DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH * 2);
    if (n == 0) return L"";
    return parentOf(std::wstring(buf, n));
}

// 窄字符串 -> 宽字符串（把编译期常量转过来）
std::wstring widen(const char *s) {
    if (!s) return L"";
    const int n = MultiByteToWideChar(CP_ACP, 0, s, -1, nullptr, 0);
    if (n <= 1) return L"";
    std::wstring w(static_cast<size_t>(n - 1), L'\0');
    MultiByteToWideChar(CP_ACP, 0, s, -1, &w[0], n);
    return w;
}

// 宽字符串 -> UTF-8
std::string narrow(const std::wstring &w) {
    if (w.empty()) return std::string();
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return std::string();
    std::string out(static_cast<size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, &out[0], n, nullptr, nullptr);
    return out;
}

std::wstring envPath(const wchar_t *name) {
    wchar_t buf[MAX_PATH * 2] = {};
    const DWORD n = GetEnvironmentVariableW(name, buf, MAX_PATH * 2);
    if (n == 0 || n >= MAX_PATH * 2) return L"";
    return std::wstring(buf, n);
}

// 从命令行串里取 "--flag value" 的值（支持引号包裹的路径）
std::wstring argValue(const std::wstring &cmdline, const wchar_t *flag) {
    const std::wstring f = flag;
    const size_t at = cmdline.find(f);
    if (at == std::wstring::npos) return L"";

    size_t i = at + f.size();
    while (i < cmdline.size() && (cmdline[i] == L' ' || cmdline[i] == L'\t')) ++i;

    std::wstring v;
    if (i < cmdline.size() && cmdline[i] == L'"') {
        ++i;
        while (i < cmdline.size() && cmdline[i] != L'"') v.push_back(cmdline[i++]);
    } else {
        while (i < cmdline.size() && cmdline[i] != L' ') v.push_back(cmdline[i++]);
    }
    return v;
}

std::wstring defaultInstallDir() {
    std::wstring base = envPath(L"LOCALAPPDATA");
    if (base.empty()) base = envPath(L"APPDATA");
    if (base.empty()) base = envPath(L"USERPROFILE");
    if (base.empty()) base = L"C:";
    return joinPath(joinPath(base, L"Programs"), BT_PROJECT_IDW);
}

// 用户在「浏览」里选的目录 -> 自动在其下新建一个项目子目录。
// 幂等：已经以项目 ID 结尾就不再重复追加（默认安装目录天然满足）。
std::wstring withProjectSubdir(const std::wstring &dir) {
    std::wstring t = dir;
    while (!t.empty() && (t.back() == L'\\' || t.back() == L'/')) t.pop_back();
    if (t.empty()) return dir;

    const std::wstring par  = parentOf(t);
    const std::wstring leaf = par.empty() ? t : t.substr(par.size() + 1);
    if (_wcsicmp(leaf.c_str(), BT_PROJECT_IDW) == 0) return t;
    return t + L"\\" + BT_PROJECT_IDW;
}

std::wstring readFileUtf8(const std::wstring &path) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return L"";

    const DWORD size = GetFileSize(h, nullptr);
    std::string buf(static_cast<size_t>(size), '\0');
    DWORD read = 0;
    if (size > 0) ReadFile(h, &buf[0], size, &read, nullptr);
    CloseHandle(h);
    buf.resize(read);

    if (buf.empty()) return L"";
    size_t skip = 0;
    if (buf.size() >= 3 &&
        static_cast<unsigned char>(buf[0]) == 0xEF &&
        static_cast<unsigned char>(buf[1]) == 0xBB &&
        static_cast<unsigned char>(buf[2]) == 0xBF) {
        skip = 3;                                   // 去掉 UTF-8 BOM
    }

    const int inLen = static_cast<int>(buf.size() - skip);
    const int n = MultiByteToWideChar(CP_UTF8, 0, buf.data() + skip, inLen, nullptr, 0);
    if (n <= 0) return L"";
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, buf.data() + skip, inLen, &w[0], n);
    return w;
}

// EDIT 控件换行需要 CRLF
std::wstring toCrLf(const std::wstring &s) {
    std::wstring out;
    out.reserve(s.size() + s.size() / 16 + 8);
    for (wchar_t c : s) {
        if (c == L'\n' && (out.empty() || out.back() != L'\r')) out.push_back(L'\r');
        out.push_back(c);
    }
    return out;
}

std::wstring firstLine(const std::wstring &s) {
    const size_t p = s.find(L'\n');
    std::wstring l = (p == std::wstring::npos) ? s : s.substr(0, p);
    while (!l.empty() && (l.back() == L'\r' || l.back() == L' ' || l.back() == L'\t')) l.pop_back();
    while (!l.empty() && (l.front() == L' ' || l.front() == L'\t')) l.erase(l.begin());
    return l;
}

void writeLog(const std::wstring &exeDir, const std::wstring &text) {
    const std::wstring p = joinPath(exeDir, L"install.log");
    HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    const std::string buf = narrow(text);
    DWORD written = 0;
    if (!buf.empty()) WriteFile(h, buf.data(), static_cast<DWORD>(buf.size()), &written, nullptr);
    CloseHandle(h);
}

// ---------------------------------------------------------------------------
//  注册表
// ---------------------------------------------------------------------------
std::wstring regKeyPath() {
    return std::wstring(L"Software\\") + BT_PROJECT_IDW;
}

bool regRead(const wchar_t *name, std::wstring &out) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, regKeyPath().c_str(), 0, KEY_READ, &key) != ERROR_SUCCESS)
        return false;
    wchar_t buf[1024] = {};
    DWORD type = 0, size = sizeof(buf);
    const LONG r = RegQueryValueExW(key, name, nullptr, &type,
                                    reinterpret_cast<LPBYTE>(buf), &size);
    RegCloseKey(key);
    if (r != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ)) return false;
    out = buf;
    return true;
}

void regWrite(const wchar_t *name, const std::wstring &value) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, regKeyPath().c_str(), 0, nullptr,
                        REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, &key, nullptr)
        != ERROR_SUCCESS) {
        return;
    }
    RegSetValueExW(key, name, 0, REG_SZ,
                   reinterpret_cast<const BYTE *>(value.c_str()),
                   static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
}

// ---------------------------------------------------------------------------
//  版本解析：alpha0.2.0 -> core = alpha0.2, patch = 0
// ---------------------------------------------------------------------------
void parseVersion(const std::wstring &ver, std::wstring &core, int &patch, bool &isCore) {
    const size_t dot = ver.find_last_of(L'.');
    core = ver;
    patch = -1;
    if (dot != std::wstring::npos && dot + 1 < ver.size()) {
        bool numeric = true;
        for (size_t i = dot + 1; i < ver.size(); ++i) {
            if (ver[i] < L'0' || ver[i] > L'9') { numeric = false; break; }
        }
        if (numeric) {
            core  = ver.substr(0, dot);
            patch = _wtoi(ver.c_str() + dot + 1);
        }
    }
    isCore = (patch == 0);
}

// ---------------------------------------------------------------------------
//  枚举 payload
// ---------------------------------------------------------------------------
struct PayloadFile {
    std::wstring abs;
    std::wstring rel;
};

void enumDir(const std::wstring &root, const std::wstring &rel,
             std::vector<PayloadFile> &out) {
    const std::wstring dir = rel.empty() ? root : joinPath(root, rel);

    WIN32_FIND_DATAW fd = {};
    const std::wstring pattern = joinPath(dir, L"*");
    HANDLE h = FindFirstFileW(pattern.c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;

    do {
        const std::wstring name = fd.cFileName;
        if (name == L"." || name == L"..") continue;
        const std::wstring relChild = rel.empty() ? name : joinPath(rel, name);

        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            enumDir(root, relChild, out);
        } else {
            PayloadFile f;
            f.abs = joinPath(root, relChild);
            f.rel = relChild;
            out.push_back(f);
        }
    } while (FindNextFileW(h, &fd));

    FindClose(h);
}

// ---------------------------------------------------------------------------
//  检测已安装的核心
// ---------------------------------------------------------------------------
// 读核心目录 PATCHES.txt 里最后一个已应用版本号；没装过任何东西时回退为「(未登记)」
std::wstring lastAppliedVersion(const std::wstring &dir) {
    const std::wstring p = joinPath(dir, L"PATCHES.txt");
    HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return L"(未登记)";

    std::string buf;
    char tmp[512];
    DWORD rd = 0;
    while (ReadFile(h, tmp, sizeof(tmp), &rd, nullptr) && rd > 0) buf.append(tmp, rd);
    CloseHandle(h);

    std::string last;
    size_t start = 0;
    for (;;) {
        const size_t nl = buf.find('\n', start);
        std::string line = buf.substr(start, (nl == std::string::npos ? buf.size() : nl) - start);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (!line.empty() && line[0] != '#') last = line;
        if (nl == std::string::npos) break;
        start = nl + 1;
    }
    if (last.empty()) return L"(未登记)";
    const size_t t = last.find('\t');
    if (t != std::string::npos) last = last.substr(0, t);
    return widen(last.c_str());
}

// 针对「某个具体目录」判定是否已装核心（不查注册表）。
// 浏览目录 / 手改路径之后用它重新判定，避免沿用旧目录的检测结果。
void detectAt(Context &c, const std::wstring &dir) {
    c.targetDir = dir;
    if (!fileExists(joinPath(joinPath(dir, L"bin"), BT_PROJECT_EXEW))) {
        c.coreFound = false;
        c.foundVersion.clear();
        c.foundCore.clear();
        return;
    }

    c.coreFound    = true;
    c.foundVersion = lastAppliedVersion(dir);

    // 从已应用版本号反推核心（alpha0.2.1 -> alpha0.2），
    // 这样换到别的核心目录时会照常弹出「跨核心」警告。
    if (c.foundVersion == L"(未登记)") {
        c.foundCore = c.core;
    } else {
        std::wstring core;
        int patch = -1;
        bool isCore = false;
        parseVersion(c.foundVersion, core, patch, isCore);
        c.foundCore = core.empty() ? c.core : core;
    }
}

void detectCore(Context &c) {
    // 0) --target 显式指定目标（发布工具自测用）：只认这个目录，不碰注册表
    if (!c.targetOverride.empty()) {
        detectAt(c, c.targetOverride);
        return;
    }

    // 1) 注册表登记的安装路径
    std::wstring path;
    if (regRead(L"InstallPath", path) && dirExists(path)) {
        c.targetDir = path;
        c.coreFound = true;
        regRead(L"Version", c.foundVersion);
        regRead(L"Core", c.foundCore);
        return;
    }

    // 2) 默认目录里已经有可运行程序 -> 视为已安装
    const std::wstring def = defaultInstallDir();
    if (fileExists(joinPath(joinPath(def, L"bin"), BT_PROJECT_EXEW))) {
        c.targetDir    = def;
        c.coreFound    = true;
        c.foundVersion = lastAppliedVersion(def);
        c.foundCore    = c.core;
        return;
    }

    // 3) 未检测到
    c.targetDir = def;
    c.coreFound = false;
}

// ---------------------------------------------------------------------------
//  执行安装
// ---------------------------------------------------------------------------
bool performInstall(Context &c, std::wstring &log) {
    if (!dirExists(c.payloadDir)) {
        log += L"安装包不完整：缺少 payload 目录。\r\n";
        return false;
    }

    std::vector<PayloadFile> files;
    enumDir(c.payloadDir, L"", files);

    if (files.empty()) {
        log += L"安装包不完整：payload 目录为空。\r\n";
        return false;
    }
    if (!c.coreFound && !c.isCore) {
        log += L"未检测到已安装的核心，而本版本是增量包。\r\n";
        log += L"请先安装核心版本 " + c.core + L".0，再安装本增量。\r\n";
        return false;
    }

    createDirs(c.targetDir);
    if (!dirExists(c.targetDir)) {
        log += L"无法创建安装目录：" + c.targetDir + L"\r\n";
        return false;
    }

    const std::wstring backupRoot = joinPath(joinPath(c.targetDir, L"_backup"), c.version);
    int copied = 0, backed = 0, failed = 0;

    for (const PayloadFile &f : files) {
        const std::wstring target = joinPath(c.targetDir, f.rel);

        if (fileExists(target)) {
            // 覆盖前备份原文件，便于回滚
            const std::wstring bak = joinPath(backupRoot, f.rel);
            createDirs(parentOf(bak));
            if (CopyFileW(target.c_str(), bak.c_str(), FALSE)) ++backed;
        } else {
            createDirs(parentOf(target));
        }

        if (CopyFileW(f.abs.c_str(), target.c_str(), FALSE)) {
            ++copied;
        } else {
            ++failed;
            log += L"写入失败：" + f.rel + L"\r\n";
        }
    }

    if (failed > 0) {
        log += L"安装中止：有文件写入失败。\r\n";
        return false;
    }

    // ---- 登记本次安装 ----
    const std::wstring patches = joinPath(c.targetDir, L"PATCHES.txt");
    if (!fileExists(patches)) {
        HANDLE h = CreateFileW(patches.c_str(), GENERIC_WRITE, 0, nullptr,
                               CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            const char *head = "# applied versions (installed by install.exe)\n";
            DWORD w = 0;
            WriteFile(h, head, static_cast<DWORD>(std::strlen(head)), &w, nullptr);
            CloseHandle(h);
        }
    }

    SYSTEMTIME st = {};
    GetLocalTime(&st);
    const std::string vline = narrow(c.version);
    char line[256];
    std::snprintf(line, sizeof(line), "%s\t%04d-%02d-%02d %02d:%02d:%02d\n",
                  vline.c_str(),
                  st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    {
        HANDLE h = CreateFileW(patches.c_str(), FILE_APPEND_DATA, 0, nullptr,
                               OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            DWORD w = 0;
            WriteFile(h, line, static_cast<DWORD>(std::strlen(line)), &w, nullptr);
            CloseHandle(h);
        }
    }

    // --target 自测模式不写注册表，避免污染本机真实的安装登记
    if (c.targetOverride.empty()) {
        regWrite(L"InstallPath", c.targetDir);
        regWrite(L"Core", c.core);
        regWrite(L"Version", c.version);
    } else {
        log += L"[--target] 跳过注册表登记\r\n";
    }

    // 注意：MinGW 的 swprintf 走 C99 语义，宽字符串必须用 %ls（%s 会被当成 char*，路径只剩首字符）
    wchar_t msg[512];
    std::swprintf(msg, 512, L"安装完成：写入 %d 个文件，备份 %d 个。\r\n安装位置：%ls\r\n",
                  copied, backed, c.targetDir.c_str());
    log += msg;
    return true;
}

// ---------------------------------------------------------------------------
//  界面
// ---------------------------------------------------------------------------
void setStatus(const std::wstring &text) {
    if (g_wndStatus) SetWindowTextW(g_wndStatus, text.c_str());
}

void setLog(const std::wstring &text) {
    if (g_wndLog) SetWindowTextW(g_wndLog, text.c_str());
}

void refreshDetectionUi() {
    const Context &c = g_ctx;
    std::wstring s;

    if (c.coreFound) {
        s = L"已检测到本机安装的核心：" + (c.foundCore.empty() ? c.core : c.foundCore);
        if (!c.foundVersion.empty() && c.foundVersion != L"(未登记)") {
            s += L"（当前版本 " + c.foundVersion + L"）";
        }
        s += L"\r\n";
        s += c.isCore ? L"本次将以此版本更新核心。"
                      : L"点击「开始安装」即可把本版本安装到核心上。";
    } else if (c.isCore) {
        s = L"未检测到已安装的核心。\r\n"
            L"本版本是核心版本，点击「开始安装」将进行全新安装。";
    } else {
        s = L"未检测到已安装的核心。\r\n"
            L"本版本是增量包，需要先安装核心版本 " + c.core + L".0。";
    }

    if (c.coreMismatch) {
        s += L"\r\n注意：本机核心为 " + c.foundCore + L"，与本版本的 " + c.core + L" 不一致。";
    }
    setStatus(s);

    // 未检测到核心时，只有核心包才允许安装
    if (g_wndInstall) EnableWindow(g_wndInstall, c.coreFound || c.isCore);
}

void layoutChildren(HWND hwnd) {
    RECT rc = {};
    GetClientRect(hwnd, &rc);
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    const int pad = 20;

    MoveWindow(GetDlgItem(hwnd, IDC_TITLE),      pad, 14, w - pad * 2, 26, TRUE);
    MoveWindow(GetDlgItem(hwnd, IDC_VERSION),    pad, 44, w - pad * 2, 22, TRUE);
    MoveWindow(GetDlgItem(hwnd, IDC_STATUS),     pad, 70, w - pad * 2, 48, TRUE);
    MoveWindow(GetDlgItem(hwnd, IDC_NOTESLABEL), pad, 124, w - pad * 2, 20, TRUE);
    MoveWindow(GetDlgItem(hwnd, IDC_NOTES),      pad, 146, w - pad * 2, h - 146 - 130, TRUE);
    MoveWindow(GetDlgItem(hwnd, IDC_PATHLABEL),  pad, h - 118, 120, 20, TRUE);
    MoveWindow(GetDlgItem(hwnd, IDC_PATH),       pad, h - 96, w - pad * 2 - 120, 24, TRUE);
    MoveWindow(GetDlgItem(hwnd, IDC_BROWSE),     w - pad - 110, h - 97, 110, 26, TRUE);
    MoveWindow(GetDlgItem(hwnd, IDC_LOG),        pad, h - 64, w - pad * 2, 20, TRUE);
    MoveWindow(GetDlgItem(hwnd, IDC_QUIT),       w - pad - 260, h - 38, 110, 30, TRUE);
    MoveWindow(GetDlgItem(hwnd, IDC_INSTALL),    w - pad - 140, h - 38, 140, 30, TRUE);
}

HWND makeControl(HWND parent, const wchar_t *cls, const wchar_t *text, DWORD style,
                 DWORD exStyle, int id, HFONT font) {
    HWND h = CreateWindowExW(exStyle, cls, text,
                             WS_CHILD | WS_VISIBLE | style,
                             0, 0, 10, 10, parent,
                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                             g_hinst, nullptr);
    if (h && font) SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    return h;
}

void createChildren(HWND hwnd) {
    makeControl(hwnd, L"STATIC", BT_PROJECT_TITLEW, SS_LEFT, 0, IDC_TITLE, g_fontBold);
    makeControl(hwnd, L"STATIC", L"", SS_LEFT, 0, IDC_VERSION, g_font);
    makeControl(hwnd, L"STATIC", L"", SS_LEFT, 0, IDC_STATUS, g_font);
    makeControl(hwnd, L"STATIC", L"本版本更新内容：", SS_LEFT, 0, IDC_NOTESLABEL, g_font);
    makeControl(hwnd, L"EDIT", L"",
                WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
                WS_EX_CLIENTEDGE, IDC_NOTES, g_font);
    makeControl(hwnd, L"STATIC", L"安装位置：", SS_LEFT, 0, IDC_PATHLABEL, g_font);
    makeControl(hwnd, L"EDIT", L"", ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, IDC_PATH, g_font);
    makeControl(hwnd, L"BUTTON", L"浏览...", BS_PUSHBUTTON, 0, IDC_BROWSE, g_font);
    makeControl(hwnd, L"STATIC", L"", SS_LEFT, 0, IDC_LOG, g_font);
    makeControl(hwnd, L"BUTTON", L"开始安装", BS_PUSHBUTTON, 0, IDC_INSTALL, g_font);
    makeControl(hwnd, L"BUTTON", L"退出", BS_PUSHBUTTON, 0, IDC_QUIT, g_font);

    g_wndStatus  = GetDlgItem(hwnd, IDC_STATUS);
    g_wndNotes   = GetDlgItem(hwnd, IDC_NOTES);
    g_wndPath    = GetDlgItem(hwnd, IDC_PATH);
    g_wndLog     = GetDlgItem(hwnd, IDC_LOG);
    g_wndInstall = GetDlgItem(hwnd, IDC_INSTALL);
}

void doInstallClick(HWND hwnd) {
    Context &c = g_ctx;

    // 以界面上的路径为准；手动填的目录同样自动补一层项目文件夹
    wchar_t buf[MAX_PATH * 2] = {};
    GetWindowTextW(g_wndPath, buf, MAX_PATH * 2);
    if (buf[0] != 0) {
        const std::wstring typed = withProjectSubdir(buf);
        if (typed != c.targetDir) {
            detectAt(c, typed);            // 目录被改过 -> 按新目录重新判定
            SetWindowTextW(g_wndPath, typed.c_str());
            refreshDetectionUi();
        }
    }

    if (c.coreFound && !c.foundCore.empty() && c.foundCore != L"(未登记)" &&
        c.foundCore != c.core) {
        const std::wstring warn =
            L"本机已安装的核心是 " + c.foundCore + L"，而本版本属于 " + c.core +
            L"。\r\n跨核心版本的更新可能无法运行，是否继续？";
        if (MessageBoxW(hwnd, warn.c_str(), L"版本不一致",
                        MB_YESNO | MB_ICONWARNING) != IDYES) {
            return;
        }
    }

    EnableWindow(g_wndInstall, FALSE);
    SetWindowTextW(g_wndInstall, L"安装中...");

    std::wstring log;
    const bool ok = performInstall(c, log);
    setLog(log);
    writeLog(c.exeDir, log);

    if (ok) {
        g_installed = true;
        SetWindowTextW(g_wndInstall, L"启动游戏");
        EnableWindow(g_wndInstall, TRUE);
        refreshDetectionUi();
        MessageBoxW(hwnd, L"安装完成。", L"完成", MB_OK | MB_ICONINFORMATION);
    } else {
        SetWindowTextW(g_wndInstall, L"重试安装");
        EnableWindow(g_wndInstall, TRUE);
        MessageBoxW(hwnd, log.c_str(), L"安装未完成", MB_OK | MB_ICONERROR);
    }
}

void browseFolder(HWND hwnd) {
    BROWSEINFOW bi = {};
    bi.hwndOwner = hwnd;
    bi.lpszTitle = L"选择安装位置（游戏会装在该目录下的 " BT_PROJECT_IDW L" 文件夹里）";
    bi.ulFlags   = BIF_RETURNONLYFSDIRS;

    LPITEMIDLIST idl = SHBrowseForFolderW(&bi);
    if (!idl) return;

    wchar_t path[MAX_PATH * 2] = {};
    if (SHGetPathFromIDListW(idl, path)) {
        // 选中的目录下面自动再建一层项目文件夹，避免把游戏文件直接撒在用户选的目录里
        const std::wstring chosen = withProjectSubdir(path);
        SetWindowTextW(g_wndPath, chosen.c_str());
        detectAt(g_ctx, chosen);
        refreshDetectionUi();
    }
    CoTaskMemFree(idl);
}

void launchGame() {
    const std::wstring exe = joinPath(joinPath(g_ctx.targetDir, L"bin"), BT_PROJECT_EXEW);
    if (!fileExists(exe)) {
        MessageBoxW(g_hwnd, L"未找到游戏程序，请确认安装目录。",
                    L"启动失败", MB_OK | MB_ICONERROR);
        return;
    }

    std::vector<wchar_t> cmd(exe.begin(), exe.end());
    cmd.push_back(0);

    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0,
                       nullptr, g_ctx.targetDir.c_str(), &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE:
        createChildren(hwnd);
        layoutChildren(hwnd);
        return 0;

    case WM_SIZE:
        layoutChildren(hwnd);
        return 0;

    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_INSTALL:
            if (g_installed) launchGame();
            else             doInstallClick(hwnd);
            return 0;
        case IDC_BROWSE:
            browseFolder(hwnd);
            return 0;
        case IDC_QUIT:
            DestroyWindow(hwnd);
            return 0;
        default:
            break;
        }
        return 0;

    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;

    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ---------------------------------------------------------------------------
//  启动：从自身所在目录推出这一版是核心还是增量
// ---------------------------------------------------------------------------
bool prepareContext(Context &c) {
    c.exeDir = exeDirectory();
    if (c.exeDir.empty()) return false;

    c.payloadDir = joinPath(c.exeDir, L"payload");
    c.notesPath  = joinPath(c.exeDir, L"RELEASE_NOTES.txt");

    c.notesText = readFileUtf8(c.notesPath);
    std::wstring ver = firstLine(c.notesText);
    if (ver.empty()) ver = widen(BT_VERSION_STRING);   // 兜底：编译期版本号

    c.version = ver;
    parseVersion(c.version, c.core, c.patch, c.isCore);
    return true;
}

int runSilent() {
    Context &c = g_ctx;

    // --target <dir>：发布工具自测用。保持原样、不追加项目子目录，
    // 否则自动化的「装到指定目录再启动」会找不到刚装好的东西。
    const std::wstring dir = argValue(GetCommandLineW(), L"--target");
    if (!dir.empty()) c.targetOverride = dir;

    detectCore(c);

    std::wstring log;
    log += L"silent install: " + c.version + L" (core " + c.core + L", kind " +
           (c.isCore ? L"core" : L"increment") + L")\r\n";
    log += c.coreFound ? (L"detected core at " + c.targetDir + L" version " +
                          c.foundVersion + L"\r\n")
                       : L"no installed core detected\r\n";

    const bool ok = performInstall(c, log);
    writeLog(c.exeDir, log);
    return ok ? 0 : 2;
}

} // namespace

// ---------------------------------------------------------------------------
//  入口（UNICODE 构建，编译需 -municode）
// ---------------------------------------------------------------------------
int WINAPI wWinMain(HINSTANCE hinst, HINSTANCE, LPWSTR, int) {
    g_hinst = hinst;

    if (!prepareContext(g_ctx)) {
        MessageBoxW(nullptr, L"无法确定安装程序所在目录。", L"安装程序", MB_OK | MB_ICONERROR);
        return 1;
    }

    const std::wstring cmdline = GetCommandLineW();

    // 诊断：把「用户选的目录 -> 实际安装目录」的换算结果写进 install.log。
    // 图形界面的路径追加逻辑没法自动化点，用它来验证（也方便发布工具复用）。
    if (cmdline.find(L"--resolve") != std::wstring::npos) {
        const std::wstring in = argValue(cmdline, L"--resolve");
        writeLog(g_ctx.exeDir, L"resolve: " + in + L"\r\n    -> " + withProjectSubdir(in) + L"\r\n");
        return 0;
    }

    if (cmdline.find(L"--silent") != std::wstring::npos ||
        cmdline.find(L"/S") != std::wstring::npos) {
        return runSilent();
    }

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    g_font = CreateFontW(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                         OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                         DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
    if (!g_font) g_font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));

    g_fontBold = CreateFontW(-20, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                             DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
    if (!g_fontBold) g_fontBold = g_font;

    WNDCLASSEXW wc = {};
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = wndProc;
    wc.hInstance     = hinst;
    wc.hCursor       = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    wc.hbrBackground = reinterpret_cast<HBRUSH>(static_cast<INT_PTR>(COLOR_BTNFACE + 1));
    wc.lpszClassName = L"bt_installer_wndclass";
    RegisterClassExW(&wc);

    // 检测必须早于界面显示
    detectCore(g_ctx);
    if (g_ctx.coreFound && !g_ctx.foundCore.empty()) {
        g_ctx.coreMismatch = (g_ctx.foundCore != L"(未登记)" && g_ctx.foundCore != g_ctx.core);
    }

    RECT rc = { 0, 0, 680, 500 };
    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);

    const std::wstring title = std::wstring(BT_PROJECT_TITLEW) + L" 安装程序";
    g_hwnd = CreateWindowExW(0, wc.lpszClassName, title.c_str(), WS_OVERLAPPEDWINDOW,
                             CW_USEDEFAULT, CW_USEDEFAULT,
                             rc.right - rc.left, rc.bottom - rc.top,
                             nullptr, nullptr, hinst, nullptr);
    if (!g_hwnd) {
        MessageBoxW(nullptr, L"窗口创建失败。", L"安装程序", MB_OK | MB_ICONERROR);
        return 1;
    }

    const std::wstring verLine = L"版本 " + g_ctx.version +
                                 L"      核心 " + g_ctx.core +
                                 L"      " +
                                 (g_ctx.isCore ? L"核心包（完整安装）" : L"增量包（补丁）");
    SetWindowTextW(GetDlgItem(g_hwnd, IDC_VERSION), verLine.c_str());
    SetWindowTextW(g_wndNotes, toCrLf(g_ctx.notesText).c_str());
    SetWindowTextW(g_wndPath, g_ctx.targetDir.c_str());
    setLog(L"");
    refreshDetectionUi();

    ShowWindow(g_hwnd, SW_SHOW);
    UpdateWindow(g_hwnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    CoUninitialize();
    return 0;
}
