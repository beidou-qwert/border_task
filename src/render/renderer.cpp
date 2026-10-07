// ============================================================================
//  renderer.cpp — 自研渲染器实现
// ============================================================================
#include "renderer.h"
#include "../core/log.h"

namespace bt {

namespace {

GLuint compileShader(GLenum type, const char *src) {
    GLuint sh = gl::CreateShader(type);
    if (!sh) return 0;
    gl::ShaderSource(sh, 1, &src, nullptr);
    gl::CompileShader(sh);

    GLint ok = 0;
    gl::GetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048] = {};
        GLsizei len = 0;
        gl::GetShaderInfoLog(sh, sizeof(log) - 1, &len, log);
        BT_ERR("shader compile failed (%s): %s",
               type == GL_VERTEX_SHADER ? "vertex" : "fragment", log);
        gl::DeleteShader(sh);
        return 0;
    }
    return sh;
}

} // namespace

// ---------------------------------------------------------------------------
//  初始化
// ---------------------------------------------------------------------------
bool Renderer::init() {
    if (!gl::CreateShader || !gl::GenBuffers) {
        BT_ERR("renderer init aborted: required GL entry points missing");
        return false;
    }

    const char *ver = reinterpret_cast<const char *>(glGetString(GL_VERSION));
    const char *rnd = reinterpret_cast<const char *>(glGetString(GL_RENDERER));
    std::snprintf(m_glVersion,  sizeof(m_glVersion),  "%s", ver ? ver : "unknown");
    std::snprintf(m_glRenderer, sizeof(m_glRenderer), "%s", rnd ? rnd : "unknown");

    // 解析 "3.3.0 ..." 取主次版本
    if (ver) std::sscanf(ver, "%d.%d", &m_glMajor, &m_glMinor);

    BT_INFO("GL version  : %s", m_glVersion);
    BT_INFO("GL renderer : %s", m_glRenderer);

    if (!buildProgram()) return false;

    // ---- 顶点缓冲 ----
    gl::GenBuffers(1, &m_vbo);

    if (gl::GenVertexArrays) {
        gl::GenVertexArrays(1, &m_vao);
        gl::BindVertexArray(m_vao);
        gl::BindBuffer(GL_ARRAY_BUFFER, m_vbo);
        gl::EnableVertexAttribArray(0);
        gl::EnableVertexAttribArray(1);
        gl::VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float),
                                reinterpret_cast<const void *>(0));
        gl::VertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float),
                                reinterpret_cast<const void *>(3 * sizeof(float)));
        gl::BindVertexArray(0);
    } else {
        BT_WARN("VAO unavailable (legacy context) - running without vertex array objects");
    }

    // ---- 固定状态 ----
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDisable(GL_CULL_FACE);     // Alpha 阶段双面绘制，避免绕序问题导致漏面
    glEnable(GL_MULTISAMPLE);

    m_vertices.reserve(6 * 4096);
    BT_INFO("renderer ready (VAO=%s)", m_vao ? "on" : "off");
    return true;
}

bool Renderer::buildProgram() {
    // 依上下文版本选 GLSL 版本；同时兼容老驱动（120 用 attribute/varying）
    int glsl = 120;
    if (m_glMajor > 3 || (m_glMajor == 3 && m_glMinor >= 3)) glsl = 330;
    else if (m_glMajor == 3 && m_glMinor == 2)             glsl = 150;
    else if (m_glMajor == 3)                               glsl = 130;

    char vsrc[1024];
    char fsrc[1024];

    if (glsl >= 130) {
        const char *profile = (glsl == 330) ? " core" : (glsl == 150 ? " core" : "");
        std::snprintf(vsrc, sizeof(vsrc),
            "#version %d%s\n"
            "in vec3 aPos;\n"
            "in vec3 aColor;\n"
            "uniform mat4 uVP;\n"
            "out vec3 vColor;\n"
            "void main() {\n"
            "    vColor = aColor;\n"
            "    gl_Position = uVP * vec4(aPos, 1.0);\n"
            "}\n", glsl, profile);

        std::snprintf(fsrc, sizeof(fsrc),
            "#version %d%s\n"
            "in vec3 vColor;\n"
            "uniform float uBrightness;\n"
            "out vec4 fragColor;\n"
            "void main() {\n"
            "    fragColor = vec4(vColor * uBrightness, 1.0);\n"
            "}\n", glsl, profile);
    } else {
        std::snprintf(vsrc, sizeof(vsrc),
            "#version 120\n"
            "attribute vec3 aPos;\n"
            "attribute vec3 aColor;\n"
            "uniform mat4 uVP;\n"
            "varying vec3 vColor;\n"
            "void main() {\n"
            "    vColor = aColor;\n"
            "    gl_Position = uVP * vec4(aPos, 1.0);\n"
            "}\n");

        std::snprintf(fsrc, sizeof(fsrc),
            "#version 120\n"
            "varying vec3 vColor;\n"
            "uniform float uBrightness;\n"
            "void main() {\n"
            "    gl_FragColor = vec4(vColor * uBrightness, 1.0);\n"
            "}\n");
    }

    BT_INFO("shader GLSL target: %d", glsl);

    GLuint vs = compileShader(GL_VERTEX_SHADER, vsrc);
    if (!vs) return false;
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, fsrc);
    if (!fs) { gl::DeleteShader(vs); return false; }

    m_program = gl::CreateProgram();
    gl::AttachShader(m_program, vs);
    gl::AttachShader(m_program, fs);

    // 在链接前绑定属性位置，避免依赖 3.3 的 layout 限定符
    gl::BindAttribLocation(m_program, 0, "aPos");
    gl::BindAttribLocation(m_program, 1, "aColor");

    gl::LinkProgram(m_program);

    GLint ok = 0;
    gl::GetProgramiv(m_program, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048] = {};
        GLsizei len = 0;
        gl::GetProgramInfoLog(m_program, sizeof(log) - 1, &len, log);
        BT_ERR("program link failed: %s", log);
        gl::DeleteShader(vs);
        gl::DeleteShader(fs);
        gl::DeleteProgram(m_program);
        m_program = 0;
        return false;
    }

    gl::DeleteShader(vs);
    gl::DeleteShader(fs);

    m_uVP = gl::GetUniformLocation(m_program, "uVP");
    if (m_uVP < 0) BT_WARN("uniform uVP not found (will render without camera transform)");
    m_uBright = gl::GetUniformLocation(m_program, "uBrightness");
    if (m_uBright < 0) BT_WARN("uniform uBrightness not found (brightness setting has no effect)");
    return true;
}

void Renderer::shutdown() {
    if (m_vbo) { gl::DeleteBuffers(1, &m_vbo); m_vbo = 0; }
    if (m_vao && gl::DeleteVertexArrays) { gl::DeleteVertexArrays(1, &m_vao); m_vao = 0; }
    if (m_program) { gl::DeleteProgram(m_program); m_program = 0; }
}

// ---------------------------------------------------------------------------
//  帧
// ---------------------------------------------------------------------------
void Renderer::beginFrame(int width, int height, const Vec3 &clearColor) {
    if (width <= 0 || height <= 0) return;
    glViewport(0, 0, width, height);
    glClearColor(clearColor.x, clearColor.y, clearColor.z, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    m_vertices.clear();
    m_stats = RenderStats{};
}

void Renderer::setCamera(const Mat4 &viewProj) {
    m_viewProj = viewProj;
}

// 画面亮度：直接作为片元颜色的缩放系数（1.0 = 原样）
void Renderer::setBrightness(float b) {
    if (b < 0.05f) b = 0.05f;
    if (b > 4.00f) b = 4.00f;
    m_brightness = b;
}

void Renderer::endFrame() {
    flush();
}

void Renderer::pushVertex(const Vec3 &p, const Vec3 &c) {
    m_vertices.push_back(p.x);
    m_vertices.push_back(p.y);
    m_vertices.push_back(p.z);
    m_vertices.push_back(c.x);
    m_vertices.push_back(c.y);
    m_vertices.push_back(c.z);
}

void Renderer::quad(const Vec3 &a, const Vec3 &b, const Vec3 &c, const Vec3 &d,
                    const Vec3 &color) {
    pushVertex(a, color);
    pushVertex(b, color);
    pushVertex(c, color);

    pushVertex(a, color);
    pushVertex(c, color);
    pushVertex(d, color);
}

void Renderer::box(const Vec3 &center, const Vec3 &h, const Vec3 &color) {
    const float x0 = center.x - h.x, x1 = center.x + h.x;
    const float y0 = center.y - h.y, y1 = center.y + h.y;
    const float z0 = center.z - h.z, z1 = center.z + h.z;

    // -X / +X
    quad(Vec3(x0, y0, z1), Vec3(x0, y0, z0), Vec3(x0, y1, z0), Vec3(x0, y1, z1), color);
    quad(Vec3(x1, y0, z0), Vec3(x1, y0, z1), Vec3(x1, y1, z1), Vec3(x1, y1, z0), color);
    // -Y / +Y
    quad(Vec3(x0, y0, z0), Vec3(x1, y0, z0), Vec3(x1, y0, z1), Vec3(x0, y0, z1), color);
    quad(Vec3(x0, y1, z1), Vec3(x1, y1, z1), Vec3(x1, y1, z0), Vec3(x0, y1, z0), color);
    // -Z / +Z
    quad(Vec3(x0, y0, z0), Vec3(x0, y1, z0), Vec3(x1, y1, z0), Vec3(x1, y0, z0), color);
    quad(Vec3(x1, y0, z1), Vec3(x1, y1, z1), Vec3(x0, y1, z1), Vec3(x0, y0, z1), color);
}

void Renderer::grid(float halfSize, float step, float thickness, const Vec3 &color) {
    const float y = 0.002f;
    for (float x = -halfSize; x <= halfSize + 1e-3f; x += step) {
        quad(Vec3(x - thickness, y, -halfSize), Vec3(x + thickness, y, -halfSize),
             Vec3(x + thickness, y,  halfSize), Vec3(x - thickness, y,  halfSize), color);
    }
    for (float z = -halfSize; z <= halfSize + 1e-3f; z += step) {
        quad(Vec3(-halfSize, y, z - thickness), Vec3(halfSize, y, z - thickness),
             Vec3( halfSize, y, z + thickness), Vec3(-halfSize, y, z + thickness), color);
    }
}

void Renderer::addDrawStats(int triangles) {
    m_stats.drawCalls += 1;
    m_stats.triangles += triangles;
}

void Renderer::flush() {
    if (m_vertices.empty() || !m_program) return;

    gl::UseProgram(m_program);
    if (m_uVP >= 0) gl::UniformMatrix4fv(m_uVP, 1, GL_FALSE, m_viewProj.m);
    if (m_uBright >= 0) gl::Uniform1f(m_uBright, m_brightness);

    if (m_vao) gl::BindVertexArray(m_vao);
    gl::BindBuffer(GL_ARRAY_BUFFER, m_vbo);

    const GLsizeiptr bytes = static_cast<GLsizeiptr>(m_vertices.size() * sizeof(float));
    gl::BufferData(GL_ARRAY_BUFFER, bytes, m_vertices.data(), GL_DYNAMIC_DRAW);

    if (!m_vao) {
        // legacy 路径：每次都要重设属性指针
        gl::EnableVertexAttribArray(0);
        gl::EnableVertexAttribArray(1);
        gl::VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float),
                                reinterpret_cast<const void *>(0));
        gl::VertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float),
                                reinterpret_cast<const void *>(3 * sizeof(float)));
    }

    const GLsizei count = static_cast<GLsizei>(m_vertices.size() / 6);
    glDrawArrays(GL_TRIANGLES, 0, count);

    m_stats.drawCalls += 1;
    m_stats.vertices  += count;
    m_stats.triangles += count / 3;

    if (m_vao) gl::BindVertexArray(0);
    gl::BindBuffer(GL_ARRAY_BUFFER, 0);
    gl::UseProgram(0);
}

} // namespace bt
