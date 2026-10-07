// ============================================================================
//  texture.cpp — GPU 贴图对象实现
// ============================================================================
#include "texture.h"
#include "gl_api.h"
#include "../core/log.h"

#include <cmath>

namespace bt {

namespace {

inline unsigned hash2(unsigned x, unsigned y, unsigned seed) {
    unsigned h = x * 374761393u + y * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

// 可平铺的值噪声：格点按 period 取模，保证左右/上下接缝连续
float tileNoise(float x, float y, int period, unsigned seed) {
    const int xi = static_cast<int>(std::floor(x));
    const int yi = static_cast<int>(std::floor(y));
    const float xf = x - static_cast<float>(xi);
    const float yf = y - static_cast<float>(yi);
    const float u = xf * xf * (3.0f - 2.0f * xf);
    const float v = yf * yf * (3.0f - 2.0f * yf);

    auto g = [period, seed](int a, int b) -> float {
        const unsigned ua = static_cast<unsigned>(((a % period) + period) % period);
        const unsigned ub = static_cast<unsigned>(((b % period) + period) % period);
        return static_cast<float>(hash2(ua, ub, seed) & 0xFFFFu) / 65535.0f;
    };

    const float n00 = g(xi,     yi);
    const float n10 = g(xi + 1, yi);
    const float n01 = g(xi,     yi + 1);
    const float n11 = g(xi + 1, yi + 1);

    return (n00 * (1.0f - u) + n10 * u) * (1.0f - v) +
           (n01 * (1.0f - u) + n11 * u) * v;
}

inline unsigned char toByte(float v) {
    if (v < 0.0f) v = 0.0f;
    if (v > 255.0f) v = 255.0f;
    return static_cast<unsigned char>(v + 0.5f);
}

} // namespace

bool Texture2D::create(const unsigned char *rgba, int w, int h, bool mipmap, bool repeat) {
    if (!rgba || w <= 0 || h <= 0) return false;
    destroy();

    glGenTextures(1, &m_id);
    if (!m_id) return false;

    glBindTexture(GL_TEXTURE_2D, m_id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);

    const GLint wrap = repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    if (mipmap && gl::GenerateMipmap) {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        gl::GenerateMipmap(GL_TEXTURE_2D);
    } else {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    }

    glBindTexture(GL_TEXTURE_2D, 0);

    m_w = w;
    m_h = h;
    return true;
}

bool Texture2D::createProceduralRock(int size) {
    if (size < 16)   size = 16;
    if (size > 1024) size = 1024;

    std::vector<unsigned char> px(static_cast<size_t>(size) * size * 4u);
    const float fs = static_cast<float>(size);

    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const float fx = static_cast<float>(x);
            const float fy = static_cast<float>(y);

            // 三层不同频率的噪声叠加：大块色斑 + 中频起伏 + 细颗粒
            float n = 0.55f * tileNoise(fx * 4.0f  / fs, fy * 4.0f  / fs, 4,  11u)
                    + 0.30f * tileNoise(fx * 12.0f / fs, fy * 12.0f / fs, 12, 23u)
                    + 0.15f * tileNoise(fx * 48.0f / fs, fy * 48.0f / fs, 48, 37u);

            // 灰偏暖的石色，亮度随噪声起伏
            const float v = 0.42f + (n - 0.5f) * 0.85f;
            unsigned char *p = px.data() + (static_cast<size_t>(y) * size + x) * 4u;
            p[0] = toByte(255.0f * v * 1.00f);
            p[1] = toByte(255.0f * v * 0.97f);
            p[2] = toByte(255.0f * v * 0.92f);
            p[3] = 255;
        }
    }

    const bool ok = create(px.data(), size, size, true, true);
    if (ok) BT_INFO("procedural rock texture: %dx%d (fallback, no image file)", size, size);
    return ok;
}

void Texture2D::destroy() {
    if (m_id) {
        glDeleteTextures(1, &m_id);
        m_id = 0;
    }
    m_w = m_h = 0;
}

} // namespace bt
