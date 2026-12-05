// ============================================================================
//  asset_vault.cpp — 资源文件读取（明文，无加解密）
// ============================================================================
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "asset_vault.h"
#include "../core/log.h"
#include "../core/paths.h"

#include <windows.h>

#include <vector>

namespace bt {
namespace vault {
namespace {

bool readFile(const std::string &path, std::vector<unsigned char> &out) {
    out.clear();
    HANDLE h = CreateFileW(paths::toWide(path).c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;

    LARGE_INTEGER size{};
    if (!GetFileSizeEx(h, &size) || size.QuadPart < 0 || size.QuadPart > (512ll << 20)) {
        CloseHandle(h);
        return false;
    }
    out.resize(static_cast<size_t>(size.QuadPart));

    size_t done = 0;
    while (done < out.size()) {
        DWORD got = 0;
        const DWORD want = static_cast<DWORD>(
            (out.size() - done) > 0x7fffffff ? 0x7fffffff : (out.size() - done));
        if (!ReadFile(h, out.data() + done, want, &got, nullptr) || got == 0) {
            CloseHandle(h);
            out.clear();
            return false;
        }
        done += got;
    }
    CloseHandle(h);
    return true;
}

} // namespace

bool read(const std::string &logicalPath, std::vector<unsigned char> &out) {
    out.clear();

    const std::string plainPath = paths::resolveAsset(logicalPath);
    if (paths::fileExists(plainPath)) {
        if (!readFile(plainPath, out)) {
            BT_ERR("vault: cannot read asset: %s", plainPath.c_str());
            return false;
        }
        return true;
    }

    BT_ERR("vault: asset missing: %s", logicalPath.c_str());
    return false;
}

} // namespace vault
} // namespace bt
