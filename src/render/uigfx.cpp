// ============================================================================
//  uigfx.cpp — 程序化界面纹路实现
// ============================================================================
#include "uigfx.h"
#include "gl_api.h"
#include "../core/log.h"

#include <cstdint>
#include <cstring>
#include <vector>

#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif
#ifndef GL_REPEAT
#define GL_REPEAT 0x2901
#endif

namespace bt {

namespace {

// 整数散列：确定性、无状态，同一坐标永远得到同一个值（截图可回归）
inline uint32_t hash2(uint32_t x, uint32_t y, uint32_t seed) {
    uint32_t n = x * 374761393u + y * 668265263u + seed * 2246822519u;
    n = (n ^ (n >> 13)) * 1274126177u;
    return n ^ (n >> 16);
}

inline unsigned char toByte(float v) {
    if (v < 0.0f) v = 0.0f;
    if (v > 1.0f) v = 1.0f;
    return static_cast<unsigned char>(v * 255.0f + 0.5f);
}

// 上传一张 RGBA 纹理。入参按「自上而下」书写（和肉眼看图一致），
// 内部翻成 OpenGL 期望的「自下而上」行序，免得每处调用都记着这件事。
unsigned int uploadTexture(int w, int h, const unsigned char *topDown,
                           bool repeat, bool nearest) {
    std::vector<unsigned char> flipped(static_cast<size_t>(w) * h * 4);
    for (int y = 0; y < h; ++y) {
        const unsigned char *src = topDown + static_cast<size_t>(y) * w * 4;
        unsigned char *dst = flipped.data() + static_cast<size_t>(h - 1 - y) * w * 4;
        std::memcpy(dst, src, static_cast<size_t>(w) * 4);
    }

    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

    const GLint filter = nearest ? GL_NEAREST : GL_LINEAR;
    const GLint wrap   = repeat  ? GL_REPEAT  : GL_CLAMP_TO_EDGE;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                 flipped.data());
    glBindTexture(GL_TEXTURE_2D, 0);
    return tex;
}

// ---- 泥土底纹：基色 + 逐像素噪声 + 2x2 土块聚集 + 零星深色石子 ----
unsigned int buildDirt(int n) {
    std::vector<unsigned char> px(static_cast<size_t>(n) * n * 4);

    const float kR = 0.529f, kG = 0.376f, kB = 0.263f;   // 标准泥土基色

    for (int y = 0; y < n; ++y) {
        for (int x = 0; x < n; ++x) {
            const uint32_t h1 = hash2(static_cast<uint32_t>(x), static_cast<uint32_t>(y), 1);
            const uint32_t h2 = hash2(static_cast<uint32_t>(x >> 1),
                                      static_cast<uint32_t>(y >> 1), 2);
            const uint32_t h3 = hash2(static_cast<uint32_t>(x), static_cast<uint32_t>(y), 3);
            const uint32_t h4 = hash2(static_cast<uint32_t>(x >> 2),
                                      static_cast<uint32_t>(y >> 2), 4);

            // 三层叠加才像土：细噪声给颗粒、2x2 块给土块感、4x4 低频给明暗团块。
            // 只留细噪声的话，压暗之后就是一片电视雪花 —— 试过了，不好看。
            float v = (static_cast<float>(h1 & 0xFFu) / 255.0f - 0.5f) * 0.14f;
            v += (static_cast<float>((h2 >> 9) & 0x1Fu) / 31.0f - 0.5f) * 0.30f;
            v += (static_cast<float>((h4 >> 7) & 0x1Fu) / 31.0f - 0.5f) * 0.18f;
            if (((h3 >> 5) & 0x3Fu) < 2) v -= 0.18f;                              // 深色石子

            unsigned char *p = px.data() + (static_cast<size_t>(y) * n + x) * 4;
            p[0] = toByte(kR + v);
            p[1] = toByte(kG + v);
            p[2] = toByte(kB + v * 0.9f);
            p[3] = 255;
        }
    }
    return uploadTexture(n, n, px.data(), true, true);
}

// ---- 控件底：竖向渐变（上亮下暗）+ 轻微抖动，配合顶点色染色出三态 ----
unsigned int buildWidget(int w, int h) {
    std::vector<unsigned char> px(static_cast<size_t>(w) * h * 4);

    const float kTop = 1.00f, kBottom = 0.58f;

    for (int y = 0; y < h; ++y) {
        const float t = static_cast<float>(y) / static_cast<float>(h - 1);
        const float g = kTop + (kBottom - kTop) * t;

        for (int x = 0; x < w; ++x) {
            const uint32_t hh = hash2(static_cast<uint32_t>(x), static_cast<uint32_t>(y), 7);
            const float jitter = (static_cast<float>(hh & 0x0Fu) / 15.0f - 0.5f) * 0.05f;
            unsigned char *p = px.data() + (static_cast<size_t>(y) * w + x) * 4;
            const unsigned char v = toByte(g + jitter);
            p[0] = v; p[1] = v; p[2] = v; p[3] = 255;
        }
    }
    return uploadTexture(w, h, px.data(), false, false);
}

// ---- 不透明度渐变：顶部不透明、底部全透，用于上下压暗 / 淡入淡出 ----
unsigned int buildFade(int w, int h) {
    std::vector<unsigned char> px(static_cast<size_t>(w) * h * 4);
    for (int y = 0; y < h; ++y) {
        const float t = static_cast<float>(y) / static_cast<float>(h - 1);
        const unsigned char a = toByte(1.0f - t);
        for (int x = 0; x < w; ++x) {
            unsigned char *p = px.data() + (static_cast<size_t>(y) * w + x) * 4;
            p[0] = 255; p[1] = 255; p[2] = 255; p[3] = a;
        }
    }
    return uploadTexture(w, h, px.data(), false, false);
}

} // namespace

bool UIGfx::init() {
    // 底纹用 32x32：按 32px/texel 放大后周期是 1024px，
    // 1280 宽的屏上几乎看不出重复；16x16 会明显看出斜向规律排布。
    dirt   = buildDirt(32);
    widget = buildWidget(8, 32);
    fade   = buildFade(8, 64);

    if (!dirt || !widget || !fade) {
        BT_ERR("uigfx: texture creation failed");
        shutdown();
        return false;
    }
    BT_INFO("uigfx ready: dirt 32x32 repeat, widget 8x32 gradient, fade 8x64");
    return true;
}

void UIGfx::shutdown() {
    if (dirt)   { glDeleteTextures(1, &dirt);   dirt = 0; }
    if (widget) { glDeleteTextures(1, &widget); widget = 0; }
    if (fade)   { glDeleteTextures(1, &fade);   fade = 0; }
}

} // namespace bt
