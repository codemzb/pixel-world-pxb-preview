// gl_loader.cpp
#include "gl_loader.h"

PFNGLCLEARCOLOR     pfn_glClearColor     = nullptr;
PFNGLCLEAR          pfn_glClear          = nullptr;
PFNGLVIEWPORT       pfn_glViewport       = nullptr;
PFNGLGENTEXTURES    pfn_glGenTextures    = nullptr;
PFNGLBINDTEXTURE    pfn_glBindTexture    = nullptr;
PFNGLTEXPARAMETERI  pfn_glTexParameteri  = nullptr;
PFNGLPIXELSTOREI    pfn_glPixelStorei    = nullptr;
PFNGLTEXIMAGE2D     pfn_glTexImage2D     = nullptr;
PFNGLTEXSUBIMAGE2D  pfn_glTexSubImage2D  = nullptr;
PFNGLGETINTEGERV    pfn_glGetIntegerv    = nullptr;
PFNGLDELETETEXTURES pfn_glDeleteTextures = nullptr;

PFNGLENABLE         pfn_glEnable         = nullptr;
PFNGLDISABLE        pfn_glDisable        = nullptr;
PFNGLSCISSOR        pfn_glScissor        = nullptr;
PFNGLDEPTHFUNC      pfn_glDepthFunc      = nullptr;
PFNGLDEPTHMASK      pfn_glDepthMask      = nullptr;
PFNGLCULLFACE       pfn_glCullFace       = nullptr;
PFNGLFRONTFACE      pfn_glFrontFace      = nullptr;
PFNGLBLENDFUNC      pfn_glBlendFunc      = nullptr;
PFNGLDRAWELEMENTS   pfn_glDrawElements   = nullptr;
PFNGLDRAWARRAYS     pfn_glDrawArrays     = nullptr;
PFNGLLINEWIDTH      pfn_glLineWidth      = nullptr;

PFNGLGENBUFFERS              pfn_glGenBuffers              = nullptr;
PFNGLDELETEBUFFERS           pfn_glDeleteBuffers           = nullptr;
PFNGLBINDBUFFER              pfn_glBindBuffer              = nullptr;
PFNGLBUFFERDATA              pfn_glBufferData              = nullptr;
PFNGLCREATESHADER            pfn_glCreateShader            = nullptr;
PFNGLSHADERSOURCE            pfn_glShaderSource            = nullptr;
PFNGLCOMPILESHADER           pfn_glCompileShader           = nullptr;
PFNGLGETSHADERIV             pfn_glGetShaderiv             = nullptr;
PFNGLDELETESHADER            pfn_glDeleteShader            = nullptr;
PFNGLCREATEPROGRAM           pfn_glCreateProgram           = nullptr;
PFNGLATTACHSHADER            pfn_glAttachShader            = nullptr;
PFNGLLINKPROGRAM             pfn_glLinkProgram             = nullptr;
PFNGLGETPROGRAMIV            pfn_glGetProgramiv            = nullptr;
PFNGLDELETEPROGRAM           pfn_glDeleteProgram           = nullptr;
PFNGLUSEPROGRAM              pfn_glUseProgram              = nullptr;
PFNGLGETUNIFORMLOCATION      pfn_glGetUniformLocation      = nullptr;
PFNGLUNIFORMMATRIX4FV        pfn_glUniformMatrix4fv        = nullptr;
PFNGLUNIFORM3FV              pfn_glUniform3fv              = nullptr;
PFNGLUNIFORM1F               pfn_glUniform1f               = nullptr;
PFNGLGETATTRIBLOCATION       pfn_glGetAttribLocation       = nullptr;
PFNGLENABLEVERTEXATTRIBARRAY  pfn_glEnableVertexAttribArray  = nullptr;
PFNGLDISABLEVERTEXATTRIBARRAY pfn_glDisableVertexAttribArray = nullptr;
PFNGLVERTEXATTRIBPOINTER     pfn_glVertexAttribPointer     = nullptr;

PFNGLGENFRAMEBUFFERS         pfn_glGenFramebuffers         = nullptr;
PFNGLDELETEFRAMEBUFFERS      pfn_glDeleteFramebuffers      = nullptr;
PFNGLBINDFRAMEBUFFER        pfn_glBindFramebuffer        = nullptr;
PFNGLFRAMEBUFFERTEXTURE2D    pfn_glFramebufferTexture2D    = nullptr;
PFNGLGENRENDERBUFFERS        pfn_glGenRenderbuffers        = nullptr;
PFNGLDELETERENDERBUFFERS     pfn_glDeleteRenderbuffers     = nullptr;
PFNGLBINDRENDERBUFFER        pfn_glBindRenderbuffer        = nullptr;
PFNGLRENDERBUFFERSTORAGE     pfn_glRenderbufferStorage     = nullptr;
PFNGLFRAMEBUFFERRENDERBUFFER pfn_glFramebufferRenderbuffer = nullptr;
PFNGLCHECKFRAMEBUFFERSTATUS  pfn_glCheckFramebufferStatus  = nullptr;

static void* get_gl_proc_fbo(const char* core_name, const char* ext_name) {
    if (void* p = (void*)SDL_GL_GetProcAddress(core_name)) return p;
    return (void*)SDL_GL_GetProcAddress(ext_name);
}

bool gl_loader_init() {
    pfn_glClearColor     = (PFNGLCLEARCOLOR)    SDL_GL_GetProcAddress("glClearColor");
    pfn_glClear          = (PFNGLCLEAR)         SDL_GL_GetProcAddress("glClear");
    pfn_glViewport       = (PFNGLVIEWPORT)      SDL_GL_GetProcAddress("glViewport");
    pfn_glGenTextures    = (PFNGLGENTEXTURES)   SDL_GL_GetProcAddress("glGenTextures");
    pfn_glBindTexture    = (PFNGLBINDTEXTURE)   SDL_GL_GetProcAddress("glBindTexture");
    pfn_glTexParameteri  = (PFNGLTEXPARAMETERI) SDL_GL_GetProcAddress("glTexParameteri");
    pfn_glPixelStorei    = (PFNGLPIXELSTOREI)   SDL_GL_GetProcAddress("glPixelStorei");
    pfn_glTexImage2D     = (PFNGLTEXIMAGE2D)    SDL_GL_GetProcAddress("glTexImage2D");
    pfn_glTexSubImage2D  = (PFNGLTEXSUBIMAGE2D) SDL_GL_GetProcAddress("glTexSubImage2D");
    pfn_glGetIntegerv    = (PFNGLGETINTEGERV)   SDL_GL_GetProcAddress("glGetIntegerv");
    pfn_glDeleteTextures = (PFNGLDELETETEXTURES)SDL_GL_GetProcAddress("glDeleteTextures");

    pfn_glEnable         = (PFNGLENABLE)        SDL_GL_GetProcAddress("glEnable");
    pfn_glDisable        = (PFNGLDISABLE)       SDL_GL_GetProcAddress("glDisable");
    pfn_glScissor        = (PFNGLSCISSOR)       SDL_GL_GetProcAddress("glScissor");
    pfn_glDepthFunc      = (PFNGLDEPTHFUNC)     SDL_GL_GetProcAddress("glDepthFunc");
    pfn_glDepthMask      = (PFNGLDEPTHMASK)     SDL_GL_GetProcAddress("glDepthMask");
    pfn_glCullFace       = (PFNGLCULLFACE)      SDL_GL_GetProcAddress("glCullFace");
    pfn_glFrontFace      = (PFNGLFRONTFACE)     SDL_GL_GetProcAddress("glFrontFace");
    pfn_glBlendFunc      = (PFNGLBLENDFUNC)     SDL_GL_GetProcAddress("glBlendFunc");
    pfn_glDrawElements   = (PFNGLDRAWELEMENTS)  SDL_GL_GetProcAddress("glDrawElements");
    pfn_glDrawArrays     = (PFNGLDRAWARRAYS)    SDL_GL_GetProcAddress("glDrawArrays");
    pfn_glLineWidth      = (PFNGLLINEWIDTH)     SDL_GL_GetProcAddress("glLineWidth");

    pfn_glGenBuffers              = (PFNGLGENBUFFERS)             SDL_GL_GetProcAddress("glGenBuffers");
    pfn_glDeleteBuffers           = (PFNGLDELETEBUFFERS)          SDL_GL_GetProcAddress("glDeleteBuffers");
    pfn_glBindBuffer              = (PFNGLBINDBUFFER)             SDL_GL_GetProcAddress("glBindBuffer");
    pfn_glBufferData              = (PFNGLBUFFERDATA)             SDL_GL_GetProcAddress("glBufferData");
    pfn_glCreateShader            = (PFNGLCREATESHADER)           SDL_GL_GetProcAddress("glCreateShader");
    pfn_glShaderSource            = (PFNGLSHADERSOURCE)           SDL_GL_GetProcAddress("glShaderSource");
    pfn_glCompileShader           = (PFNGLCOMPILESHADER)          SDL_GL_GetProcAddress("glCompileShader");
    pfn_glGetShaderiv             = (PFNGLGETSHADERIV)            SDL_GL_GetProcAddress("glGetShaderiv");
    pfn_glDeleteShader            = (PFNGLDELETESHADER)           SDL_GL_GetProcAddress("glDeleteShader");
    pfn_glCreateProgram           = (PFNGLCREATEPROGRAM)          SDL_GL_GetProcAddress("glCreateProgram");
    pfn_glAttachShader            = (PFNGLATTACHSHADER)           SDL_GL_GetProcAddress("glAttachShader");
    pfn_glLinkProgram             = (PFNGLLINKPROGRAM)            SDL_GL_GetProcAddress("glLinkProgram");
    pfn_glGetProgramiv            = (PFNGLGETPROGRAMIV)           SDL_GL_GetProcAddress("glGetProgramiv");
    pfn_glDeleteProgram           = (PFNGLDELETEPROGRAM)          SDL_GL_GetProcAddress("glDeleteProgram");
    pfn_glUseProgram              = (PFNGLUSEPROGRAM)             SDL_GL_GetProcAddress("glUseProgram");
    pfn_glGetUniformLocation      = (PFNGLGETUNIFORMLOCATION)     SDL_GL_GetProcAddress("glGetUniformLocation");
    pfn_glUniformMatrix4fv        = (PFNGLUNIFORMMATRIX4FV)       SDL_GL_GetProcAddress("glUniformMatrix4fv");
    pfn_glUniform3fv              = (PFNGLUNIFORM3FV)             SDL_GL_GetProcAddress("glUniform3fv");
    pfn_glUniform1f               = (PFNGLUNIFORM1F)              SDL_GL_GetProcAddress("glUniform1f");
    pfn_glGetAttribLocation       = (PFNGLGETATTRIBLOCATION)      SDL_GL_GetProcAddress("glGetAttribLocation");
    pfn_glEnableVertexAttribArray  = (PFNGLENABLEVERTEXATTRIBARRAY) SDL_GL_GetProcAddress("glEnableVertexAttribArray");
    pfn_glDisableVertexAttribArray = (PFNGLDISABLEVERTEXATTRIBARRAY)SDL_GL_GetProcAddress("glDisableVertexAttribArray");
    pfn_glVertexAttribPointer     = (PFNGLVERTEXATTRIBPOINTER)    SDL_GL_GetProcAddress("glVertexAttribPointer");

    pfn_glGenFramebuffers         = (PFNGLGENFRAMEBUFFERS)        get_gl_proc_fbo("glGenFramebuffers",         "glGenFramebuffersEXT");
    pfn_glDeleteFramebuffers      = (PFNGLDELETEFRAMEBUFFERS)     get_gl_proc_fbo("glDeleteFramebuffers",      "glDeleteFramebuffersEXT");
    pfn_glBindFramebuffer         = (PFNGLBINDFRAMEBUFFER)        get_gl_proc_fbo("glBindFramebuffer",         "glBindFramebufferEXT");
    pfn_glFramebufferTexture2D    = (PFNGLFRAMEBUFFERTEXTURE2D)   get_gl_proc_fbo("glFramebufferTexture2D",    "glFramebufferTexture2DEXT");
    pfn_glGenRenderbuffers        = (PFNGLGENRENDERBUFFERS)       get_gl_proc_fbo("glGenRenderbuffers",        "glGenRenderbuffersEXT");
    pfn_glDeleteRenderbuffers     = (PFNGLDELETERENDERBUFFERS)    get_gl_proc_fbo("glDeleteRenderbuffers",     "glDeleteRenderbuffersEXT");
    pfn_glBindRenderbuffer        = (PFNGLBINDRENDERBUFFER)       get_gl_proc_fbo("glBindRenderbuffer",        "glBindRenderbufferEXT");
    pfn_glRenderbufferStorage     = (PFNGLRENDERBUFFERSTORAGE)    get_gl_proc_fbo("glRenderbufferStorage",     "glRenderbufferStorageEXT");
    pfn_glFramebufferRenderbuffer = (PFNGLFRAMEBUFFERRENDERBUFFER)get_gl_proc_fbo("glFramebufferRenderbuffer", "glFramebufferRenderbufferEXT");
    pfn_glCheckFramebufferStatus  = (PFNGLCHECKFRAMEBUFFERSTATUS) get_gl_proc_fbo("glCheckFramebufferStatus",  "glCheckFramebufferStatusEXT");

    return pfn_glClearColor && pfn_glClear && pfn_glViewport &&
           pfn_glGenTextures && pfn_glBindTexture && pfn_glTexParameteri &&
           pfn_glPixelStorei && pfn_glTexImage2D && pfn_glDeleteTextures;
}

bool gl_has_3d_support() {
    return pfn_glEnable && pfn_glDisable && pfn_glScissor &&
           pfn_glDepthFunc && pfn_glDepthMask && pfn_glCullFace &&
           pfn_glFrontFace && pfn_glBlendFunc && pfn_glDrawElements &&
           pfn_glDrawArrays &&
           pfn_glGenBuffers && pfn_glDeleteBuffers && pfn_glBindBuffer &&
           pfn_glBufferData && pfn_glCreateShader && pfn_glShaderSource &&
           pfn_glCompileShader && pfn_glGetShaderiv && pfn_glDeleteShader &&
           pfn_glCreateProgram && pfn_glAttachShader && pfn_glLinkProgram &&
           pfn_glGetProgramiv && pfn_glDeleteProgram && pfn_glUseProgram &&
           pfn_glGetUniformLocation && pfn_glUniformMatrix4fv &&
           pfn_glUniform3fv && pfn_glUniform1f && pfn_glGetAttribLocation &&
           pfn_glEnableVertexAttribArray && pfn_glDisableVertexAttribArray &&
           pfn_glVertexAttribPointer;
}

bool gl_has_fbo_support() {
    return pfn_glGetIntegerv &&
           pfn_glGenFramebuffers && pfn_glDeleteFramebuffers &&
           pfn_glBindFramebuffer && pfn_glFramebufferTexture2D &&
           pfn_glGenRenderbuffers && pfn_glDeleteRenderbuffers &&
           pfn_glBindRenderbuffer && pfn_glRenderbufferStorage &&
           pfn_glFramebufferRenderbuffer && pfn_glCheckFramebufferStatus;
}
