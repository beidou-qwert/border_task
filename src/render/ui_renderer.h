// ============================================================================
//  ui_renderer.h — 2D 界面批次渲染器
//
//  和 renderer.h 的 3D 管线分开：这里跑屏幕空间正交投影，
//  顶点格式 = 位置(xy) + UV + 颜色(rgba)。
//
//  两种纹理语义（uniform uTexMode）：
//     0 = 遮罩模式：取纹理 alpha 当覆盖率，RGB 来自顶点色。
//         字形图集、纯色矩形（借图集第 0 格白块）走这条。
//     1 = 直采模式：fragColor = texture * 顶点色。
//         程序化界面纹理（泥土底纹、控件渐变）走这条，
//         顶点色同时充当「染色 / 压暗」系数。
//
//  批次按「纹理 + 模式」分组：状态一变先提交上一批，因此整帧通常只有
//  个位数 draw call（底纹一次、字形图集一两次）。
//
//  坐标：左上角为原点，x 向右、y 向下，单位是像素（与鼠标客户区坐标一致）。
// ============================================================================
#pragma once
#include <vector>
#include "gl_api.h"
#include "font.h"

namespace bt {

struct Color {
    float r = 0.0f, g = 0.0f, b = 0.0f, a = 1.0f;
    Color() {}
    Color(float R, float G, float B, float A = 1.0f) : r(R), g(G), b(B), a(A) {}

    Color withAlpha(float A) const { return Color(r, g, b, A); }
    Color scaled(float s) const    { return Color(r * s, g * s, b * s, a); }
};

struct UIStats {
    int drawCalls = 0;
    int quads     = 0;
    int vertices  = 0;
};

class UIRenderer {
public:
    bool init();
    void shutdown();

    void begin(int width, int height, Font &font);
    void end();

    // 切换字体（会先提交已累积的批次，因为不同字体的图集纹理不同）
    void setFont(Font &font);

    // 文字整体缩放：像素字体靠它放大成「每格 2x2 / 4x4 的大像素」，
    // 因此只应使用整数值，否则像素格对不齐、边缘发毛。
    void  setTextScale(float s);
    float textScale() const { return m_textScale; }

    // ---- 图元 ----
    // 纯色矩形（借字形图集的纯白格，遮罩模式）
    void rect(float x, float y, float w, float h, const Color &c);
    void rectOutline(float x, float y, float w, float h, float t, const Color &c);

    // 纹理矩形（直采模式，fragColor = texel * c）。
    // UV 可超出 0~1，配合 GL_REPEAT 纹理即可平铺。
    void texQuad(unsigned int texture, float x, float y, float w, float h,
                 float u0, float v0, float u1, float v1, const Color &c);

    // ---- 文字（baselineY 为基线纵坐标）----
    float text(float x, float baselineY, const char *utf8, const Color &c);
    float textCentered(float centerX, float baselineY, const char *utf8, const Color &c);
    float textRight(float rightX, float baselineY, const char *utf8, const Color &c);
    // 围绕 (centerX, centerY) 旋转整行文字（Minecraft 的黄色斜标语用）
    void  textRotated(float centerX, float centerY, float angleDeg,
                      const char *utf8, const Color &c);
    float textWidth(const char *utf8) const;

    bool valid() const { return m_program != 0; }
    const UIStats &stats() const { return m_stats; }

private:
    bool buildProgram();
    void useState(unsigned int texture, int mode);
    void pushVertex(float x, float y, float u, float v, const Color &c);
    void drawText(float x, float baselineY, const char *utf8, const Color &c);
    void flush();

    GLuint m_program   = 0;
    GLuint m_vao       = 0;
    GLuint m_vbo       = 0;
    GLint  m_uProj     = -1;
    GLint  m_uTex      = -1;
    GLint  m_uTexMode  = -1;

    Font *m_font = nullptr;
    float m_proj[16] = {};
    int   m_width  = 0;
    int   m_height = 0;
    float m_textScale = 1.0f;

    // 当前批次的纹理状态；与待提交图元不一致时先 flush
    GLuint m_curTex  = 0;
    int    m_curMode = 0;

    std::vector<float> m_vertices;      // 每顶点 8 float：pos.xy + uv.xy + rgba
    UIStats m_stats;
    size_t  m_vboCapacityBytes = 0;
};

} // namespace bt
