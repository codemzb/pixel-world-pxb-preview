// gl_loader.h
//
// Minimal runtime GL loader for the fixed-function GL calls and OpenGL 2.0/2.1
// VBO/shader entry points used by the 2D texture and 3D voxel renderers.
//
// Resolved at runtime via SDL_GL_GetProcAddress so no glad dependency is needed.
// Dear ImGui's OpenGL3 backend uses its own embedded loader in a separate TU.
//
#pragma once

#include <SDL3/SDL.h>
#include <cstddef>

#ifndef APIENTRY
#define APIENTRY
#endif

// Minimal GL typedefs (avoids pulling in system GL headers).
typedef unsigned int   GLenum;
typedef int            GLint;
typedef int            GLsizei;
typedef unsigned int   GLbitfield;
typedef float          GLfloat;
typedef float          GLclampf;
typedef unsigned char  GLboolean;
typedef unsigned int   GLuint;
typedef unsigned short GLushort;
typedef char           GLchar;
typedef void           GLvoid;
typedef std::ptrdiff_t GLsizeiptr;
typedef std::ptrdiff_t GLintptr;

#define GL_FALSE                  0u
#define GL_TRUE                   1u
#define GL_LINES                  0x0001u
#define GL_TRIANGLES              0x0004u
#define GL_DEPTH_BUFFER_BIT       0x00000100u
#define GL_COLOR_BUFFER_BIT       0x00004000u
#define GL_LESS                   0x0201u
#define GL_SRC_ALPHA              0x0302u
#define GL_ONE_MINUS_SRC_ALPHA    0x0303u
#define GL_BACK                   0x0405u
#define GL_CCW                    0x0901u
#define GL_CULL_FACE              0x0B44u
#define GL_DEPTH_TEST             0x0B71u
#define GL_BLEND                  0x0BE2u
#define GL_SCISSOR_TEST           0x0C11u
#define GL_UNPACK_ROW_LENGTH      0x0CF2u
#define GL_TEXTURE_2D             0x0DE1u
#define GL_UNSIGNED_BYTE          0x1401u
#define GL_UNSIGNED_SHORT         0x1403u
#define GL_FLOAT                  0x1406u
#define GL_RGBA                   0x1908u
#define GL_NEAREST                0x2600u
#define GL_TEXTURE_MAG_FILTER     0x2800u
#define GL_TEXTURE_MIN_FILTER     0x2801u
#define GL_TEXTURE_WRAP_S         0x2802u
#define GL_TEXTURE_WRAP_T         0x2803u
#define GL_REPEAT                 0x2901u
#define GL_CLAMP_TO_EDGE          0x812Fu
#define GL_ARRAY_BUFFER           0x8892u
#define GL_ELEMENT_ARRAY_BUFFER   0x8893u
#define GL_STATIC_DRAW            0x88E4u
#define GL_FRAGMENT_SHADER        0x8B30u
#define GL_VERTEX_SHADER          0x8B31u
#define GL_COMPILE_STATUS         0x8B81u
#define GL_LINK_STATUS            0x8B82u
#define GL_DEPTH_COMPONENT16      0x81A5u
#define GL_DEPTH_COMPONENT24      0x81A6u
#define GL_FRAMEBUFFER_BINDING    0x8CA6u
#define GL_FRAMEBUFFER_COMPLETE   0x8CD5u
#define GL_COLOR_ATTACHMENT0      0x8CE0u
#define GL_DEPTH_ATTACHMENT       0x8D00u
#define GL_FRAMEBUFFER            0x8D40u
#define GL_RENDERBUFFER           0x8D41u

// Base GL 1.1 (2D UI + textures)
typedef GLvoid (APIENTRY *PFNGLCLEARCOLOR)(GLclampf, GLclampf, GLclampf, GLclampf);
typedef GLvoid (APIENTRY *PFNGLCLEAR)(GLbitfield);
typedef GLvoid (APIENTRY *PFNGLVIEWPORT)(GLint, GLint, GLsizei, GLsizei);
typedef GLvoid (APIENTRY *PFNGLGENTEXTURES)(GLsizei, GLuint *);
typedef GLvoid (APIENTRY *PFNGLBINDTEXTURE)(GLenum, GLuint);
typedef GLvoid (APIENTRY *PFNGLTEXPARAMETERI)(GLenum, GLenum, GLint);
typedef GLvoid (APIENTRY *PFNGLPIXELSTOREI)(GLenum, GLint);
typedef GLvoid (APIENTRY *PFNGLTEXIMAGE2D)(GLenum, GLint, GLint, GLsizei, GLsizei,
                                           GLint, GLenum, GLenum, const GLvoid *);
typedef GLvoid (APIENTRY *PFNGLTEXSUBIMAGE2D)(GLenum, GLint, GLint, GLint, GLsizei, GLsizei,
                                              GLenum, GLenum, const GLvoid *);
typedef GLvoid (APIENTRY *PFNGLGETINTEGERV)(GLenum, GLint *);
typedef GLvoid (APIENTRY *PFNGLDELETETEXTURES)(GLsizei, const GLuint *);

// 3D state & draw (GL 1.1)
typedef GLvoid (APIENTRY *PFNGLENABLE)(GLenum);
typedef GLvoid (APIENTRY *PFNGLDISABLE)(GLenum);
typedef GLvoid (APIENTRY *PFNGLSCISSOR)(GLint, GLint, GLsizei, GLsizei);
typedef GLvoid (APIENTRY *PFNGLDEPTHFUNC)(GLenum);
typedef GLvoid (APIENTRY *PFNGLDEPTHMASK)(GLboolean);
typedef GLvoid (APIENTRY *PFNGLCULLFACE)(GLenum);
typedef GLvoid (APIENTRY *PFNGLFRONTFACE)(GLenum);
typedef GLvoid (APIENTRY *PFNGLBLENDFUNC)(GLenum, GLenum);
typedef GLvoid (APIENTRY *PFNGLDRAWELEMENTS)(GLenum, GLsizei, GLenum, const GLvoid *);
typedef GLvoid (APIENTRY *PFNGLDRAWARRAYS)(GLenum, GLint, GLsizei);
typedef GLvoid (APIENTRY *PFNGLLINEWIDTH)(GLfloat);

// VBO & shader (GL 2.0)
typedef GLvoid (APIENTRY *PFNGLGENBUFFERS)(GLsizei, GLuint *);
typedef GLvoid (APIENTRY *PFNGLDELETEBUFFERS)(GLsizei, const GLuint *);
typedef GLvoid (APIENTRY *PFNGLBINDBUFFER)(GLenum, GLuint);
typedef GLvoid (APIENTRY *PFNGLBUFFERDATA)(GLenum, GLsizeiptr, const GLvoid *, GLenum);
typedef GLuint (APIENTRY *PFNGLCREATESHADER)(GLenum);
typedef GLvoid (APIENTRY *PFNGLSHADERSOURCE)(GLuint, GLsizei, const GLchar *const *, const GLint *);
typedef GLvoid (APIENTRY *PFNGLCOMPILESHADER)(GLuint);
typedef GLvoid (APIENTRY *PFNGLGETSHADERIV)(GLuint, GLenum, GLint *);
typedef GLvoid (APIENTRY *PFNGLDELETESHADER)(GLuint);
typedef GLuint (APIENTRY *PFNGLCREATEPROGRAM)(void);
typedef GLvoid (APIENTRY *PFNGLATTACHSHADER)(GLuint, GLuint);
typedef GLvoid (APIENTRY *PFNGLLINKPROGRAM)(GLuint);
typedef GLvoid (APIENTRY *PFNGLGETPROGRAMIV)(GLuint, GLenum, GLint *);
typedef GLvoid (APIENTRY *PFNGLDELETEPROGRAM)(GLuint);
typedef GLvoid (APIENTRY *PFNGLUSEPROGRAM)(GLuint);
typedef GLint  (APIENTRY *PFNGLGETUNIFORMLOCATION)(GLuint, const GLchar *);
typedef GLvoid (APIENTRY *PFNGLUNIFORMMATRIX4FV)(GLint, GLsizei, GLboolean, const GLfloat *);
typedef GLvoid (APIENTRY *PFNGLUNIFORM3FV)(GLint, GLsizei, const GLfloat *);
typedef GLvoid (APIENTRY *PFNGLUNIFORM1F)(GLint, GLfloat);
typedef GLint  (APIENTRY *PFNGLGETATTRIBLOCATION)(GLuint, const GLchar *);
typedef GLvoid (APIENTRY *PFNGLENABLEVERTEXATTRIBARRAY)(GLuint);
typedef GLvoid (APIENTRY *PFNGLDISABLEVERTEXATTRIBARRAY)(GLuint);
typedef GLvoid (APIENTRY *PFNGLVERTEXATTRIBPOINTER)(GLuint, GLint, GLenum, GLboolean, GLsizei, const GLvoid *);

// Optional FBO (GL 3.0 / ARB_framebuffer_object / EXT_framebuffer_object)
typedef GLvoid (APIENTRY *PFNGLGENFRAMEBUFFERS)(GLsizei, GLuint *);
typedef GLvoid (APIENTRY *PFNGLDELETEFRAMEBUFFERS)(GLsizei, const GLuint *);
typedef GLvoid (APIENTRY *PFNGLBINDFRAMEBUFFER)(GLenum, GLuint);
typedef GLvoid (APIENTRY *PFNGLFRAMEBUFFERTEXTURE2D)(GLenum, GLenum, GLenum, GLuint, GLint);
typedef GLvoid (APIENTRY *PFNGLGENRENDERBUFFERS)(GLsizei, GLuint *);
typedef GLvoid (APIENTRY *PFNGLDELETERENDERBUFFERS)(GLsizei, const GLuint *);
typedef GLvoid (APIENTRY *PFNGLBINDRENDERBUFFER)(GLenum, GLuint);
typedef GLvoid (APIENTRY *PFNGLRENDERBUFFERSTORAGE)(GLenum, GLenum, GLsizei, GLsizei);
typedef GLvoid (APIENTRY *PFNGLFRAMEBUFFERRENDERBUFFER)(GLenum, GLenum, GLenum, GLuint);
typedef GLenum (APIENTRY *PFNGLCHECKFRAMEBUFFERSTATUS)(GLenum);

extern PFNGLCLEARCOLOR     pfn_glClearColor;
extern PFNGLCLEAR          pfn_glClear;
extern PFNGLVIEWPORT       pfn_glViewport;
extern PFNGLGENTEXTURES    pfn_glGenTextures;
extern PFNGLBINDTEXTURE    pfn_glBindTexture;
extern PFNGLTEXPARAMETERI  pfn_glTexParameteri;
extern PFNGLPIXELSTOREI    pfn_glPixelStorei;
extern PFNGLTEXIMAGE2D     pfn_glTexImage2D;
extern PFNGLTEXSUBIMAGE2D  pfn_glTexSubImage2D;
extern PFNGLGETINTEGERV    pfn_glGetIntegerv;
extern PFNGLDELETETEXTURES pfn_glDeleteTextures;

extern PFNGLENABLE         pfn_glEnable;
extern PFNGLDISABLE        pfn_glDisable;
extern PFNGLSCISSOR        pfn_glScissor;
extern PFNGLDEPTHFUNC      pfn_glDepthFunc;
extern PFNGLDEPTHMASK      pfn_glDepthMask;
extern PFNGLCULLFACE       pfn_glCullFace;
extern PFNGLFRONTFACE      pfn_glFrontFace;
extern PFNGLBLENDFUNC      pfn_glBlendFunc;
extern PFNGLDRAWELEMENTS   pfn_glDrawElements;
extern PFNGLDRAWARRAYS     pfn_glDrawArrays;
extern PFNGLLINEWIDTH      pfn_glLineWidth;

extern PFNGLGENBUFFERS              pfn_glGenBuffers;
extern PFNGLDELETEBUFFERS           pfn_glDeleteBuffers;
extern PFNGLBINDBUFFER              pfn_glBindBuffer;
extern PFNGLBUFFERDATA              pfn_glBufferData;
extern PFNGLCREATESHADER            pfn_glCreateShader;
extern PFNGLSHADERSOURCE            pfn_glShaderSource;
extern PFNGLCOMPILESHADER           pfn_glCompileShader;
extern PFNGLGETSHADERIV             pfn_glGetShaderiv;
extern PFNGLDELETESHADER            pfn_glDeleteShader;
extern PFNGLCREATEPROGRAM           pfn_glCreateProgram;
extern PFNGLATTACHSHADER            pfn_glAttachShader;
extern PFNGLLINKPROGRAM             pfn_glLinkProgram;
extern PFNGLGETPROGRAMIV            pfn_glGetProgramiv;
extern PFNGLDELETEPROGRAM           pfn_glDeleteProgram;
extern PFNGLUSEPROGRAM              pfn_glUseProgram;
extern PFNGLGETUNIFORMLOCATION      pfn_glGetUniformLocation;
extern PFNGLUNIFORMMATRIX4FV        pfn_glUniformMatrix4fv;
extern PFNGLUNIFORM3FV              pfn_glUniform3fv;
extern PFNGLUNIFORM1F               pfn_glUniform1f;
extern PFNGLGETATTRIBLOCATION       pfn_glGetAttribLocation;
extern PFNGLENABLEVERTEXATTRIBARRAY  pfn_glEnableVertexAttribArray;
extern PFNGLDISABLEVERTEXATTRIBARRAY pfn_glDisableVertexAttribArray;
extern PFNGLVERTEXATTRIBPOINTER     pfn_glVertexAttribPointer;

extern PFNGLGENFRAMEBUFFERS         pfn_glGenFramebuffers;
extern PFNGLDELETEFRAMEBUFFERS      pfn_glDeleteFramebuffers;
extern PFNGLBINDFRAMEBUFFER        pfn_glBindFramebuffer;
extern PFNGLFRAMEBUFFERTEXTURE2D    pfn_glFramebufferTexture2D;
extern PFNGLGENRENDERBUFFERS        pfn_glGenRenderbuffers;
extern PFNGLDELETERENDERBUFFERS     pfn_glDeleteRenderbuffers;
extern PFNGLBINDRENDERBUFFER        pfn_glBindRenderbuffer;
extern PFNGLRENDERBUFFERSTORAGE     pfn_glRenderbufferStorage;
extern PFNGLFRAMEBUFFERRENDERBUFFER pfn_glFramebufferRenderbuffer;
extern PFNGLCHECKFRAMEBUFFERSTATUS  pfn_glCheckFramebufferStatus;

// Resolve all pointers. Must be called after SDL_GL_MakeCurrent().
// Returns false only if a base GL 1.1 function required for 2D rendering is missing.
bool gl_loader_init();

// Returns true iff all GL 1.1 state/draw + GL 2.0 VBO/shader entry points resolved.
bool gl_has_3d_support();

// Returns true iff optional offscreen framebuffer entry points resolved.
bool gl_has_fbo_support();
