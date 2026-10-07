// ============================================================================
//  gl_api.cpp — OpenGL 入口点加载实现
//  取址策略：先 wglGetProcAddress，失败再回退 GetProcAddress(opengl32)。
//  注意：部分驱动对不存在的扩展会返回 0x1/0x2/0x3/-1 这类哨兵值，需过滤。
// ============================================================================
#include "gl_api.h"
#include "../core/log.h"

namespace bt {
namespace gl {

PFNGLGENBUFFERSPROC            GenBuffers            = nullptr;
PFNGLBINDBUFFERPROC            BindBuffer            = nullptr;
PFNGLBUFFERDATAPROC            BufferData            = nullptr;
PFNGLBUFFERSUBDATAPROC         BufferSubData         = nullptr;
PFNGLDELETEBUFFERSPROC         DeleteBuffers         = nullptr;

PFNGLCREATESHADERPROC          CreateShader          = nullptr;
PFNGLSHADERSOURCEPROC          ShaderSource          = nullptr;
PFNGLCOMPILESHADERPROC         CompileShader         = nullptr;
PFNGLGETSHADERIVPROC           GetShaderiv           = nullptr;
PFNGLGETSHADERINFOLOGPROC      GetShaderInfoLog      = nullptr;
PFNGLDELETESHADERPROC          DeleteShader          = nullptr;

PFNGLCREATEPROGRAMPROC         CreateProgram         = nullptr;
PFNGLATTACHSHADERPROC          AttachShader          = nullptr;
PFNGLLINKPROGRAMPROC           LinkProgram           = nullptr;
PFNGLGETPROGRAMIVPROC          GetProgramiv          = nullptr;
PFNGLGETPROGRAMINFOLOGPROC     GetProgramInfoLog     = nullptr;
PFNGLUSEPROGRAMPROC            UseProgram            = nullptr;
PFNGLDELETEPROGRAMPROC         DeleteProgram         = nullptr;
PFNGLBINDATTRIBLOCATIONPROC    BindAttribLocation    = nullptr;

PFNGLGETUNIFORMLOCATIONPROC    GetUniformLocation    = nullptr;
PFNGLUNIFORMMATRIX4FVPROC      UniformMatrix4fv      = nullptr;
PFNGLUNIFORM3FPROC             Uniform3f             = nullptr;
PFNGLUNIFORM1FPROC             Uniform1f             = nullptr;
PFNGLUNIFORM1IPROC             Uniform1i             = nullptr;

PFNGLGENVERTEXARRAYSPROC       GenVertexArrays       = nullptr;
PFNGLBINDVERTEXARRAYPROC       BindVertexArray       = nullptr;
PFNGLDELETEVERTEXARRAYSPROC    DeleteVertexArrays    = nullptr;
PFNGLENABLEVERTEXATTRIBARRAYPROC EnableVertexAttribArray = nullptr;
PFNGLVERTEXATTRIBPOINTERPROC   VertexAttribPointer   = nullptr;

PFNGLACTIVETEXTUREPROC         ActiveTexture         = nullptr;
PFNGLGENERATEMIPMAPPROC        GenerateMipmap        = nullptr;

PFNWGLCREATECONTEXTATTRIBSARBPROC wglCreateContextAttribsARB = nullptr;
PFNWGLCHOOSEPIXELFORMATARBPROC    wglChoosePixelFormatARB    = nullptr;
PFNWGLSWAPINTERVALEXTPROC         wglSwapIntervalEXT         = nullptr;

namespace {

void *resolve(const char *name, void *module) {
    void *p = reinterpret_cast<void *>(wglGetProcAddress(name));
    // 过滤驱动返回的哨兵值
    if (p == nullptr || p == reinterpret_cast<void *>(1) ||
        p == reinterpret_cast<void *>(2) || p == reinterpret_cast<void *>(3) ||
        p == reinterpret_cast<void *>(static_cast<intptr_t>(-1))) {
        p = nullptr;
    }
    if (p == nullptr && module != nullptr) {
        p = reinterpret_cast<void *>(GetProcAddress(static_cast<HMODULE>(module), name));
    }
    return p;
}

int g_missing = 0;

template <typename T>
void load(const char *name, T &fn, void *module) {
    fn = reinterpret_cast<T>(resolve(name, module));
    if (fn == nullptr) {
        ++g_missing;
        BT_WARN("missing GL entry: %s", name);
    }
}

} // namespace

int loadAll(void *opengl32Module) {
    g_missing = 0;

    load("glGenBuffers",             GenBuffers,             opengl32Module);
    load("glBindBuffer",             BindBuffer,             opengl32Module);
    load("glBufferData",             BufferData,             opengl32Module);
    load("glBufferSubData",          BufferSubData,          opengl32Module);
    load("glDeleteBuffers",          DeleteBuffers,          opengl32Module);

    load("glCreateShader",           CreateShader,           opengl32Module);
    load("glShaderSource",           ShaderSource,           opengl32Module);
    load("glCompileShader",          CompileShader,          opengl32Module);
    load("glGetShaderiv",            GetShaderiv,            opengl32Module);
    load("glGetShaderInfoLog",       GetShaderInfoLog,       opengl32Module);
    load("glDeleteShader",           DeleteShader,           opengl32Module);

    load("glCreateProgram",          CreateProgram,          opengl32Module);
    load("glAttachShader",           AttachShader,           opengl32Module);
    load("glLinkProgram",            LinkProgram,            opengl32Module);
    load("glGetProgramiv",           GetProgramiv,           opengl32Module);
    load("glGetProgramInfoLog",      GetProgramInfoLog,      opengl32Module);
    load("glUseProgram",             UseProgram,             opengl32Module);
    load("glDeleteProgram",          DeleteProgram,          opengl32Module);
    load("glBindAttribLocation",     BindAttribLocation,     opengl32Module);

    load("glGetUniformLocation",     GetUniformLocation,     opengl32Module);
    load("glUniformMatrix4fv",       UniformMatrix4fv,       opengl32Module);
    load("glUniform3f",              Uniform3f,              opengl32Module);
    load("glUniform1f",              Uniform1f,              opengl32Module);
    load("glUniform1i",              Uniform1i,              opengl32Module);

    load("glGenVertexArrays",        GenVertexArrays,        opengl32Module);
    load("glBindVertexArray",        BindVertexArray,        opengl32Module);
    load("glDeleteVertexArrays",     DeleteVertexArrays,     opengl32Module);
    load("glEnableVertexAttribArray", EnableVertexAttribArray, opengl32Module);
    load("glVertexAttribPointer",    VertexAttribPointer,    opengl32Module);

    load("glActiveTexture",          ActiveTexture,          opengl32Module);
    load("glGenerateMipmap",         GenerateMipmap,         opengl32Module);

    load("wglCreateContextAttribsARB", wglCreateContextAttribsARB, opengl32Module);
    load("wglChoosePixelFormatARB",    wglChoosePixelFormatARB,    opengl32Module);
    load("wglSwapIntervalEXT",         wglSwapIntervalEXT,         opengl32Module);

    return g_missing;
}

} // namespace gl
} // namespace bt
