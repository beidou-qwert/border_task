// ============================================================================
//  ui_renderer.cpp — 2D 界面批次渲染实现
// ============================================================================
#include "ui_renderer.h"
#include "../core/log.h"

#include <cmath>
#include <cstdio>

#ifndef GL_TEXTURE0
#define GL_TEXTURE0 0x84C0
#endif
#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif
#ifndef GL_REPEAT
#define GL_REPEAT 0x2901
#endif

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
        BT_ERR("ui shader compile failed (%s): %s",
               type == GL_VERTEX_SHADER ? "vertex" : "fragment", log);
        gl::DeleteShader(sh);
        return 0;
    }
    return sh;
}

// 像素级吸附：像素字体放大后必须落在整数边界上，否则格子错位、边缘发虚
inline float snap(float v) { return std::floor(v + 0.5f); }

} // namespace

bool UIRenderer::init() {
    if (!gl::CreateShader || !gl::GenBuffers) {
        BT_ERR("ui renderer init aborted: required GL entry points missing");
        return false;
    }
    if (!buildProgram()) return false;

    gl::GenBuffers(1, &m_vbo);
    if (gl::GenVertexArrays) {
        gl::GenVertexArrays(1, &m_vao);
        gl::BindVertexArray(m_vao);
        gl::BindBuffer(GL_ARRAY_BUFFER, m_vbo);
        gl::EnableVertexAttribArray(0);
        gl::EnableVertexAttribArray(1);
        gl::EnableVertexAttribArray(2);
        const GLsizei stride = 8 * sizeof(float);
        gl::VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void *>(0));
        gl::VertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void *>(2 * sizeof(float)));
        gl::VertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void *>(4 * sizeof(float)));
        gl::BindVertexArray(0);
    }

    m_vertices.reserve(8 * 4096);
    BT_INFO("ui renderer ready");
    return true;
}

bool UIRenderer::buildProgram() {
    const char *ver = reinterpret_cast<const char *>(glGetString(GL_VERSION));
    int major = 0, minor = 0;
    if (ver) std::sscanf(ver, "%d.%d", &major, &minor);

    int glsl = 120;
    if (major > 3 || (major == 3 && minor >= 3)) glsl = 330;
    else if (major == 3 && minor == 2)           glsl = 150;
    else if (major == 3)                         glsl = 130;

    char vsrc[1024];
    char fsrc[1400];

    if (glsl >= 130) {
        const char *profile = (glsl == 330) ? " core" : (glsl == 150 ? " core" : "");
        std::snprintf(vsrc, sizeof(vsrc),
            "#version %d%s\n"
            "in vec2 aPos;\n"
            "in vec2 aUV;\n"
            "in vec4 aColor;\n"
            "uniform mat4 uProj;\n"
            "out vec2 vUV;\n"
            "out vec4 vColor;\n"
            "void main() {\n"
            "    vUV = aUV;\n"
            "    vColor = aColor;\n"
            "    gl_Position = uProj * vec4(aPos, 0.0, 1.0);\n"
            "}\n", glsl, profile);

        std::snprintf(fsrc, sizeof(fsrc),
            "#version %d%s\n"
            "in vec2 vUV;\n"
            "in vec4 vColor;\n"
            "uniform sampler2D uTex;\n"
            "uniform int uTexMode;\n"
            "out vec4 fragColor;\n"
            "void main() {\n"
            "    vec4 t = texture(uTex, vUV);\n"
            "    if (uTexMode == 1) fragColor = t * vColor;\n"
            "    else               fragColor = vec4(vColor.rgb, vColor.a * t.a);\n"
            "}\n", glsl, profile);
    } else {
        std::snprintf(vsrc, sizeof(vsrc),
            "#version 120\n"
            "attribute vec2 aPos;\n"
            "attribute vec2 aUV;\n"
            "attribute vec4 aColor;\n"
            "uniform mat4 uProj;\n"
            "varying vec2 vUV;\n"
            "varying vec4 vColor;\n"
            "void main() {\n"
            "    vUV = aUV;\n"
            "    vColor = aColor;\n"
            "    gl_Position = uProj * vec4(aPos, 0.0, 1.0);\n"
            "}\n");

        std::snprintf(fsrc, sizeof(fsrc),
            "#version 120\n"
            "varying vec2 vUV;\n"
            "varying vec4 vColor;\n"
            "uniform sampler2D uTex;\n"
            "uniform int uTexMode;\n"
            "void main() {\n"
            "    vec4 t = texture2D(uTex, vUV);\n"
            "    if (uTexMode == 1) gl_FragColor = t * vColor;\n"
            "    else               gl_FragColor = vec4(vColor.rgb, vColor.a * t.a);\n"
            "}\n");
    }

    GLuint vs = compileShader(GL_VERTEX_SHADER, vsrc);
    if (!vs) return false;
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, fsrc);
    if (!fs) { gl::DeleteShader(vs); return false; }

    m_program = gl::CreateProgram();
    gl::AttachShader(m_program, vs);
    gl::AttachShader(m_program, fs);
    gl::BindAttribLocation(m_program, 0, "aPos");
    gl::BindAttribLocation(m_program, 1, "aUV");
    gl::BindAttribLocation(m_program, 2, "aColor");
    gl::LinkProgram(m_program);

    GLint ok = 0;
    gl::GetProgramiv(m_program, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048] = {};
        GLsizei len = 0;
        gl::GetProgramInfoLog(m_program, sizeof(log) - 1, &len, log);
        BT_ERR("ui program link failed: %s", log);
        gl::DeleteShader(vs);
        gl::DeleteShader(fs);
        gl::DeleteProgram(m_program);
        m_program = 0;
        return false;
    }
    gl::DeleteShader(vs);
    gl::DeleteShader(fs);

    m_uProj    = gl::GetUniformLocation(m_program, "uProj");
    m_uTex     = gl::GetUniformLocation(m_program, "uTex");
    m_uTexMode = gl::GetUniformLocation(m_program, "uTexMode");
    BT_INFO("ui shader GLSL target: %d", glsl);
    return true;
}

void UIRenderer::shutdown() {
    if (m_vbo) { gl::DeleteBuffers(1, &m_vbo); m_vbo = 0; }
    if (m_vao && gl::DeleteVertexArrays) { gl::DeleteVertexArrays(1, &m_vao); m_vao = 0; }
    if (m_program) { gl::DeleteProgram(m_program); m_program = 0; }
}

// ---------------------------------------------------------------------------
//  帧
// ---------------------------------------------------------------------------
void UIRenderer::begin(int width, int height, Font &font) {
    m_font    = &font;
    m_width   = width;
    m_height  = height;
    m_vertices.clear();
    m_stats = UIStats{};

    m_curTex  = static_cast<GLuint>(font.texture());
    m_curMode = 0;
    m_textScale = 1.0f;      // 每帧回到默认，避免上一帧的字号漏到这一帧

    // 屏幕空间 -> NDC：(0,0) 左上，(w,h) 右下。列主序。
    for (int i = 0; i < 16; ++i) m_proj[i] = 0.0f;
    m_proj[0]  =  2.0f / static_cast<float>(width);
    m_proj[5]  = -2.0f / static_cast<float>(height);
    m_proj[10] = -1.0f;
    m_proj[12] = -1.0f;
    m_proj[13] =  1.0f;
    m_proj[15] =  1.0f;
}

void UIRenderer::end() {
    flush();
}

void UIRenderer::setFont(Font &font) {
    if (m_font == &font) return;
    flush();                 // 换纹理前先把已有顶点画掉
    m_font    = &font;
    m_curTex  = static_cast<GLuint>(font.texture());
    m_curMode = 0;
}

void UIRenderer::setTextScale(float s) {
    if (s < 0.25f) s = 0.25f;
    if (s > 8.0f)  s = 8.0f;
    m_textScale = s;
}

// ---------------------------------------------------------------------------
//  批次状态
// ---------------------------------------------------------------------------
void UIRenderer::useState(unsigned int texture, int mode) {
    if (m_curTex == texture && m_curMode == mode) return;
    flush();
    m_curTex  = texture;
    m_curMode = mode;
}

void UIRenderer::pushVertex(float x, float y, float u, float v, const Color &c) {
    m_vertices.push_back(x);
    m_vertices.push_back(y);
    m_vertices.push_back(u);
    m_vertices.push_back(v);
    m_vertices.push_back(c.r);
    m_vertices.push_back(c.g);
    m_vertices.push_back(c.b);
    m_vertices.push_back(c.a);
}

// ---------------------------------------------------------------------------
//  图元
// ---------------------------------------------------------------------------
void UIRenderer::rect(float x, float y, float w, float h, const Color &c) {
    if (!m_font || w <= 0.0f || h <= 0.0f) return;
    useState(m_font->texture(), 0);

    const float u = m_font->whiteU();
    const float v = m_font->whiteV();

    pushVertex(x,     y,     u, v, c);
    pushVertex(x + w, y,     u, v, c);
    pushVertex(x + w, y + h, u, v, c);

    pushVertex(x,     y,     u, v, c);
    pushVertex(x + w, y + h, u, v, c);
    pushVertex(x,     y + h, u, v, c);

    m_stats.quads += 1;
}

void UIRenderer::rectOutline(float x, float y, float w, float h, float t, const Color &c) {
    rect(x, y, w, t, c);                       // 上
    rect(x, y + h - t, w, t, c);               // 下
    rect(x, y + t, t, h - 2 * t, c);           // 左
    rect(x + w - t, y + t, t, h - 2 * t, c);   // 右
}

void UIRenderer::texQuad(unsigned int texture, float x, float y, float w, float h,
                         float u0, float v0, float u1, float v1, const Color &c) {
    if (!texture || w <= 0.0f || h <= 0.0f) return;
    useState(texture, 1);

    pushVertex(x,     y,     u0, v0, c);
    pushVertex(x + w, y,     u1, v0, c);
    pushVertex(x + w, y + h, u1, v1, c);

    pushVertex(x,     y,     u0, v0, c);
    pushVertex(x + w, y + h, u1, v1, c);
    pushVertex(x,     y + h, u0, v1, c);

    m_stats.quads += 1;
}

// ---------------------------------------------------------------------------
//  文字
// ---------------------------------------------------------------------------
void UIRenderer::drawText(float x, float baselineY, const char *utf8, const Color &c) {
    if (!m_font || !utf8) return;
    useState(m_font->texture(), 0);

    const float s = m_textScale;
    float pen = x;
    int i = 0;
    while (true) {
        const uint32_t cp = Font::nextCodepoint(utf8, i);
        if (cp == 0) break;
        const Font::Glyph *g = m_font->glyph(cp);
        if (!g) continue;

        if (g->w > 0.0f && g->h > 0.0f) {
            // 吸附到整数像素：像素字体放大后必须整格对齐
            const float gx = snap(pen + g->ox * s);
            const float gy = snap(baselineY + g->oy * s);
            const float gw = snap(g->w * s);
            const float gh = snap(g->h * s);

            pushVertex(gx,      gy,      g->u0, g->v0, c);
            pushVertex(gx + gw, gy,      g->u1, g->v0, c);
            pushVertex(gx + gw, gy + gh, g->u1, g->v1, c);

            pushVertex(gx,      gy,      g->u0, g->v0, c);
            pushVertex(gx + gw, gy + gh, g->u1, g->v1, c);
            pushVertex(gx,      gy + gh, g->u0, g->v1, c);

            m_stats.quads += 1;
        }
        pen += g->advance * s;
    }
}

float UIRenderer::text(float x, float baselineY, const char *utf8, const Color &c) {
    drawText(x, baselineY, utf8, c);
    return x + textWidth(utf8);
}

float UIRenderer::textCentered(float centerX, float baselineY, const char *utf8, const Color &c) {
    const float w = textWidth(utf8);
    const float x = centerX - w * 0.5f;
    drawText(x, baselineY, utf8, c);
    return x;
}

float UIRenderer::textRight(float rightX, float baselineY, const char *utf8, const Color &c) {
    const float w = textWidth(utf8);
    const float x = rightX - w;
    drawText(x, baselineY, utf8, c);
    return x;
}

void UIRenderer::textRotated(float centerX, float centerY, float angleDeg,
                             const char *utf8, const Color &c) {
    if (!m_font || !utf8) return;
    useState(m_font->texture(), 0);

    const float s  = m_textScale;
    const float w  = m_font->textWidth(utf8) * s;
    const float a  = angleDeg * 3.14159265f / 180.0f;
    const float ca = std::cos(a);
    const float sa = std::sin(a);

    // 局部坐标系：原点放在文字视觉中心，基线抬到中心上方
    const float baseLocal = static_cast<float>(m_font->pixelHeight()) * s * 0.36f;

    auto emit = [&](float lx, float ly, float u, float v) {
        pushVertex(centerX + lx * ca - ly * sa, centerY + lx * sa + ly * ca, u, v, c);
    };

    float pen = -w * 0.5f;
    int i = 0;
    while (true) {
        const uint32_t cp = Font::nextCodepoint(utf8, i);
        if (cp == 0) break;
        const Font::Glyph *g = m_font->glyph(cp);
        if (!g) continue;

        if (g->w > 0.0f && g->h > 0.0f) {
            const float x0 = pen + g->ox * s;
            const float y0 = baseLocal + g->oy * s;
            const float x1 = x0 + g->w * s;
            const float y1 = y0 + g->h * s;

            emit(x0, y0, g->u0, g->v0);
            emit(x1, y0, g->u1, g->v0);
            emit(x1, y1, g->u1, g->v1);

            emit(x0, y0, g->u0, g->v0);
            emit(x1, y1, g->u1, g->v1);
            emit(x0, y1, g->u0, g->v1);

            m_stats.quads += 1;
        }
        pen += g->advance * s;
    }
}

float UIRenderer::textWidth(const char *utf8) const {
    return m_font ? m_font->textWidth(utf8) * m_textScale : 0.0f;
}

// ---------------------------------------------------------------------------
//  提交
// ---------------------------------------------------------------------------
void UIRenderer::flush() {
    if (m_vertices.empty() || !m_program || !m_font) return;

    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    gl::UseProgram(m_program);
    gl::UniformMatrix4fv(m_uProj, 1, GL_FALSE, m_proj);
    if (m_uTex >= 0)     gl::Uniform1i(m_uTex, 0);
    if (m_uTexMode >= 0) gl::Uniform1i(m_uTexMode, m_curMode);
    if (gl::ActiveTexture) gl::ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_curTex ? m_curTex : static_cast<GLuint>(m_font->texture()));

    if (m_vao) gl::BindVertexArray(m_vao);
    gl::BindBuffer(GL_ARRAY_BUFFER, m_vbo);

    const GLsizeiptr bytes = static_cast<GLsizeiptr>(m_vertices.size() * sizeof(float));
    gl::BufferData(GL_ARRAY_BUFFER, bytes, m_vertices.data(), GL_DYNAMIC_DRAW);

    if (!m_vao) {
        gl::EnableVertexAttribArray(0);
        gl::EnableVertexAttribArray(1);
        gl::EnableVertexAttribArray(2);
        const GLsizei stride = 8 * sizeof(float);
        gl::VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void *>(0));
        gl::VertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void *>(2 * sizeof(float)));
        gl::VertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void *>(4 * sizeof(float)));
    }

    const GLsizei count = static_cast<GLsizei>(m_vertices.size() / 8);
    glDrawArrays(GL_TRIANGLES, 0, count);

    m_stats.drawCalls += 1;
    m_stats.vertices  += count;

    if (m_vao) gl::BindVertexArray(0);
    glBindTexture(GL_TEXTURE_2D, 0);
    gl::UseProgram(0);

    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);

    // 顶点留在缓冲里无意义，清掉防止下帧重复提交
    m_vertices.clear();
}

} // namespace bt
