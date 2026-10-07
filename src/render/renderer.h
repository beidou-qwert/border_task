// ============================================================================
//  renderer.h — 自研渲染器（OpenGL）
//  Alpha 0.1.x 阶段只提供「彩色图元批次」这一层最基础能力：
//  以动态顶点缓冲一次性提交本帧全部三角形，够画地面/墙体/敌人占位体。
//  后续阶段在此基础上叠加材质、光照、模型加载（Assimp）。
// ============================================================================
#pragma once
#include <vector>
#include "gl_api.h"
#include "../core/math3d.h"

namespace bt {

struct RenderStats {
    int drawCalls = 0;
    int triangles = 0;
    int vertices  = 0;
};

class Renderer {
public:
    bool init();
    void shutdown();

    void beginFrame(int width, int height, const Vec3 &clearColor);
    void setCamera(const Mat4 &viewProj);
    void endFrame();

    // 供 Mesh 等「自带着色器」的绘制路径复用同一个视图投影矩阵
    const Mat4 &viewProj() const { return m_viewProj; }

    // ---- 画面亮度（设置界面可调；1.0 = 原始亮度）----
    void  setBrightness(float b);
    float brightness() const { return m_brightness; }

    // ---- 图元 ----
    void quad(const Vec3 &a, const Vec3 &b, const Vec3 &c, const Vec3 &d, const Vec3 &color);
    void box(const Vec3 &center, const Vec3 &halfExtents, const Vec3 &color);
    void grid(float halfSize, float step, float thickness, const Vec3 &color);

    // ---- 状态查询 ----
    bool  valid()      const { return m_program != 0; }
    const RenderStats &stats() const { return m_stats; }

    // 供外部绘制路径（Mesh 等）把统计并入同一份报告，
    // 否则帧日志会把「画了多少」少算一大截。
    void addDrawStats(int triangles);
    const char *glVersion()  const { return m_glVersion; }
    const char *glRenderer() const { return m_glRenderer; }
    int   glMajor() const { return m_glMajor; }
    int   glMinor() const { return m_glMinor; }

private:
    bool buildProgram();
    void pushVertex(const Vec3 &p, const Vec3 &color);
    void flush();

    GLuint m_program = 0;
    GLuint m_vao     = 0;
    GLuint m_vbo     = 0;
    GLint  m_uVP     = -1;
    GLint  m_uBright = -1;
    float  m_brightness = 1.0f;

    Mat4   m_viewProj;
    std::vector<float> m_vertices;   // 每顶点 6 float：pos.xyz + color.rgb

    RenderStats m_stats;
    char m_glVersion[128]  = {};
    char m_glRenderer[160] = {};
    int  m_glMajor = 0;
    int  m_glMinor = 0;
    size_t m_vboCapacityBytes = 0;
};

} // namespace bt
