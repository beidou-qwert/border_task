// ============================================================================
//  font.h — 自研字形图集（GDI 栅格化 → OpenGL 纹理）
//
//  为什么这么做（《技术架构设计文档》三、技术栈「渲染层自研」）：
//    - 不引入 FreeType / stb_truetype 等第三方字形库
//    - Windows 自带的 GDI 已经在系统里，用它在启动时把字形栅格化成位图，
//      再上传为一张图集纹理，运行期只做纹理采样 —— 零新增依赖，且支持中文
//
//  图集布局：
//    1024 x 1024，切成 cellW x cellH 的小格
//    cell 0 保留为「纯白块」，供 UI 画纯色矩形时复用同一套着色器
//    ASCII 可打印区在 init 时预生成；中文等按需栅格化（首次用到才画）
//
//  坐标约定：字形记录的是「相对基线原点」的偏移，
//    绘制时把 (penX + ox, baselineY + oy) 作为位图左上角即可，无需再算 ascent。
// ============================================================================
#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace bt {

class Font {
public:
    struct Glyph {
        float u0 = 0.0f, v0 = 0.0f, u1 = 0.0f, v1 = 0.0f;  // 图集 UV
        float ox = 0.0f, oy = 0.0f;                        // 相对基线原点的偏移（像素）
        float w  = 0.0f, h  = 0.0f;                        // 位图尺寸（像素）
        float advance = 0.0f;                              // 前进量（像素）
    };

    // pixelHeight：字号像素高（建议 18 ~ 32）
    // pixelated  ：像素模式 —— 关闭 GDI 抗锯齿，图集改用 GL_NEAREST 采样。
    //              此时字号应取「点阵档位」（16 / 24），再靠整数倍放大使用，
    //              得到的是硬边像素字，而不是被插值糊掉的放大字。
    bool init(int pixelHeight, bool pixelated = false);
    void shutdown();

    bool pixelated() const { return m_pixelated; }

    int lineHeight()  const { return m_lineHeight; }
    int ascent()      const { return m_ascent; }
    int pixelHeight() const { return m_pixelHeight; }

    unsigned int texture() const { return m_tex; }
    float whiteU() const { return m_whiteU; }
    float whiteV() const { return m_whiteV; }

    // 取字形；首次调用会即时栅格化并写入图集。码点无字形时返回空指针。
    const Glyph *glyph(uint32_t codepoint);

    // 文本宽度（像素）
    float textWidth(const char *utf8);
    float textWidth(const std::string &utf8) { return textWidth(utf8.c_str()); }

    // UTF-8 解码：从 s[i] 起读一个码点并前移 i；非法序列返回 U+FFFD
    static uint32_t nextCodepoint(const char *s, int &i);

private:
    bool  createAtlas();
    bool  createGdiResources();
    int   allocCell();
    const Glyph *rasterize(uint32_t codepoint);

    unsigned  int m_tex = 0;
    bool  m_pixelated = false;
    int m_atlasW = 0, m_atlasH = 0;
    int m_cellW  = 0, m_cellH  = 0;
    int m_cols   = 0, m_rows   = 0;
    int m_nextCell = 1;                       // 0 号留给纯白块
    int m_pixelHeight = 0;
    int m_ascent = 0;
    int m_lineHeight = 0;
    int m_baseline = 0;                       // 基线在格内的纵坐标
    float m_whiteU = 0.0f, m_whiteV = 0.0f;

    std::unordered_map<uint32_t, Glyph> m_glyphs;

    // GDI 资源（仅栅格化期间使用，不参与渲染）
    void *m_dc    = nullptr;   // HDC
    void *m_bitmap = nullptr;  // HBITMAP
    void *m_font  = nullptr;   // HFONT
    void *m_oldBitmap = nullptr;
    void *m_oldFont   = nullptr;
    unsigned char *m_bits = nullptr;   // DIB 像素（BGRA，自上而下）

    std::vector<unsigned char> m_upload;   // glTexSubImage2D 用的暂存
};

} // namespace bt
