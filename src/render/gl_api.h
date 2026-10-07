// ============================================================================
//  gl_api.h — 最小 OpenGL 入口点加载器
//
//  设计约束（《技术架构设计文档》三、技术栈）：
//    - 渲染层自研，不依赖任何商业引擎
//    - 不引入 GLEW / GLAD / GLFW / SDL 等第三方库
//    - 只加载渲染器实际用到的 2.0+ 入口点，全部经 wglGetProcAddress 获取
//
//  GL 1.1 的符号（glClear / glEnable / glViewport / glDrawArrays …）由链接期
//  从 opengl32.dll 解析，无需动态加载。
//  MinGW 自带的 <GL/gl.h> 只覆盖到 1.1，因此 2.0+ 的函数指针类型必须在此声明。
// ============================================================================
#pragma once
#include <windows.h>
#include <GL/gl.h>
#include <cstddef>

// ---- GL 1.1 头文件缺少的基础类型（与 OpenGL 规范定义一致）----
typedef char      GLchar;
typedef ptrdiff_t GLsizeiptr;
typedef ptrdiff_t GLintptr;

#ifndef APIENTRY
#define APIENTRY WINAPI
#endif

// ---- 1.5+ 常量（GL/gl.h 只有 1.1，缺失的补齐）----
#ifndef GL_ARRAY_BUFFER
#define GL_ARRAY_BUFFER 0x8892
#endif
#ifndef GL_ELEMENT_ARRAY_BUFFER
#define GL_ELEMENT_ARRAY_BUFFER 0x8893
#endif
#ifndef GL_STATIC_DRAW
#define GL_STATIC_DRAW 0x88E4
#endif
#ifndef GL_DYNAMIC_DRAW
#define GL_DYNAMIC_DRAW 0x88E8
#endif
#ifndef GL_VERTEX_SHADER
#define GL_VERTEX_SHADER 0x8B31
#endif
#ifndef GL_FRAGMENT_SHADER
#define GL_FRAGMENT_SHADER 0x8B30
#endif
#ifndef GL_COMPILE_STATUS
#define GL_COMPILE_STATUS 0x8B81
#endif
#ifndef GL_LINK_STATUS
#define GL_LINK_STATUS 0x8B82
#endif
#ifndef GL_INFO_LOG_LENGTH
#define GL_INFO_LOG_LENGTH 0x8B84
#endif
#ifndef GL_MULTISAMPLE
#define GL_MULTISAMPLE 0x809D
#endif
#ifndef GL_LINE_SMOOTH
#define GL_LINE_SMOOTH 0x0B20
#endif
#ifndef GL_LEQUAL
#define GL_LEQUAL 0x0203
#endif
#ifndef GL_NO_ERROR
#define GL_NO_ERROR 0
#endif
#ifndef GL_SHADING_LANGUAGE_VERSION
#define GL_SHADING_LANGUAGE_VERSION 0x8B8C
#endif
// GL 1.3+ 常量（贴图单元 / 环绕模式），GL/gl.h 未提供
#ifndef GL_TEXTURE0
#define GL_TEXTURE0 0x84C0
#endif
#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif
#ifndef GL_TEXTURE_MAX_LEVEL
#define GL_TEXTURE_MAX_LEVEL 0x813D
#endif

// ---- 2.0+ 函数指针类型（MinGW 的 GL/gl.h 未提供）----
typedef void  (APIENTRY *PFNGLGENBUFFERSPROC)(GLsizei, GLuint *);
typedef void  (APIENTRY *PFNGLBINDBUFFERPROC)(GLenum, GLuint);
typedef void  (APIENTRY *PFNGLBUFFERDATAPROC)(GLenum, GLsizeiptr, const void *, GLenum);
typedef void  (APIENTRY *PFNGLBUFFERSUBDATAPROC)(GLenum, GLintptr, GLsizeiptr, const void *);
typedef void  (APIENTRY *PFNGLDELETEBUFFERSPROC)(GLsizei, const GLuint *);

typedef GLuint (APIENTRY *PFNGLCREATESHADERPROC)(GLenum);
typedef void   (APIENTRY *PFNGLSHADERSOURCEPROC)(GLuint, GLsizei, const GLchar *const *, const GLint *);
typedef void   (APIENTRY *PFNGLCOMPILESHADERPROC)(GLuint);
typedef void   (APIENTRY *PFNGLGETSHADERIVPROC)(GLuint, GLenum, GLint *);
typedef void   (APIENTRY *PFNGLGETSHADERINFOLOGPROC)(GLuint, GLsizei, GLsizei *, GLchar *);
typedef void   (APIENTRY *PFNGLDELETESHADERPROC)(GLuint);

typedef GLuint (APIENTRY *PFNGLCREATEPROGRAMPROC)(void);
typedef void   (APIENTRY *PFNGLATTACHSHADERPROC)(GLuint, GLuint);
typedef void   (APIENTRY *PFNGLLINKPROGRAMPROC)(GLuint);
typedef void   (APIENTRY *PFNGLGETPROGRAMIVPROC)(GLuint, GLenum, GLint *);
typedef void   (APIENTRY *PFNGLGETPROGRAMINFOLOGPROC)(GLuint, GLsizei, GLsizei *, GLchar *);
typedef void   (APIENTRY *PFNGLUSEPROGRAMPROC)(GLuint);
typedef void   (APIENTRY *PFNGLDELETEPROGRAMPROC)(GLuint);
typedef void   (APIENTRY *PFNGLBINDATTRIBLOCATIONPROC)(GLuint, GLuint, const GLchar *);

typedef GLint  (APIENTRY *PFNGLGETUNIFORMLOCATIONPROC)(GLuint, const GLchar *);
typedef void   (APIENTRY *PFNGLUNIFORMMATRIX4FVPROC)(GLint, GLsizei, GLboolean, const GLfloat *);
typedef void   (APIENTRY *PFNGLUNIFORM3FPROC)(GLint, GLfloat, GLfloat, GLfloat);
typedef void   (APIENTRY *PFNGLUNIFORM1FPROC)(GLint, GLfloat);
typedef void   (APIENTRY *PFNGLUNIFORM1IPROC)(GLint, GLint);

typedef void   (APIENTRY *PFNGLGENVERTEXARRAYSPROC)(GLsizei, GLuint *);
typedef void   (APIENTRY *PFNGLBINDVERTEXARRAYPROC)(GLuint);
typedef void   (APIENTRY *PFNGLDELETEVERTEXARRAYSPROC)(GLsizei, const GLuint *);
typedef void   (APIENTRY *PFNGLENABLEVERTEXATTRIBARRAYPROC)(GLuint);
typedef void   (APIENTRY *PFNGLDISABLEVERTEXATTRIBARRAYPROC)(GLuint);
typedef void   (APIENTRY *PFNGLVERTEXATTRIBPOINTERPROC)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void *);

typedef void   (APIENTRY *PFNGLACTIVETEXTUREPROC)(GLenum);
typedef void   (APIENTRY *PFNGLGENERATEMIPMAPPROC)(GLenum);

// ---- WGL 扩展常量 ----
#define WGL_CONTEXT_MAJOR_VERSION_ARB      0x2091
#define WGL_CONTEXT_MINOR_VERSION_ARB      0x2092
#define WGL_CONTEXT_PROFILE_MASK_ARB       0x9126
#define WGL_CONTEXT_CORE_PROFILE_BIT_ARB   0x00000001
#define WGL_CONTEXT_FLAGS_ARB              0x2094
#define WGL_CONTEXT_FORWARD_COMPATIBLE_BIT_ARB 0x0002
#define WGL_DRAW_TO_WINDOW_ARB             0x2001
#define WGL_ACCELERATION_ARB               0x2003
#define WGL_SUPPORT_OPENGL_ARB             0x2010
#define WGL_DOUBLE_BUFFER_ARB              0x2011
#define WGL_PIXEL_TYPE_ARB                 0x2013
#define WGL_COLOR_BITS_ARB                 0x2014
#define WGL_ALPHA_BITS_ARB                 0x201B
#define WGL_DEPTH_BITS_ARB                 0x2022
#define WGL_STENCIL_BITS_ARB               0x2023
#define WGL_FULL_ACCELERATION_ARB          0x2027
#define WGL_TYPE_RGBA_ARB                  0x202B
#define WGL_SAMPLE_BUFFERS_ARB             0x2041
#define WGL_SAMPLES_ARB                    0x2042

typedef HGLRC (APIENTRY *PFNWGLCREATECONTEXTATTRIBSARBPROC)(HDC, HGLRC, const int *);
typedef BOOL  (APIENTRY *PFNWGLCHOOSEPIXELFORMATARBPROC)(HDC, const int *, const FLOAT *,
                                                         UINT, int *, UINT *);
typedef BOOL  (APIENTRY *PFNWGLSWAPINTERVALEXTPROC)(int);

namespace bt {
namespace gl {

// ---- 2.0+ 入口点 ----
extern PFNGLGENBUFFERSPROC            GenBuffers;
extern PFNGLBINDBUFFERPROC            BindBuffer;
extern PFNGLBUFFERDATAPROC            BufferData;
extern PFNGLBUFFERSUBDATAPROC         BufferSubData;
extern PFNGLDELETEBUFFERSPROC         DeleteBuffers;

extern PFNGLCREATESHADERPROC          CreateShader;
extern PFNGLSHADERSOURCEPROC          ShaderSource;
extern PFNGLCOMPILESHADERPROC         CompileShader;
extern PFNGLGETSHADERIVPROC           GetShaderiv;
extern PFNGLGETSHADERINFOLOGPROC      GetShaderInfoLog;
extern PFNGLDELETESHADERPROC          DeleteShader;

extern PFNGLCREATEPROGRAMPROC         CreateProgram;
extern PFNGLATTACHSHADERPROC          AttachShader;
extern PFNGLLINKPROGRAMPROC           LinkProgram;
extern PFNGLGETPROGRAMIVPROC          GetProgramiv;
extern PFNGLGETPROGRAMINFOLOGPROC     GetProgramInfoLog;
extern PFNGLUSEPROGRAMPROC            UseProgram;
extern PFNGLDELETEPROGRAMPROC         DeleteProgram;
extern PFNGLBINDATTRIBLOCATIONPROC    BindAttribLocation;

extern PFNGLGETUNIFORMLOCATIONPROC    GetUniformLocation;
extern PFNGLUNIFORMMATRIX4FVPROC      UniformMatrix4fv;
extern PFNGLUNIFORM3FPROC             Uniform3f;
extern PFNGLUNIFORM1FPROC             Uniform1f;
extern PFNGLUNIFORM1IPROC             Uniform1i;

extern PFNGLGENVERTEXARRAYSPROC       GenVertexArrays;
extern PFNGLBINDVERTEXARRAYPROC       BindVertexArray;
extern PFNGLDELETEVERTEXARRAYSPROC    DeleteVertexArrays;
extern PFNGLENABLEVERTEXATTRIBARRAYPROC EnableVertexAttribArray;
extern PFNGLVERTEXATTRIBPOINTERPROC   VertexAttribPointer;

extern PFNGLACTIVETEXTUREPROC         ActiveTexture;
extern PFNGLGENERATEMIPMAPPROC        GenerateMipmap;

// WGL 扩展
extern PFNWGLCREATECONTEXTATTRIBSARBPROC wglCreateContextAttribsARB;
extern PFNWGLCHOOSEPIXELFORMATARBPROC    wglChoosePixelFormatARB;
extern PFNWGLSWAPINTERVALEXTPROC         wglSwapIntervalEXT;

// 加载全部入口点；返回缺失的个数（0 表示完备）
int  loadAll(void *opengl32Module);

} // namespace gl
} // namespace bt
