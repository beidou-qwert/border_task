// ============================================================================
//  font.cpp — 字形图集实现（GDI 栅格化 → GL 纹理）
//
//  踩过的三个坑（改之前别动这几行）：
//    1) TextOut 默认对齐是 TA_LEFT | TA_TOP，y 是「字符格顶部」而不是基线；
//       必须显式 SetTextAlign(TA_BASELINE)，否则字形会整体下移并溢出格子被裁掉。
//    2) 不能用单一通道当覆盖率。系统开启 ClearType 时 GDI 会做亚像素渲染，
//       笔画能量分散在 R/G/B 上，只取 R 会把竖笔拆成断续的浅影；
//       取 max(R,G,B) 才能还原成完整的一层灰度遮罩。
//    3) 格子必须比字号大一圈（下面 kPad），否则大字号（标题）会被裁边。
//    4) 像素模式（init 第二参数）走另一条路：NONANTIALIASED_QUALITY + 不强制
//       TrueType + 图集 NEAREST。字号要取点阵档位（16 / 24），再按整数倍放大；
//       用非整数倍或开抗锯齿，点阵会被插值糊掉，就不是像素字了。
// ============================================================================
#include "font.h"
#include "gl_api.h"
#include "../core/log.h"

#include <windows.h>
#include <cstring>
#include <cwchar>

#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif

namespace bt {

namespace {

// 候选字体：优先微软雅黑（中英文都好看），回退黑体 / 宋体
const wchar_t *kFontFaces[] = {
    L"Microsoft YaHei UI",
    L"Microsoft YaHei",
    L"SimHei",
    L"SimSun",
};

// 像素字体的候选：宋体在小字号下自带内嵌点阵位图，关掉抗锯齿后就是硬边像素字
// —— 也就是中文老游戏里最常见的那套字形。按「像素质感」优先级回退。
const wchar_t *kPixelFontFaces[] = {
    L"SimSun",
    L"NSimSun",
    L"MS Gothic",
    L"SimHei",
    L"Microsoft YaHei",
};

const int kAtlasSize = 1024;
const int kPad       = 16;     // 格子比字号多出的余量（上下各 kPad/2）

// 用「这个字体到底画不画得出中文」来判定候选是否可用。
// 不要改成比对字体名：中文系统上 GetTextFaceW 返回的是本地化名（「宋体」而不是
// "SimSun"），按名字比会把好字体全判成不合格，最后退到缺简体字形的日文字体上，
// 界面里就会出现一片豆腐块。
bool canRenderCjk(HDC dc) {
    static const wchar_t *kProbe =
        L"单人游戏设置亮度音量完成退出更多项版权所有保留";
    const int n = static_cast<int>(std::wcslen(kProbe));
    WORD idx[64] = {};
    if (GetGlyphIndicesW(dc, kProbe, n, idx, 0x0001 /* GGI_MARK_NONEXISTING_GLYPHS */)
        == GDI_ERROR) {
        return false;
    }
    for (int i = 0; i < n; ++i) {
        if (idx[i] == 0xFFFF) return false;
    }
    return true;
}

} // namespace

// ---------------------------------------------------------------------------
//  生命周期
// ---------------------------------------------------------------------------
bool Font::init(int pixelHeight, bool pixelated) {
    if (pixelHeight < 8)  pixelHeight = 8;
    if (pixelHeight > 48) pixelHeight = 48;
    m_pixelHeight = pixelHeight;
    m_pixelated   = pixelated;

    m_atlasW  = m_atlasH = kAtlasSize;
    m_cellW   = m_cellH  = pixelHeight + kPad;
    m_cols    = m_atlasW / m_cellW;
    m_rows    = m_atlasH / m_cellH;

    if (!createGdiResources()) return false;
    if (!createAtlas()) return false;

    // cell 0 = 纯白块，UI 画纯色矩形时复用它，省掉第二套着色器
    for (int y = 0; y < m_cellH; ++y) {
        unsigned char *row = m_bits + static_cast<size_t>(y) * m_atlasW * 4;
        std::memset(row, 0xFF, static_cast<size_t>(m_cellW) * 4);
    }
    m_whiteU = (m_cellW * 0.5f) / static_cast<float>(m_atlasW);
    m_whiteV = (m_cellH * 0.5f) / static_cast<float>(m_atlasH);
    m_nextCell = 1;

    // 整张图集首次上传
    m_upload.resize(static_cast<size_t>(m_atlasW) * m_atlasH * 4);
    for (int y = 0; y < m_atlasH; ++y) {
        for (int x = 0; x < m_atlasW; ++x) {
            const unsigned char *src = m_bits + (static_cast<size_t>(y) * m_atlasW + x) * 4;
            unsigned char *dst = m_upload.data() + (static_cast<size_t>(y) * m_atlasW + x) * 4;
            const unsigned char m = (src[0] > src[1]) ? ((src[0] > src[2]) ? src[0] : src[2])
                                                      : ((src[1] > src[2]) ? src[1] : src[2]);
            dst[0] = 255; dst[1] = 255; dst[2] = 255;
            dst[3] = m;                        // 遮罩放 alpha 通道
        }
    }

    glGenTextures(1, &m_tex);
    glBindTexture(GL_TEXTURE_2D, m_tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    // 像素模式必须 NEAREST：放大时要的是硬边方格，插值会把点阵糊成一片灰
    const GLint filter = m_pixelated ? GL_NEAREST : GL_LINEAR;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, m_atlasW, m_atlasH, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, m_upload.data());
    glBindTexture(GL_TEXTURE_2D, 0);

    m_upload.clear();
    m_upload.shrink_to_fit();

    // 预生成 ASCII 可打印区（界面里的英文 / 数字 / 标点全在这里）
    for (uint32_t cp = 32; cp < 127; ++cp) rasterize(cp);

    BT_INFO("font ready: %d px, atlas %dx%d, cell %d, cells %d, baseline %d",
            m_pixelHeight, m_atlasW, m_atlasH, m_cellW, m_cols * m_rows, m_baseline);
    return true;
}

void Font::shutdown() {
    if (m_tex) { glDeleteTextures(1, &m_tex); m_tex = 0; }
    if (m_dc && m_oldBitmap) SelectObject(static_cast<HDC>(m_dc), static_cast<HGDIOBJ>(m_oldBitmap));
    if (m_dc && m_oldFont)   SelectObject(static_cast<HDC>(m_dc), static_cast<HGDIOBJ>(m_oldFont));
    if (m_bitmap) { DeleteObject(static_cast<HGDIOBJ>(m_bitmap)); m_bitmap = nullptr; }
    if (m_font)   { DeleteObject(static_cast<HGDIOBJ>(m_font));   m_font   = nullptr; }
    if (m_dc)     { DeleteDC(static_cast<HDC>(m_dc));             m_dc     = nullptr; }
    m_bits = nullptr;
    m_glyphs.clear();
}

bool Font::createGdiResources() {
    HDC screen = GetDC(nullptr);
    HDC dc = CreateCompatibleDC(screen);
    ReleaseDC(nullptr, screen);
    if (!dc) {
        BT_ERR("font: CreateCompatibleDC failed");
        return false;
    }
    m_dc = dc;

    BITMAPINFO bi = {};
    bi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth       = m_atlasW;
    bi.bmiHeader.biHeight      = -m_atlasH;      // 负值 = 自上而下
    bi.bmiHeader.biPlanes      = 1;
    bi.bmiHeader.biBitCount    = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    void *bits = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp || !bits) {
        BT_ERR("font: CreateDIBSection failed");
        return false;
    }
    m_bitmap = bmp;
    m_bits   = static_cast<unsigned char *>(bits);
    std::memset(m_bits, 0, static_cast<size_t>(m_atlasW) * m_atlasH * 4);
    m_oldBitmap = SelectObject(dc, bmp);

    // 候选字体表与栅格化质量开关
    const wchar_t *const *faces = m_pixelated ? kPixelFontFaces : kFontFaces;
    const int faceCount = m_pixelated
        ? static_cast<int>(sizeof(kPixelFontFaces) / sizeof(kPixelFontFaces[0]))
        : static_cast<int>(sizeof(kFontFaces) / sizeof(kFontFaces[0]));

    // 像素模式：关掉抗锯齿，并且不强制 TrueType 轮廓 ——
    // 这样才能让 GDI 用上宋体自带的点阵位图，拿到真正的硬边像素字形。
    const BYTE  quality = m_pixelated ? NONANTIALIASED_QUALITY : ANTIALIASED_QUALITY;
    const DWORD outPrec = m_pixelated ? OUT_DEFAULT_PRECIS     : OUT_TT_PRECIS;

    HFONT font     = nullptr;
    int   chosen   = -1;
    char  faceName[LF_FACESIZE * 2] = {};

    // 候选顺序即优先级：第一个「真的能画出中文」的候选胜出。
    // 不做名字精确匹配 —— 名字对不上不代表字体不好用（本地化名的问题见 canRenderCjk）。
    for (int fi = 0; fi < faceCount && !font; ++fi) {
        const wchar_t *face = faces[fi];
        HFONT f = CreateFontW(-m_pixelHeight, 0, 0, 0, FW_NORMAL,
                              FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                              outPrec, CLIP_DEFAULT_PRECIS,
                              quality,
                              DEFAULT_PITCH | FF_DONTCARE, face);
        if (!f) continue;

        HFONT prev = static_cast<HFONT>(SelectObject(dc, f));
        wchar_t actual[LF_FACESIZE] = {};
        GetTextFaceW(dc, LF_FACESIZE, actual);
        const bool usable = (actual[0] != 0) && canRenderCjk(dc);
        if (prev) SelectObject(dc, prev);

        if (!usable) {
            DeleteObject(static_cast<HGDIOBJ>(f));
            continue;
        }

        font   = f;
        chosen = fi;
        // 转成系统 ANSI 码页再打印，中文控制台（GBK）才不会显示成乱码
        WideCharToMultiByte(CP_ACP, 0, actual, -1, faceName,
                            sizeof(faceName) - 1, nullptr, nullptr);
    }

    if (!font) {
        BT_ERR("font: no usable font face found");
        return false;
    }
    m_font    = font;
    m_oldFont = SelectObject(dc, font);
    BT_INFO("font face: %s  (candidate #%d)%s", faceName, chosen,
            m_pixelated ? "  [pixelated]" : "");

    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    SetTextAlign(dc, TA_LEFT | TA_BASELINE);   // ★ y 代表基线，不是格子顶

    TEXTMETRICW tm = {};
    GetTextMetricsW(dc, &tm);
    m_ascent     = tm.tmAscent;
    m_lineHeight = tm.tmHeight + tm.tmExternalLeading;
    m_baseline   = m_ascent + kPad / 2;        // 基线在格内的纵坐标
    return true;
}

bool Font::createAtlas() {
    return m_bits != nullptr;
}

// ---------------------------------------------------------------------------
//  栅格化
// ---------------------------------------------------------------------------
int Font::allocCell() {
    if (m_nextCell >= m_cols * m_rows) return -1;
    return m_nextCell++;
}

const Font::Glyph *Font::glyph(uint32_t codepoint) {
    auto it = m_glyphs.find(codepoint);
    if (it != m_glyphs.end()) return &it->second;
    return rasterize(codepoint);
}

const Font::Glyph *Font::rasterize(uint32_t codepoint) {
    if (!m_dc) return nullptr;
    if (codepoint == 0 || codepoint > 0xFFFF) return nullptr;   // 暂不支持 BMP 之外
    const int cell = allocCell();
    if (cell < 0) return nullptr;

    const int cx = (cell % m_cols) * m_cellW;
    const int cy = (cell / m_cols) * m_cellH;

    // 清空这一格
    for (int y = 0; y < m_cellH; ++y) {
        unsigned char *row = m_bits + (static_cast<size_t>(cy + y) * m_atlasW + cx) * 4;
        std::memset(row, 0, static_cast<size_t>(m_cellW) * 4);
    }

    HDC dc = static_cast<HDC>(m_dc);
    const wchar_t wc[2] = { static_cast<wchar_t>(codepoint), 0 };

    // 基线对齐：所有字形共享同一条格内基线
    TextOutW(dc, cx, cy + m_baseline, wc, 1);

    SIZE sz = {};
    GetTextExtentPoint32W(dc, wc, 1, &sz);

    // 取 max(R,G,B) 作为覆盖率，求紧包围盒
    int bx0 = m_cellW, by0 = m_cellH, bx1 = -1, by1 = -1;
    for (int y = 0; y < m_cellH; ++y) {
        const unsigned char *row = m_bits + (static_cast<size_t>(cy + y) * m_atlasW + cx) * 4;
        for (int x = 0; x < m_cellW; ++x) {
            const unsigned char *px = row + x * 4;
            const unsigned char m = (px[0] > px[1]) ? ((px[0] > px[2]) ? px[0] : px[2])
                                                    : ((px[1] > px[2]) ? px[1] : px[2]);
            if (m > 6) {
                if (x < bx0) bx0 = x;
                if (x > bx1) bx1 = x;
                if (y < by0) by0 = y;
                if (y > by1) by1 = y;
            }
        }
    }

    Glyph g;
    g.advance = static_cast<float>(sz.cx > 0 ? sz.cx : m_pixelHeight / 2);
    if (bx1 >= bx0 && by1 >= by0) {
        const int w = bx1 - bx0 + 1;
        const int h = by1 - by0 + 1;

        m_upload.resize(static_cast<size_t>(w) * h * 4);
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const unsigned char *src =
                    m_bits + (static_cast<size_t>(cy + by0 + y) * m_atlasW + (cx + bx0 + x)) * 4;
                unsigned char *dst = m_upload.data() + (static_cast<size_t>(y) * w + x) * 4;
                const unsigned char m = (src[0] > src[1]) ? ((src[0] > src[2]) ? src[0] : src[2])
                                                          : ((src[1] > src[2]) ? src[1] : src[2]);
                dst[0] = 255; dst[1] = 255; dst[2] = 255;
                dst[3] = m;
            }
        }

        glBindTexture(GL_TEXTURE_2D, m_tex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexSubImage2D(GL_TEXTURE_2D, 0, cx + bx0, cy + by0, w, h,
                        GL_RGBA, GL_UNSIGNED_BYTE, m_upload.data());
        glBindTexture(GL_TEXTURE_2D, 0);

        g.u0 = static_cast<float>(cx + bx0) / m_atlasW;
        g.v0 = static_cast<float>(cy + by0) / m_atlasH;
        g.u1 = static_cast<float>(cx + bx0 + w) / m_atlasW;
        g.v1 = static_cast<float>(cy + by0 + h) / m_atlasH;
        g.ox = static_cast<float>(bx0);                               // 相对基线原点
        g.oy = static_cast<float>(by0) - static_cast<float>(m_baseline);
        g.w  = static_cast<float>(w);
        g.h  = static_cast<float>(h);
    }

    m_glyphs.emplace(codepoint, g);
    return &m_glyphs[codepoint];
}

// ---------------------------------------------------------------------------
//  文本度量
// ---------------------------------------------------------------------------
uint32_t Font::nextCodepoint(const char *s, int &i) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    if (c == 0) return 0;
    if (c < 0x80) { ++i; return c; }

    uint32_t cp = 0;
    int extra = 0;
    if ((c & 0xE0) == 0xC0)      { cp = c & 0x1Fu; extra = 1; }
    else if ((c & 0xF0) == 0xE0) { cp = c & 0x0Fu; extra = 2; }
    else if ((c & 0xF8) == 0xF0) { cp = c & 0x07u; extra = 3; }
    else { ++i; return 0xFFFD; }
    ++i;

    for (int k = 0; k < extra; ++k) {
        const unsigned char cc = static_cast<unsigned char>(s[i]);
        if ((cc & 0xC0) != 0x80) return 0xFFFD;
        cp = (cp << 6) | (cc & 0x3Fu);
        ++i;
    }
    return cp;
}

float Font::textWidth(const char *utf8) {
    if (!utf8) return 0.0f;
    float w = 0.0f;
    int i = 0;
    while (true) {
        const uint32_t cp = nextCodepoint(utf8, i);
        if (cp == 0) break;
        if (const Glyph *g = glyph(cp)) w += g->advance;
    }
    return w;
}

} // namespace bt
