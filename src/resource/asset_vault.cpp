// ============================================================================
//  asset_vault.cpp — .bta（AES-256-GCM）读取与内存解密
// ============================================================================
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "asset_vault.h"
#include "../core/log.h"
#include "../core/paths.h"

#include <windows.h>
#include <bcrypt.h>

#include <cstdint>
#include <cstring>
#include <vector>

namespace bt {
namespace vault {
namespace {

// 与 tools/packager/encrypt_assets.py 的 ASSET_KEY 保持一致：
// SHA-256("BORDER TASK|asset|2026|v1")
const unsigned char kAssetKey[32] = {
    0x53, 0x7e, 0xa8, 0xe5, 0x5f, 0x5c, 0x33, 0x8f,
    0x53, 0xb0, 0x35, 0xde, 0xde, 0x83, 0xc0, 0xc3,
    0x8b, 0xa3, 0x5c, 0x1a, 0x2f, 0xc7, 0xd8, 0xce,
    0xe2, 0x06, 0x38, 0x74, 0x60, 0x1d, 0x57, 0xaf,
};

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

bool decrypt(const std::string &logicalPath,
             const std::vector<unsigned char> &blob,
             std::vector<unsigned char> &out) {
    // 布局：magic[4] u32 version u64 plainSize nonce[12] ciphertext[plainSize+16]
    constexpr size_t kHeader = 28;
    if (blob.size() < kHeader + 16 || std::memcmp(blob.data(), "BTA1", 4) != 0) {
        BT_ERR("vault: bad header: %s", logicalPath.c_str());
        return false;
    }

    std::uint32_t version = 0;
    std::uint64_t plainSize = 0;
    std::memcpy(&version, blob.data() + 4, 4);
    std::memcpy(&plainSize, blob.data() + 8, 8);
    if (version != 1 || plainSize > (256ull << 20) ||
        blob.size() != kHeader + static_cast<size_t>(plainSize) + 16) {
        BT_ERR("vault: bad size/version: %s", logicalPath.c_str());
        return false;
    }

    const unsigned char *nonce = blob.data() + 16;
    const unsigned char *cipher = blob.data() + kHeader;
    const unsigned char *tag = cipher + plainSize;

    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_KEY_HANDLE key = nullptr;
    std::vector<unsigned char> keyObj;
    DWORD objLen = 0, cb = 0;

    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_AES_ALGORITHM, nullptr, 0) < 0) {
        BT_ERR("vault: BCryptOpenAlgorithmProvider failed");
        return false;
    }
    if (BCryptSetProperty(alg, BCRYPT_CHAINING_MODE,
                          reinterpret_cast<PUCHAR>(const_cast<wchar_t *>(BCRYPT_CHAIN_MODE_GCM)),
                          static_cast<ULONG>((wcslen(BCRYPT_CHAIN_MODE_GCM) + 1) * sizeof(wchar_t)), 0) < 0) {
        BCryptCloseAlgorithmProvider(alg, 0);
        BT_ERR("vault: BCryptSetProperty(GCM) failed");
        return false;
    }
    BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objLen), sizeof(objLen), &cb, 0);
    keyObj.resize(objLen);
    if (BCryptGenerateSymmetricKey(alg, &key, keyObj.data(), objLen,
                                   const_cast<PUCHAR>(kAssetKey), sizeof(kAssetKey), 0) < 0) {
        BCryptCloseAlgorithmProvider(alg, 0);
        BT_ERR("vault: BCryptGenerateSymmetricKey failed");
        return false;
    }

    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
    BCRYPT_INIT_AUTH_MODE_INFO(info);
    info.pbNonce = const_cast<PUCHAR>(nonce);
    info.cbNonce = 12;
    info.pbAuthData = reinterpret_cast<PUCHAR>(const_cast<char *>(logicalPath.data()));
    info.cbAuthData = static_cast<ULONG>(logicalPath.size());
    info.pbTag = const_cast<PUCHAR>(tag);
    info.cbTag = 16;

    out.resize(static_cast<size_t>(plainSize));
    ULONG outLen = 0;
    const NTSTATUS st = BCryptDecrypt(key, const_cast<PUCHAR>(cipher), static_cast<ULONG>(plainSize),
                                      &info, nullptr, 0, out.data(), static_cast<ULONG>(out.size()),
                                      &outLen, 0);
    BCryptDestroyKey(key);
    BCryptCloseAlgorithmProvider(alg, 0);

    if (st < 0 || outLen != plainSize) {
        BT_ERR("vault: AES-GCM decrypt failed: %s", logicalPath.c_str());
        out.clear();
        return false;
    }
    return true;
}

} // namespace

bool read(const std::string &logicalPath, std::vector<unsigned char> &out) {
    out.clear();

    const std::string encPath = paths::resolveAsset(logicalPath + ".bta");
    if (paths::fileExists(encPath)) {
        std::vector<unsigned char> blob;
        if (!readFile(encPath, blob)) {
            BT_ERR("vault: cannot read encrypted asset: %s", encPath.c_str());
            return false;
        }
        return decrypt(logicalPath, blob, out);
    }

    // 开发回退：发布包里不会同时存在明文；这里方便直接改 assets 调试。
    const std::string plainPath = paths::resolveAsset(logicalPath);
    if (paths::fileExists(plainPath)) {
        if (!readFile(plainPath, out)) {
            BT_ERR("vault: cannot read plain asset: %s", plainPath.c_str());
            return false;
        }
        BT_INFO("vault: DEV plain asset: %s", logicalPath.c_str());
        return true;
    }

    BT_ERR("vault: asset missing (neither .bta nor plain): %s", logicalPath.c_str());
    return false;
}

} // namespace vault
} // namespace bt
