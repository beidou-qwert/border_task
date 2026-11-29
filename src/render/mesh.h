// ============================================================================
//  mesh.h — GPU 三角网格
//
//  与 Renderer 的「图元批次」分工：
//    - Renderer  负责程序化生成的即时图元（地面 / 盒子 / 敌人占位体），
//                顶点色、每帧动态提交；
//    - Mesh      负责导入模型（Assimp 出来的静态几何），一次性上传到
//                VBO/EBO，带法线与 UV，走自己的「平行光 + 半球环境光」着色器。
//  两者共用同一个视图投影矩阵与深度缓冲，绘制顺序不影响遮挡结果。
// ============================================================================
#pragma once
#include <vector>
#include "../core/math3d.h"
#include "../resource/model_loader.h"
#include "texture.h"

namespace bt {

class Mesh {
public:
    Mesh() = default;

    // GPU 资源句柄不可复制（复制会导致同一缓冲被释放两次），只允许移动
    Mesh(const Mesh &) = delete;
    Mesh &operator=(const Mesh &) = delete;

    Mesh(Mesh &&o) noexcept
        : m_vao(o.m_vao), m_vbo(o.m_vbo), m_ebo(o.m_ebo),
          m_indexCount(o.m_indexCount), m_hasUv(o.m_hasUv), m_hasNormal(o.m_hasNormal) {
        o.m_vao = o.m_vbo = o.m_ebo = 0;
        o.m_indexCount = 0;
    }
    Mesh &operator=(Mesh &&o) noexcept {
        if (this == &o) return *this;
        destroy();
        m_vao = o.m_vao; m_vbo = o.m_vbo; m_ebo = o.m_ebo;
        m_indexCount = o.m_indexCount; m_hasUv = o.m_hasUv; m_hasNormal = o.m_hasNormal;
        o.m_vao = o.m_vbo = o.m_ebo = 0;
        o.m_indexCount = 0;
        return *this;
    }

    bool upload(const std::vector<ModelVertex> &vertices,
                const std::vector<unsigned int> &indices);
    void destroy();

    void draw(const Mat4 &viewProj, const Mat4 &model, const Texture2D *diffuse,
              const Vec3 &tint, float brightness, const Vec3 &lightDir,
              bool alphaTest = false) const;

    bool valid()         const { return m_vao != 0 && m_indexCount > 0; }
    int  indexCount()    const { return m_indexCount; }
    int  triangleCount() const { return m_indexCount / 3; }

    // 退出前释放共享着色器（所有 Mesh 共用一个 program）
    static void shutdownShared();

private:
    unsigned int m_vao = 0;
    unsigned int m_vbo = 0;
    unsigned int m_ebo = 0;
    int          m_indexCount = 0;
    bool         m_hasUv = false;
    bool         m_hasNormal = false;
};

} // namespace bt
