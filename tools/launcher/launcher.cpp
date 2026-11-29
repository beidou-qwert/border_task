// ============================================================================
//  launcher.cpp — BORDER TASK 启动器
//
//  分发形态：BORDER_TASK-Launcher.zip
//    - BORDER_TASK-Launcher.exe
//    - 7 个运行期 DLL（安装时复制到游戏 bin/）
//    - README.txt
//
//  工作流程：
//    1. 从 https://bordertask.infinityfree.io/versions.txt 拉版本清单；
//    2. 玩家选版本 -> 下载对应的 .btpkg；
//    3. 校验整包 SHA-256；
//    4. 逐文件 AES-256-GCM 解密 + SHA-256 校验 + zlib 解压，写入安装目录；
//    5. 把启动器旁边的 7 个 DLL 复制到 bin/；
//    6. 可选启动游戏。
//
//  .btpkg 格式见 tools/packager/make_btpkg.py。
//  加密是真实 AES-256-GCM（不是 Base64）；密钥由固定主串 SHA-256 派生。
// ============================================================================
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <zlib.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

const wchar_t *kDefaultBase = L"https://bordertask.infinityfree.io/";
const char    *kMaster = "BORDER TASK|btpkg|2026|launcher|v1";

const wchar_t *kDlls[] = {
    L"libassimp-6.dll", L"libminizip-1.dll", L"zlib1.dll", L"libbz2-1.dll",
    L"libstdc++-6.dll", L"libgcc_s_seh-1.dll", L"libwinpthread-1.dll",
};

enum {
    ID_LIST = 1001, ID_SUMMARY, ID_PATH, ID_BROWSE,
    ID_INSTALL, ID_LAUNCH, ID_PROGRESS, ID_STATUS,
};

const UINT WM_APP_VERSIONS = WM_APP + 1;
const UINT WM_APP_PROGRESS = WM_APP + 2;
const UINT WM_APP_DONE     = WM_APP + 3;
const UINT WM_APP_FAIL     = WM_APP + 4;

struct Version {
    std::wstring name;
    std::wstring date;
    std::wstring summary;
    std::wstring url;
    std::uint64_t size = 0;
    std::string sha;
};

HWND g_hwnd = nullptr;
HWND g_list = nullptr;
HWND g_summary = nullptr;
HWND g_path = nullptr;
HWND g_browse = nullptr;
HWND g_install = nullptr;
HWND g_launch = nullptr;
HWND g_progress = nullptr;
HWND g_status = nullptr;

std::wstring g_base = kDefaultBase;
std::wstring g_installPath;
std::vector<Version> g_versions;
std::mutex g_mutex;
std::wstring g_error;
bool g_busy = false;

std::wstring exeDir() {
    wchar_t buf[MAX_PATH * 2] = {};
    GetModuleFileNameW(nullptr, buf, MAX_PATH * 2);
    std::wstring s(buf);
    const size_t p = s.find_last_of(L"\\/");
    return p == std::wstring::npos ? std::wstring() : s.substr(0, p);
}

std::wstring join(const std::wstring &a, const std::wstring &b) {
    if (a.empty()) return b;
    if (a.back() == L'\\' || a.back() == L'/') return a + b;
    return a + L"\\" + b;
}

std::wstring utf8ToWide(const std::string &s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

std::string sha256Hex(const std::vector<unsigned char> &data);
std::string sha256Hex(const unsigned char *data, size_t len);

std::string sha256Hex(const unsigned char *data, size_t len) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    std::vector<unsigned char> obj;
    unsigned char digest[32] = {};
    DWORD objLen = 0, cb = 0;

    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) return {};
    BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objLen), sizeof(objLen), &cb, 0);
    obj.resize(objLen);
    BCryptCreateHash(alg, &hash, obj.data(), objLen, nullptr, 0, 0);
    BCryptHashData(hash, const_cast<PUCHAR>(data), (ULONG)len, 0);
    BCryptFinishHash(hash, digest, sizeof(digest), 0);
    BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(alg, 0);

    static const char *hex = "0123456789abcdef";
    std::string out;
    out.reserve(64);
    for (unsigned char c : digest) {
        out.push_back(hex[c >> 4]);
        out.push_back(hex[c & 0xF]);
    }
    return out;
}

std::string sha256Hex(const std::vector<unsigned char> &data) {
    return sha256Hex(data.data(), data.size());
}

bool gcmDecrypt(const std::vector<unsigned char> &key,
                const unsigned char *nonce, const unsigned char *aad, size_t aadLen,
                const unsigned char *cipher, size_t cipherLen,
                const unsigned char *tag,
                std::vector<unsigned char> &out) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_KEY_HANDLE keyHandle = nullptr;
    std::vector<unsigned char> keyObj;
    DWORD objLen = 0, cb = 0;

    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_AES_ALGORITHM, nullptr, 0) < 0) return false;
    if (BCryptSetProperty(alg, BCRYPT_CHAINING_MODE,
                          reinterpret_cast<PUCHAR>(const_cast<wchar_t *>(BCRYPT_CHAIN_MODE_GCM)),
                          (ULONG)((wcslen(BCRYPT_CHAIN_MODE_GCM) + 1) * sizeof(wchar_t)), 0) < 0) {
        BCryptCloseAlgorithmProvider(alg, 0);
        return false;
    }
    BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objLen), sizeof(objLen), &cb, 0);
    keyObj.resize(objLen);
    if (BCryptGenerateSymmetricKey(alg, &keyHandle, keyObj.data(), objLen,
                                   const_cast<PUCHAR>(key.data()), (ULONG)key.size(), 0) < 0) {
        BCryptCloseAlgorithmProvider(alg, 0);
        return false;
    }

    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
    BCRYPT_INIT_AUTH_MODE_INFO(info);
    info.pbNonce = const_cast<PUCHAR>(nonce);
    info.cbNonce = 12;
    info.pbAuthData = const_cast<PUCHAR>(aad);
    info.cbAuthData = (ULONG)aadLen;
    info.pbTag = const_cast<PUCHAR>(tag);
    info.cbTag = 16;

    out.resize(cipherLen);
    ULONG outLen = 0;
    const NTSTATUS st = BCryptDecrypt(keyHandle, const_cast<PUCHAR>(cipher), (ULONG)cipherLen,
                                      &info, nullptr, 0, out.data(), (ULONG)out.size(), &outLen, 0);
    BCryptDestroyKey(keyHandle);
    BCryptCloseAlgorithmProvider(alg, 0);
    if (st < 0) return false;
    out.resize(outLen);
    return true;
}

bool httpGet(const std::wstring &url, std::vector<unsigned char> &out, std::wstring &err) {
    out.clear();
    URL_COMPONENTS uc = {};
    uc.dwStructSize = sizeof(uc);
    uc.dwHostNameLength = (DWORD)-1;
    uc.dwUrlPathLength = (DWORD)-1;
    uc.dwExtraInfoLength = (DWORD)-1;
    if (!WinHttpCrackUrl(url.c_str(), (DWORD)url.size(), 0, &uc)) {
        err = L"URL 解析失败";
        return false;
    }
    const std::wstring host(uc.lpszHostName, uc.dwHostNameLength);
    std::wstring path(uc.lpszUrlPath, uc.dwUrlPathLength);
    if (uc.dwExtraInfoLength) path.append(uc.lpszExtraInfo, uc.dwExtraInfoLength);
    const bool https = (uc.nScheme == INTERNET_SCHEME_HTTPS);
    const INTERNET_PORT port = uc.nPort ? uc.nPort : (https ? INTERNET_DEFAULT_HTTPS_PORT : INTERNET_DEFAULT_HTTP_PORT);

    HINTERNET session = WinHttpOpen(L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) BORDER TASK Launcher/1.0",
                                    WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) { err = L"WinHTTP 初始化失败"; return false; }
    WinHttpSetTimeouts(session, 10000, 10000, 20000, 30000);

    HINTERNET connect = WinHttpConnect(session, host.c_str(), port, 0);
    HINTERNET request = connect
        ? WinHttpOpenRequest(connect, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                             WINHTTP_DEFAULT_ACCEPT_TYPES, (https ? WINHTTP_FLAG_SECURE : 0) | WINHTTP_FLAG_REFRESH)
        : nullptr;

    bool ok = false;
    if (request) {
        DWORD decompress = WINHTTP_DECOMPRESSION_FLAG_ALL;
        WinHttpSetOption(request, WINHTTP_OPTION_DECOMPRESSION, &decompress, sizeof(decompress));
        DWORD redirect = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
        WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &redirect, sizeof(redirect));
        WinHttpAddRequestHeaders(request, L"Referer: https://bordertask.infinityfree.io/\r\n",
                                 (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD);
    }
    if (request && WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, nullptr, 0, 0, 0)
        && WinHttpReceiveResponse(request, nullptr)) {
        DWORD status = 0, len = sizeof(status);
        WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &len, WINHTTP_NO_HEADER_INDEX);
        if (status == 200) {
            ok = true;
            for (;;) {
                DWORD avail = 0;
                if (!WinHttpQueryDataAvailable(request, &avail) || avail == 0) break;
                const size_t old = out.size();
                out.resize(old + avail);
                DWORD got = 0;
                if (!WinHttpReadData(request, out.data() + old, avail, &got) || got == 0) {
                    ok = false;
                    break;
                }
                out.resize(old + got);
            }
        } else {
            wchar_t buf[64];
            wsprintfW(buf, L"HTTP %lu", status);
            err = buf;
        }
    } else {
        err = L"网络请求失败";
    }

    if (request) WinHttpCloseHandle(request);
    if (connect) WinHttpCloseHandle(connect);
    WinHttpCloseHandle(session);
    return ok;
}

std::vector<std::wstring> split(const std::wstring &s, wchar_t sep) {
    std::vector<std::wstring> out;
    size_t start = 0;
    for (;;) {
        const size_t p = s.find(sep, start);
        if (p == std::wstring::npos) { out.push_back(s.substr(start)); break; }
        out.push_back(s.substr(start, p - start));
        start = p + 1;
    }
    return out;
}

bool parseManifest(const std::vector<unsigned char> &raw, std::wstring &err) {
    std::string utf8(raw.begin(), raw.end());
    std::wstring text = utf8ToWide(utf8);
    std::vector<Version> list;
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find(L'\n', start);
        if (end == std::wstring::npos) end = text.size();
        std::wstring line = text.substr(start, end - start);
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        start = end + 1;
        if (line.empty() || line[0] == L'#') continue;
        if (line.rfind(L"BTPKG-MANIFEST", 0) == 0 || line.rfind(L"latest ", 0) == 0) continue;

        auto f = split(line, L'|');
        if (f.size() < 6) continue;
        Version v;
        v.name = f[0];
        v.size = _wcstoui64(f[1].c_str(), nullptr, 10);
        v.sha = std::string(f[2].begin(), f[2].end());
        std::wstring path = f[3];
        v.url = (path.rfind(L"http://", 0) == 0 || path.rfind(L"https://", 0) == 0)
                    ? path : (g_base + path);
        v.date = f[4];
        v.summary = f[5];
        list.push_back(std::move(v));
    }
    if (list.empty()) { err = L"版本清单为空"; return false; }
    std::lock_guard<std::mutex> lock(g_mutex);
    g_versions = std::move(list);
    return true;
}

void postError(const std::wstring &msg) {
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_error = msg;
    }
    PostMessageW(g_hwnd, WM_APP_FAIL, 0, 0);
}

void fetchManifestThread() {
    std::vector<unsigned char> data;
    std::wstring err;
    bool ok = httpGet(g_base + L"versions.txt", data, err) && parseManifest(data, err);
    bool fallbackHttp = false;

    // InfinityFree 免费主机的 HTTPS 可能返回验证页而不是文件；
    // 若 HTTPS 拿不到有效清单，自动改用 HTTP（包本身仍是 AES-GCM 加密的）。
    if (!ok && g_base.rfind(L"https://", 0) == 0) {
        g_base = L"http://" + g_base.substr(8);
        data.clear();
        err.clear();
        ok = httpGet(g_base + L"versions.txt", data, err) && parseManifest(data, err);
        fallbackHttp = ok;
    }
    if (!ok) {
        postError(L"获取版本清单失败：" + err);
        return;
    }
    PostMessageW(g_hwnd, WM_APP_VERSIONS, fallbackHttp ? 1 : 0, 0);
}

bool safeRelative(const std::wstring &rel) {
    if (rel.empty()) return false;
    if (rel[0] == L'/' || rel[0] == L'\\' || rel.find(L':') != std::wstring::npos) return false;
    size_t start = 0;
    while (start <= rel.size()) {
        size_t p = rel.find_first_of(L"/\\", start);
        std::wstring part = rel.substr(start, p == std::wstring::npos ? std::wstring::npos : p - start);
        if (part == L"..") return false;
        if (p == std::wstring::npos) break;
        start = p + 1;
    }
    return true;
}

bool makeDirs(const std::wstring &path) {
    std::wstring cur;
    for (size_t i = 0; i < path.size(); ++i) {
        cur.push_back(path[i]);
        if (path[i] == L'\\' || path[i] == L'/') {
            if (cur.size() > 2 && cur.back() == L':') continue;
            CreateDirectoryW(cur.c_str(), nullptr);
        }
    }
    CreateDirectoryW(path.c_str(), nullptr);
    return true;
}

bool writeFile(const std::wstring &path, const std::vector<unsigned char> &data) {
    FILE *f = _wfopen(path.c_str(), L"wb");
    if (!f) return false;
    const bool ok = data.empty() || fwrite(data.data(), 1, data.size(), f) == data.size();
    fclose(f);
    return ok;
}

std::wstring defaultInstallPath() {
    wchar_t buf[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, buf))) {
        return join(join(buf, L"Programs"), L"border_task");
    }
    return join(exeDir(), L"BORDER_TASK");
}

bool downloadPackage(const Version &v, std::vector<unsigned char> &pkg, std::wstring &err) {
    std::vector<std::wstring> urls;
    urls.push_back(v.url);
    if (v.url.rfind(L"http://", 0) == 0) {
        urls.push_back(L"https://" + v.url.substr(7));
    } else if (v.url.rfind(L"https://", 0) == 0) {
        urls.push_back(L"http://" + v.url.substr(8));
    }

    std::wstring last = L"下载失败";
    for (const std::wstring &url : urls) {
        pkg.clear();
        std::wstring e;
        if (!httpGet(url, pkg, e)) {
            last = L"下载失败：" + e;
            continue;
        }
        if (v.size && pkg.size() != v.size) {
            wchar_t buf[512];
            swprintf(buf, 512, L"下载大小与清单不一致（期望 %llu，实际 %llu）",
                     (unsigned long long)v.size, (unsigned long long)pkg.size());
            last = buf;
            std::string head(pkg.begin(), pkg.begin() + (pkg.size() < 256 ? pkg.size() : 256));
            if (head.find("<html") != std::string::npos || head.find("<HTML") != std::string::npos ||
                head.find("aes.js") != std::string::npos) {
                last += L"\n服务器返回的是网页/验证页，不是安装包。";
            }
            continue;
        }
        const std::string hash = sha256Hex(pkg);
        if (!v.sha.empty() && hash != v.sha) {
            last = L"安装包 SHA-256 校验失败";
            continue;
        }
        return true;
    }
    err = last;
    return false;
}

bool installPackage(const Version &v, const std::wstring &target, std::wstring &err) {
    std::vector<unsigned char> pkg;
    if (!downloadPackage(v, pkg, err)) return false;
    PostMessageW(g_hwnd, WM_APP_PROGRESS, 15, 0);

    const std::string hash = sha256Hex(pkg);
    if (!v.sha.empty() && hash != v.sha) { err = L"安装包 SHA-256 校验失败"; return false; }
    PostMessageW(g_hwnd, WM_APP_PROGRESS, 25, 0);

    static const unsigned char magic[8] = { 'B','T','P','K','G','0','1',0 };
    if (pkg.size() < 16 || memcmp(pkg.data(), magic, 8) != 0) { err = L"安装包格式错误"; return false; }
    size_t off = 8;
    auto rd32 = [&](std::uint32_t &x) {
        if (off + 4 > pkg.size()) return false;
        memcpy(&x, pkg.data() + off, 4); off += 4; return true;
    };
    auto rd16 = [&](std::uint16_t &x) {
        if (off + 2 > pkg.size()) return false;
        memcpy(&x, pkg.data() + off, 2); off += 2; return true;
    };
    auto rd64 = [&](std::uint64_t &x) {
        if (off + 8 > pkg.size()) return false;
        memcpy(&x, pkg.data() + off, 8); off += 8; return true;
    };

    std::uint32_t count = 0;
    if (!rd32(count) || count == 0 || count > 100000) { err = L"安装包文件表损坏"; return false; }
    const std::string master = kMaster;
    const std::string keyHex = sha256Hex(reinterpret_cast<const unsigned char *>(master.data()), master.size());
    std::vector<unsigned char> key(32);
    for (int i = 0; i < 32; ++i) {
        auto hex = [](char c) -> int { return c <= '9' ? c - '0' : c - 'a' + 10; };
        key[i] = (unsigned char)((hex(keyHex[i * 2]) << 4) | hex(keyHex[i * 2 + 1]));
    }

    for (std::uint32_t i = 0; i < count; ++i) {
        std::uint16_t pathLen = 0;
        if (!rd16(pathLen) || pathLen == 0 || pathLen > 4096 || off + pathLen > pkg.size()) {
            err = L"安装包路径表损坏"; return false;
        }
        std::string pathUtf8(reinterpret_cast<char *>(pkg.data() + off), pathLen);
        off += pathLen;
        std::uint64_t rawSize = 0, compSize = 0;
        if (!rd64(rawSize) || !rd64(compSize) || rawSize > (256ull << 20) || compSize > (256ull << 20)) {
            err = L"安装包文件大小异常"; return false;
        }
        if (off + 32 + 12 + compSize + 16 > pkg.size()) { err = L"安装包数据截断"; return false; }
        const unsigned char *sha = pkg.data() + off; off += 32;
        const unsigned char *nonce = pkg.data() + off; off += 12;
        const unsigned char *cipher = pkg.data() + off; off += compSize;
        const unsigned char *tag = pkg.data() + off; off += 16;

        std::vector<unsigned char> compressed;
        if (!gcmDecrypt(key, nonce, reinterpret_cast<const unsigned char *>(pathUtf8.data()),
                        pathUtf8.size(), cipher, (size_t)compSize, tag, compressed)) {
            err = L"文件解密失败（密钥或数据损坏）"; return false;
        }
        std::vector<unsigned char> raw((size_t)rawSize);
        uLongf outLen = (uLongf)raw.size();
        if (uncompress(raw.data(), &outLen, compressed.data(), (uLong)compressed.size()) != Z_OK || outLen != rawSize) {
            err = L"文件解压失败"; return false;
        }
        std::string calc = sha256Hex(raw);
        std::string expect(reinterpret_cast<const char *>(sha), 32);
        char expectHex[65] = {};
        for (int k = 0; k < 32; ++k) sprintf(expectHex + k * 2, "%02x", (unsigned char)expect[k]);
        if (calc != expectHex) { err = L"文件 SHA-256 校验失败：" + utf8ToWide(pathUtf8); return false; }

        std::wstring rel = utf8ToWide(pathUtf8);
        for (wchar_t &c : rel) if (c == L'/') c = L'\\';
        if (!safeRelative(rel)) { err = L"安装包包含非法路径"; return false; }
        const std::wstring full = join(target, rel);
        makeDirs(full.substr(0, full.find_last_of(L"\\/")));
        if (!writeFile(full, raw)) { err = L"写入失败：" + full; return false; }

        PostMessageW(g_hwnd, WM_APP_PROGRESS, 25 + (int)(50.0 * (i + 1) / count), 0);
    }

    // 运行期 DLL 由启动器携带，安装时复制到 bin/
    const std::wstring srcDir = exeDir();
    const std::wstring binDir = join(target, L"bin");
    makeDirs(binDir);
    for (const wchar_t *dll : kDlls) {
        const std::wstring src = join(srcDir, dll);
        const std::wstring dst = join(binDir, dll);
        if (!CopyFileW(src.c_str(), dst.c_str(), FALSE)) {
            err = L"复制运行组件失败：" + std::wstring(dll);
            return false;
        }
    }
    PostMessageW(g_hwnd, WM_APP_PROGRESS, 100, 0);
    return true;
}

void installThread(Version v, std::wstring target) {
    std::wstring err;
    if (!installPackage(v, target, err)) {
        postError(err);
        return;
    }
    PostMessageW(g_hwnd, WM_APP_DONE, 0, 0);
}

void updateSummary() {
    const int sel = (int)SendMessageW(g_list, LB_GETCURSEL, 0, 0);
    Version v;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (sel < 0 || sel >= (int)g_versions.size()) {
            SetWindowTextW(g_summary, L"请选择一个版本。");
            return;
        }
        v = g_versions[sel];
    }
    wchar_t buf[512];
    swprintf(buf, 512, L"%ls    %ls    %.2f MB\r\n%ls", v.name.c_str(), v.date.c_str(),
             v.size / 1024.0 / 1024.0, v.summary.c_str());
    SetWindowTextW(g_summary, buf);
}

void populateVersions(bool httpFallback) {
    SendMessageW(g_list, LB_RESETCONTENT, 0, 0);
    std::vector<Version> versions;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        versions = g_versions;
    }
    for (const Version &v : versions) {
        wchar_t line[256];
        swprintf(line, 256, L"%ls    %ls    %.2f MB", v.name.c_str(), v.date.c_str(),
                 v.size / 1024.0 / 1024.0);
        SendMessageW(g_list, LB_ADDSTRING, 0, (LPARAM)line);
    }
    if (!versions.empty()) {
        SendMessageW(g_list, LB_SETCURSEL, (WPARAM)versions.size() - 1, 0);
    }
    EnableWindow(g_list, TRUE);
    EnableWindow(g_install, TRUE);
    SetWindowTextW(g_status, httpFallback
        ? L"版本列表已加载（HTTPS 不可用，已回退 HTTP）。"
        : L"版本列表已加载，选择版本后点“下载并安装”。");
    updateSummary();
}

void createControls(HWND hwnd) {
    HINSTANCE h = GetModuleHandleW(nullptr);
    g_list = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"",
                             WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY,
                             24, 64, 700, 190, hwnd, (HMENU)ID_LIST, h, nullptr);
    g_summary = CreateWindowExW(WS_EX_CLIENTEDGE, L"STATIC", L"正在获取版本列表...",
                                WS_CHILD | WS_VISIBLE | SS_LEFT,
                                24, 266, 700, 56, hwnd, (HMENU)ID_SUMMARY, h, nullptr);
    g_path = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                             WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                             24, 338, 560, 28, hwnd, (HMENU)ID_PATH, h, nullptr);
    g_browse = CreateWindowExW(0, L"BUTTON", L"浏览...",
                               WS_CHILD | WS_VISIBLE,
                               594, 338, 130, 28, hwnd, (HMENU)ID_BROWSE, h, nullptr);
    g_install = CreateWindowExW(0, L"BUTTON", L"下载并安装",
                                WS_CHILD | WS_VISIBLE | WS_DISABLED,
                                24, 382, 220, 36, hwnd, (HMENU)ID_INSTALL, h, nullptr);
    g_launch = CreateWindowExW(0, L"BUTTON", L"启动游戏",
                               WS_CHILD | WS_VISIBLE | WS_DISABLED,
                               258, 382, 180, 36, hwnd, (HMENU)ID_LAUNCH, h, nullptr);
    g_progress = CreateWindowExW(0, PROGRESS_CLASSW, L"",
                                 WS_CHILD | WS_VISIBLE,
                                 24, 432, 700, 18, hwnd, (HMENU)ID_PROGRESS, h, nullptr);
    g_status = CreateWindowExW(0, L"STATIC", L"正在获取版本列表...",
                               WS_CHILD | WS_VISIBLE | SS_LEFT,
                               24, 462, 700, 48, hwnd, (HMENU)ID_STATUS, h, nullptr);

    NONCLIENTMETRICSW ncm = {};
    ncm.cbSize = sizeof(ncm);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    HFONT font = CreateFontIndirectW(&ncm.lfMessageFont);
    for (HWND w : { g_list, g_summary, g_path, g_browse, g_install, g_launch, g_status }) {
        SendMessageW(w, WM_SETFONT, (WPARAM)font, TRUE);
    }
    SendMessageW(g_progress, PBM_SETRANGE, 0, MAKELPARAM(0, 100));
    SendMessageW(g_progress, PBM_SETPOS, 0, 0);
}

void browseFolder(HWND hwnd) {
    BROWSEINFOW bi = {};
    bi.hwndOwner = hwnd;
    bi.lpszTitle = L"选择 BORDER TASK 安装目录";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    if (!pidl) return;
    wchar_t path[MAX_PATH] = {};
    if (SHGetPathFromIDListW(pidl, path)) SetWindowTextW(g_path, path);
    CoTaskMemFree(pidl);
}

void startInstall() {
    if (g_busy) return;
    const int sel = (int)SendMessageW(g_list, LB_GETCURSEL, 0, 0);
    if (sel < 0 || sel >= (int)g_versions.size()) return;
    wchar_t path[MAX_PATH * 2] = {};
    GetWindowTextW(g_path, path, MAX_PATH * 2);
    if (!path[0]) { SetWindowTextW(g_status, L"请先选择安装目录。"); return; }

    Version v;
    { std::lock_guard<std::mutex> lock(g_mutex); v = g_versions[sel]; }
    g_busy = true;
    EnableWindow(g_install, FALSE);
    EnableWindow(g_launch, FALSE);
    SendMessageW(g_progress, PBM_SETPOS, 0, 0);
    SetWindowTextW(g_status, L"正在下载安装包...");
    std::thread([v, target = std::wstring(path)] { installThread(v, target); }).detach();
}

LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE:
        g_hwnd = hwnd;
        createControls(hwnd);
        SetWindowTextW(g_path, defaultInstallPath().c_str());
        std::thread(fetchManifestThread).detach();
        return 0;

    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_BROWSE: browseFolder(hwnd); return 0;
        case ID_INSTALL: startInstall(); return 0;
        case ID_LAUNCH: {
            wchar_t path[MAX_PATH * 2] = {};
            GetWindowTextW(g_path, path, MAX_PATH * 2);
            const std::wstring exe = join(join(path, L"bin"), L"border_task.exe");
            ShellExecuteW(hwnd, L"open", exe.c_str(), nullptr, join(path, L"bin").c_str(), SW_SHOWNORMAL);
            return 0;
        }
        case ID_LIST:
            if (HIWORD(wp) == LBN_SELCHANGE) updateSummary();
            return 0;
        }
        return 0;

    case WM_APP_VERSIONS:
        populateVersions(wp != 0);
        return 0;

    case WM_APP_PROGRESS:
        SendMessageW(g_progress, PBM_SETPOS, wp, 0);
        return 0;

    case WM_APP_DONE:
        g_busy = false;
        EnableWindow(g_install, TRUE);
        EnableWindow(g_launch, TRUE);
        SetWindowTextW(g_status, L"安装完成，可以启动游戏。");
        MessageBoxW(hwnd, L"安装完成。\n\n如果 Windows 提示未知发布者，请选择“仍要运行”。",
                    L"BORDER TASK", MB_OK | MB_ICONINFORMATION);
        return 0;

    case WM_APP_FAIL: {
        g_busy = false;
        EnableWindow(g_install, TRUE);
        std::wstring err;
        { std::lock_guard<std::mutex> lock(g_mutex); err = g_error; }
        SetWindowTextW(g_status, err.c_str());
        MessageBoxW(hwnd, err.c_str(), L"安装失败", MB_OK | MB_ICONERROR);
        return 0;
    }

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool selftest(const std::wstring &base, const std::wstring &outPath) {
    g_base = base;
    std::vector<unsigned char> data;
    std::wstring err;
    bool ok = httpGet(g_base + L"versions.txt", data, err) && parseManifest(data, err);
    if (!ok && g_base.rfind(L"https://", 0) == 0) {
        g_base = L"http://" + g_base.substr(8);
        data.clear();
        err.clear();
        ok = httpGet(g_base + L"versions.txt", data, err) && parseManifest(data, err);
    }
    if (!ok) {
        FILE *f = _wfopen(outPath.c_str(), L"wb");
        if (f) { fwprintf(f, L"FAIL manifest %ls\n", err.c_str()); fclose(f); }
        return false;
    }
    FILE *f = _wfopen(outPath.c_str(), L"wb");
    if (!f) return false;
    fwprintf(f, L"OK %zu versions\n", g_versions.size());
    for (const Version &v : g_versions) fwprintf(f, L"%ls %llu %ls\n", v.name.c_str(), v.size, v.url.c_str());

    // 额外验证：下载第一个包、解密、解压到 outPath + ".dir"
    const std::wstring target = outPath + L".dir";
    std::wstring ierr;
    const bool installed = installPackage(g_versions.back(), target, ierr);
    fwprintf(f, installed ? L"INSTALL OK %ls\n" : L"INSTALL FAIL %ls\n", installed ? target.c_str() : ierr.c_str());
    fclose(f);
    return installed;
}

} // namespace

int WINAPI wWinMain(HINSTANCE hinst, HINSTANCE, LPWSTR, int) {
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::wstring base = kDefaultBase;
    std::wstring selftestPath;
    for (int i = 1; i < argc; ++i) {
        if (wcscmp(argv[i], L"--base") == 0 && i + 1 < argc) base = argv[++i];
        else if (wcscmp(argv[i], L"--selftest") == 0 && i + 1 < argc) selftestPath = argv[++i];
    }
    if (!base.empty() && base.back() != L'/') base.push_back(L'/');
    g_base = base;
    if (!selftestPath.empty()) {
        const bool ok = selftest(base, selftestPath);
        LocalFree(argv);
        return ok ? 0 : 1;
    }

    SetProcessDPIAware();
    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = wndProc;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = L"BORDER_TASK_LAUNCHER";
    RegisterClassExW(&wc);

    RECT rc = { 0, 0, 760, 560 };
    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"BORDER TASK 启动器",
                                WS_OVERLAPPEDWINDOW & ~WS_MAXIMIZEBOX & ~WS_THICKFRAME,
                                CW_USEDEFAULT, CW_USEDEFAULT,
                                rc.right - rc.left, rc.bottom - rc.top,
                                nullptr, nullptr, hinst, nullptr);
    if (!hwnd) return 1;
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    LocalFree(argv);
    return 0;
}
