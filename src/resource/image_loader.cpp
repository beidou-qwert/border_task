// ============================================================================
//  image_loader.cpp — 基于 GDI+ 的图片解码实现
// ============================================================================
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "image_loader.h"
#include "../core/log.h"
#include "../core/paths.h"

#include <windows.h>
#include <gdiplus.h>
#include <shlwapi.h>

#include <cstddef>
#include <limits>

namespace bt {

namespace {

ULONG_PTR g_token = 0;
int       g_refs  = 0;

bool gpAcquire() {
    if (g_refs > 0) { ++g_refs; return true; }
    Gdiplus::GdiplusStartupInput input;
    if (Gdiplus::GdiplusStartup(&g_token, &input, nullptr) != Gdiplus::Ok) {
        g_token = 0;
        return false;
    }
    g_refs = 1;
    return true;
}

void gpRelease() {
    if (g_refs > 0 && --g_refs == 0 && g_token) {
        Gdiplus::GdiplusShutdown(g_token);
        g_token = 0;
    }
}

bool decodeBitmap(Gdiplus::Bitmap &src, ImageData &out) {
    if (src.GetLastStatus() != Gdiplus::Ok) return false;

    const int w = static_cast<int>(src.GetWidth());
    const int h = static_cast<int>(src.GetHeight());
    if (w <= 0 || h <= 0) return false;

    // 统一转成 32bpp ARGB 再取像素，省得处理各种源格式（索引色、16 位……）
    Gdiplus::Bitmap dst(w, h, PixelFormat32bppARGB);
    if (dst.GetLastStatus() != Gdiplus::Ok) return false;

    Gdiplus::Graphics g(&dst);
    g.DrawImage(&src, 0, 0, w, h);

    Gdiplus::Rect rc(0, 0, w, h);
    Gdiplus::BitmapData bd;
    if (dst.LockBits(&rc, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &bd) != Gdiplus::Ok)
        return false;

    out.width  = w;
    out.height = h;
    out.rgba.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);

    const unsigned char *base = static_cast<const unsigned char *>(bd.Scan0);
    for (int y = 0; y < h; ++y) {
        // Stride 可能为负（自底向上的位图），这里统一还原成自顶向下
        const ptrdiff_t off = (bd.Stride >= 0)
            ? static_cast<ptrdiff_t>(y) * bd.Stride
            : static_cast<ptrdiff_t>(h - 1 - y) * (-static_cast<ptrdiff_t>(bd.Stride));
        const unsigned char *row = base + off;
        unsigned char *dstRow = out.rgba.data() +
            static_cast<size_t>(y) * static_cast<size_t>(w) * 4u;
        for (int x = 0; x < w; ++x) {
            // GDI+ 的 32bppARGB 在内存里是 BGRA（小端），转成 RGBA
            dstRow[x * 4 + 0] = row[x * 4 + 2];
            dstRow[x * 4 + 1] = row[x * 4 + 1];
            dstRow[x * 4 + 2] = row[x * 4 + 0];
            dstRow[x * 4 + 3] = row[x * 4 + 3];
        }
    }
    dst.UnlockBits(&bd);
    return true;
}

} // namespace

bool loadImage(const std::string &path, ImageData &out) {
    out = ImageData{};

    if (!paths::fileExists(path)) {
        BT_ERR("image: file not found: %s", path.c_str());
        return false;
    }
    if (!gpAcquire()) {
        BT_ERR("image: GdiplusStartup failed");
        return false;
    }

    bool ok = false;
    {
        const std::wstring wpath = paths::toWide(path);
        Gdiplus::Bitmap src(wpath.c_str(), FALSE);
        ok = decodeBitmap(src, out);
    }
    gpRelease();

    if (!ok) {
        BT_ERR("image: decode failed: %s", path.c_str());
        return false;
    }
    BT_INFO("image '%s': %dx%d RGBA", path.c_str(), out.width, out.height);
    return true;
}

bool loadImageFromMemory(const std::string &logicalName,
                         const std::vector<unsigned char> &data,
                         ImageData &out) {
    out = ImageData{};

    if (data.empty() || data.size() > std::numeric_limits<UINT>::max()) {
        BT_ERR("image: invalid memory asset: %s", logicalName.c_str());
        return false;
    }
    if (!gpAcquire()) {
        BT_ERR("image: GdiplusStartup failed");
        return false;
    }

    bool ok = false;
    IStream *stream = SHCreateMemStream(data.data(), static_cast<UINT>(data.size()));
    if (stream) {
        {
            Gdiplus::Bitmap src(stream, FALSE);
            ok = decodeBitmap(src, out);
        }
        stream->Release();
    }
    gpRelease();

    if (!ok) {
        BT_ERR("image: decode from memory failed: %s", logicalName.c_str());
        return false;
    }
    BT_INFO("image '%s': %dx%d RGBA (memory)", logicalName.c_str(), out.width, out.height);
    return true;
}

} // namespace bt
