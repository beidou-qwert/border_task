// ============================================================================
//  image_loader.h — 贴图解码
//
//  用 Windows 自带的 GDI+ 解码 JPG / PNG / BMP / GIF / TIFF。
//  gdiplus.dll 是系统组件（各版本 Windows 都带），不需要额外分发 DLL，
//  也不需要引入 stb_image 之类的第三方源码。
//  注意：GDI+ 不支持 EXR —— Poly Haven 的法线/粗糙度贴图是 EXR，
//  用不上就先用漫反射贴图 + 光照近似（详见 docs 里的资产说明）。
// ============================================================================
#pragma once
#include <string>
#include <vector>

namespace bt {

struct ImageData {
    int width  = 0;
    int height = 0;
    std::vector<unsigned char> rgba;   // 每像素 4 字节，行优先，原点在左上

    bool ok() const {
        return width > 0 && height > 0 &&
               rgba.size() == static_cast<size_t>(width) * static_cast<size_t>(height) * 4u;
    }
};

bool loadImage(const std::string &path, ImageData &out);

// 从内存解码（用于落盘加密贴图；logicalName 只用于日志）
bool loadImageFromMemory(const std::string &logicalName,
                         const std::vector<unsigned char> &data,
                         ImageData &out);

} // namespace bt
