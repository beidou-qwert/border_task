// ============================================================================
//  texture.h — GPU 贴图对象
// ============================================================================
#pragma once
#include <vector>

namespace bt {

class Texture2D {
public:
    Texture2D() = default;

    // GPU 资源句柄不可复制（复制会导致同一纹理被释放两次），只允许移动
    Texture2D(const Texture2D &) = delete;
    Texture2D &operator=(const Texture2D &) = delete;

    Texture2D(Texture2D &&o) noexcept : m_id(o.m_id), m_w(o.m_w), m_h(o.m_h) {
        o.m_id = 0; o.m_w = 0; o.m_h = 0;
    }
    Texture2D &operator=(Texture2D &&o) noexcept {
        if (this == &o) return *this;
        destroy();
        m_id = o.m_id; m_w = o.m_w; m_h = o.m_h;
        o.m_id = 0; o.m_w = 0; o.m_h = 0;
        return *this;
    }

    // 从 RGBA8 像素创建（行优先、原点在左上）
    bool create(const unsigned char *rgba, int w, int h, bool mipmap = true, bool repeat = true);

    // 无贴图时的兜底：程序化生成一张石质纹样（不引入任何图片资源）
    bool createProceduralRock(int size = 256);

    void destroy();

    unsigned int id()     const { return m_id; }
    bool         valid()  const { return m_id != 0; }
    int          width()  const { return m_w; }
    int          height() const { return m_h; }

private:
    unsigned int m_id = 0;
    int m_w = 0;
    int m_h = 0;
};

} // namespace bt
