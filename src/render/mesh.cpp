// ============================================================================
//  mesh.cpp — GPU 三角网格实现（共享着色器：平行光 + 半球环境光）
// ============================================================================
#include "mesh.h"
#include "gl_api.h"
#include "../core/log.h"

#include <cstddef>
#include <cstdio>
#include <type_traits>

namespace bt {

static_assert(std::is_standard_layout<ModelVertex>::value,
              "ModelVertex 必须是标准布局，offsetof 才可用");

namespace {

GLuint g_program = 0;
GLint  g_uVP     = -1;
GLint  g_uModel  = -1;
GLint  g_uTint   = -1;
GLint  g_uLight  = -1;
GLint  g_uBright = -1;
GLint  g_uUseTex = -1;
GLint  g_uTex    = -1;
GLint  g_uAlphaTest = -1;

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
        BT_ERR("mesh shader compile failed (%s): %s",
               type == GL_VERTEX_SHADER ? "vertex" : "fragment", log);
        gl::DeleteShader(sh);
        return 0;
    }
    return sh;
}

bool ensureShared() {
    if (g_program) return true;
    if (!gl::CreateShader || !gl::GenBuffers) {
        BT_ERR("mesh: required GL entry points missing");
        return false;
    }

    const char *ver = reinterpret_cast<const char *>(glGetString(GL_VERSION));
    int major = 0, minor = 0;
    if (ver) std::sscanf(ver, "%d.%d", &major, &minor);

    int glsl = 120;
    if (major > 3 || (major == 3 && minor >= 3)) glsl = 330;
    else if (major == 3 && minor == 2)           glsl = 150;
    else if (major == 3)                         glsl = 130;

    char vsrc[3072] = {};
    char fsrc[3072] = {};

    const char *profile = (glsl == 330) ? " core" : (glsl == 150 ? " core" : "");

    if (glsl >= 130) {
        std::snprintf(vsrc, sizeof(vsrc),
            "#version %d%s\n"
            "in vec3 aPos;\n"
            "in vec3 aNormal;\n"
            "in vec2 aUV;\n"
            "uniform mat4 uVP;\n"
            "uniform mat4 uModel;\n"
            "out vec3 vNormal;\n"
            "out vec2 vUV;\n"
            "void main() {\n"
            "    vNormal = (uModel * vec4(aNormal, 0.0)).xyz;\n"
            "    vUV = aUV;\n"
            "    gl_Position = uVP * uModel * vec4(aPos, 1.0);\n"
            "}\n", glsl, profile);

        std::snprintf(fsrc, sizeof(fsrc),
            "#version %d%s\n"
            "in vec3 vNormal;\n"
            "in vec2 vUV;\n"
            "uniform vec3 uTint;\n"
            "uniform vec3 uLightDir;\n"
            "uniform float uBrightness;\n"
            "uniform int uUseTex;\n"
            "uniform int uAlphaTest;\n"
            "uniform sampler2D uTex;\n"
            "out vec4 fragColor;\n"
            "void main() {\n"
            "    vec3 n = normalize(vNormal);\n"
            "    float ndl = max(dot(n, uLightDir), 0.0);\n"
            "    vec4 tex = vec4(1.0);\n"
            "    if (uUseTex != 0) tex = texture(uTex, vUV);\n"
            "    if (uAlphaTest != 0 && tex.a < 0.35) discard;\n"
            "    vec3 base = uTint * tex.rgb;\n"
            "    float sky = 0.5 + 0.5 * n.y;\n"
            "    vec3 col = base * (0.28 * sky + 0.85 * ndl);\n"
            "    fragColor = vec4(col * uBrightness, 1.0);\n"
            "}\n", glsl, profile);
    } else {
        std::snprintf(vsrc, sizeof(vsrc),
            "#version 120\n"
            "attribute vec3 aPos;\n"
            "attribute vec3 aNormal;\n"
            "attribute vec2 aUV;\n"
            "uniform mat4 uVP;\n"
            "uniform mat4 uModel;\n"
            "varying vec3 vNormal;\n"
            "varying vec2 vUV;\n"
            "void main() {\n"
            "    vNormal = (uModel * vec4(aNormal, 0.0)).xyz;\n"
            "    vUV = aUV;\n"
            "    gl_Position = uVP * uModel * vec4(aPos, 1.0);\n"
            "}\n");

        std::snprintf(fsrc, sizeof(fsrc),
            "#version 120\n"
            "varying vec3 vNormal;\n"
            "varying vec2 vUV;\n"
            "uniform vec3 uTint;\n"
            "uniform vec3 uLightDir;\n"
            "uniform float uBrightness;\n"
            "uniform int uUseTex;\n"
            "uniform int uAlphaTest;\n"
            "uniform sampler2D uTex;\n"
            "void main() {\n"
            "    vec3 n = normalize(vNormal);\n"
            "    float ndl = max(dot(n, uLightDir), 0.0);\n"
            "    vec4 tex = vec4(1.0);\n"
            "    if (uUseTex != 0) tex = texture2D(uTex, vUV);\n"
            "    if (uAlphaTest != 0 && tex.a < 0.35) discard;\n"
            "    vec3 base = uTint * tex.rgb;\n"
            "    float sky = 0.5 + 0.5 * n.y;\n"
            "    vec3 col = base * (0.28 * sky + 0.85 * ndl);\n"
            "    gl_FragColor = vec4(col * uBrightness, 1.0);\n"
            "}\n");
    }

    GLuint vs = compileShader(GL_VERTEX_SHADER, vsrc);
    if (!vs) return false;
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, fsrc);
    if (!fs) { gl::DeleteShader(vs); return false; }

    g_program = gl::CreateProgram();
    gl::AttachShader(g_program, vs);
    gl::AttachShader(g_program, fs);
    gl::BindAttribLocation(g_program, 0, "aPos");
    gl::BindAttribLocation(g_program, 1, "aNormal");
    gl::BindAttribLocation(g_program, 2, "aUV");
    gl::LinkProgram(g_program);

    GLint ok = 0;
    gl::GetProgramiv(g_program, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048] = {};
        GLsizei len = 0;
        gl::GetProgramInfoLog(g_program, sizeof(log) - 1, &len, log);
        BT_ERR("mesh program link failed: %s", log);
        gl::DeleteShader(vs);
        gl::DeleteShader(fs);
        gl::DeleteProgram(g_program);
        g_program = 0;
        return false;
    }
    gl::DeleteShader(vs);
    gl::DeleteShader(fs);

    g_uVP     = gl::GetUniformLocation(g_program, "uVP");
    g_uModel  = gl::GetUniformLocation(g_program, "uModel");
    g_uTint   = gl::GetUniformLocation(g_program, "uTint");
    g_uLight  = gl::GetUniformLocation(g_program, "uLightDir");
    g_uBright = gl::GetUniformLocation(g_program, "uBrightness");
    g_uUseTex = gl::GetUniformLocation(g_program, "uUseTex");
    g_uTex    = gl::GetUniformLocation(g_program, "uTex");
    g_uAlphaTest = gl::GetUniformLocation(g_program, "uAlphaTest");

    BT_INFO("mesh shader ready (GLSL %d)", glsl);
    return true;
}

} // namespace

bool Mesh::upload(const std::vector<ModelVertex> &vertices,
                  const std::vector<unsigned int> &indices) {
    destroy();
    if (vertices.empty() || indices.size() < 3) return false;
    if (!gl::GenVertexArrays || !gl::GenBuffers) {
        BT_ERR("mesh: VAO/VBO entry points missing");
        return false;
    }
    if (!ensureShared()) return false;

    gl::GenVertexArrays(1, &m_vao);
    gl::BindVertexArray(m_vao);

    gl::GenBuffers(1, &m_vbo);
    gl::BindBuffer(GL_ARRAY_BUFFER, m_vbo);
    gl::BufferData(GL_ARRAY_BUFFER,
                   static_cast<GLsizeiptr>(vertices.size() * sizeof(ModelVertex)),
                   vertices.data(), GL_STATIC_DRAW);

    gl::GenBuffers(1, &m_ebo);
    gl::BindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_ebo);
    gl::BufferData(GL_ELEMENT_ARRAY_BUFFER,
                   static_cast<GLsizeiptr>(indices.size() * sizeof(unsigned int)),
                   indices.data(), GL_STATIC_DRAW);

    const GLsizei stride = static_cast<GLsizei>(sizeof(ModelVertex));
    gl::EnableVertexAttribArray(0);
    gl::VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride,
                            reinterpret_cast<const void *>(offsetof(ModelVertex, pos)));
    gl::EnableVertexAttribArray(1);
    gl::VertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride,
                            reinterpret_cast<const void *>(offsetof(ModelVertex, normal)));
    gl::EnableVertexAttribArray(2);
    gl::VertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride,
                            reinterpret_cast<const void *>(offsetof(ModelVertex, u)));

    // 先解绑 VAO 再解绑 EBO —— 顺序反了会把 VAO 里记录的索引缓冲一起清掉
    gl::BindVertexArray(0);
    gl::BindBuffer(GL_ARRAY_BUFFER, 0);
    gl::BindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);

    m_indexCount = static_cast<int>(indices.size());
    m_hasUv      = true;
    m_hasNormal  = true;

    BT_INFO("mesh uploaded: %d verts, %d tris",
            static_cast<int>(vertices.size()), m_indexCount / 3);
    return true;
}

void Mesh::draw(const Mat4 &viewProj, const Mat4 &model, const Texture2D *diffuse,
                const Vec3 &tint, float brightness, const Vec3 &lightDir,
                bool alphaTest) const {
    if (!valid() || !g_program) return;

    glEnable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);

    gl::UseProgram(g_program);
    if (g_uVP     >= 0) gl::UniformMatrix4fv(g_uVP, 1, GL_FALSE, viewProj.m);
    if (g_uModel  >= 0) gl::UniformMatrix4fv(g_uModel, 1, GL_FALSE, model.m);
    if (g_uTint   >= 0) gl::Uniform3f(g_uTint, tint.x, tint.y, tint.z);
    if (g_uLight  >= 0) gl::Uniform3f(g_uLight, lightDir.x, lightDir.y, lightDir.z);
    if (g_uBright >= 0) gl::Uniform1f(g_uBright, brightness);
    if (g_uAlphaTest >= 0) gl::Uniform1i(g_uAlphaTest, alphaTest ? 1 : 0);

    const bool useTex = (diffuse && diffuse->valid());
    if (g_uUseTex >= 0) gl::Uniform1i(g_uUseTex, useTex ? 1 : 0);
    if (useTex && g_uTex >= 0) {
        gl::ActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, diffuse->id());
        gl::Uniform1i(g_uTex, 0);
    }

    gl::BindVertexArray(m_vao);
    glDrawElements(GL_TRIANGLES, m_indexCount, GL_UNSIGNED_INT, nullptr);
    gl::BindVertexArray(0);

    glBindTexture(GL_TEXTURE_2D, 0);
    gl::UseProgram(0);
}

void Mesh::destroy() {
    if (m_ebo) { gl::DeleteBuffers(1, &m_ebo); m_ebo = 0; }
    if (m_vbo) { gl::DeleteBuffers(1, &m_vbo); m_vbo = 0; }
    if (m_vao && gl::DeleteVertexArrays) { gl::DeleteVertexArrays(1, &m_vao); m_vao = 0; }
    m_indexCount = 0;
}

void Mesh::shutdownShared() {
    if (g_program) { gl::DeleteProgram(g_program); g_program = 0; }
    g_uVP = g_uModel = g_uTint = g_uLight = g_uBright = g_uUseTex = g_uTex = g_uAlphaTest = -1;
}

} // namespace bt
