#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_syswm.h>
#include <AL/al.h>
#include <AL/alc.h>
#include <GLES3/gl3.h>
#include <emscripten.h>
#include <emscripten/html5.h>

typedef struct {
    const char* name;
    void* fn;
} SymEntry;

/* ---- OpenGL desktop -> WebGL2/GLES3 shims ---- */

static GLint mg_glEnable(GLenum cap) {
    static int once = 0; if (!once++) printf("[SHIM] first glEnable(0x%x)\n", cap);
    glEnable(cap);
    return 0;
}

static GLint mg_glDisable(GLenum cap) {
    glDisable(cap);
    return 0;
}

static void mg_glClearDepth(GLfloat d) {
    glClearDepthf(d);
}

static void mg_glDepthRange(double n, double f) {
    glDepthRangef((GLfloat)n, (GLfloat)f);
}

static void mg_glPolygonMode(GLenum face, GLenum mode) {
    (void)face; (void)mode;
}

static void mg_glDrawBuffer(GLenum mode) {
    if (mode == GL_NONE || mode == GL_BACK || (mode >= GL_COLOR_ATTACHMENT0 && mode <= GL_COLOR_ATTACHMENT15)) {
        glDrawBuffers(1, &mode);
    } else {
        GLenum b = GL_BACK;
        glDrawBuffers(1, &b);
    }
}

static void mg_glDiscardFramebufferEXT(GLenum target, GLsizei numAttachments, const GLenum* attachments) {
    glInvalidateFramebuffer(target, numAttachments, attachments);
}

static void* mg_glMapBuffer(GLenum target, GLenum access) {
    (void)target; (void)access;
    return NULL;
}

static void mg_glUnmapBuffer(GLenum target) {
    (void)glUnmapBuffer(target);
}

/* Tiny texture dimension tracker for WebGL2 glGetTexImage emulation */
#define MG_MAX_TEX_TRACK 4096
static struct { GLuint id; GLsizei w; GLsizei h; } mg_tex_dims[MG_MAX_TEX_TRACK];

static void mg_track_tex_dim(GLuint id, GLsizei w, GLsizei h) {
    if (!id) return;
    unsigned slot = (id * 2654435761u) & (MG_MAX_TEX_TRACK - 1);
    for (int i = 0; i < 16; i++) {
        unsigned idx = (slot + i) & (MG_MAX_TEX_TRACK - 1);
        if (mg_tex_dims[idx].id == 0 || mg_tex_dims[idx].id == id) {
            mg_tex_dims[idx].id = id;
            mg_tex_dims[idx].w = w;
            mg_tex_dims[idx].h = h;
            return;
        }
    }
    mg_tex_dims[slot].id = id;
    mg_tex_dims[slot].w = w;
    mg_tex_dims[slot].h = h;
}

static int mg_lookup_tex_dim(GLuint id, GLsizei* w, GLsizei* h) {
    unsigned slot = (id * 2654435761u) & (MG_MAX_TEX_TRACK - 1);
    for (int i = 0; i < 16; i++) {
        unsigned idx = (slot + i) & (MG_MAX_TEX_TRACK - 1);
        if (mg_tex_dims[idx].id == id) {
            *w = mg_tex_dims[idx].w;
            *h = mg_tex_dims[idx].h;
            return 1;
        }
    }
    return 0;
}

static void mg_glGetTexImage(GLenum target, GLint level, GLenum format, GLenum type, void* pixels) {
    if (!pixels || target != GL_TEXTURE_2D) return;
    GLint tex = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex);
    GLsizei w = 0, h = 0;
    if (!tex || !mg_lookup_tex_dim((GLuint)tex, &w, &h) || w <= 0 || h <= 0) return;
    w = w >> level; if (w < 1) w = 1;
    h = h >> level; if (h < 1) h = 1;
    static GLuint readFbo = 0;
    if (!readFbo) glGenFramebuffers(1, &readFbo);
    GLint prevFbo = 0;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prevFbo);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, readFbo);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, (GLuint)tex, level);
    if (glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) {
        GLenum fmt = (format == 0x80E1 /* GL_BGRA */) ? GL_RGBA : format;
        glReadPixels(0, 0, w, h, fmt, type, pixels);
    }
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)prevFbo);
}

static void mg_glGetCompressedTexImage(GLenum target, GLint level, void* pixels) {
    (void)target; (void)level; (void)pixels;
}

static void mg_glBlendEquationSeparatei(GLuint buf, GLenum modeRGB, GLenum modeAlpha) {
    (void)buf;
    glBlendEquationSeparate(modeRGB, modeAlpha);
}

static void mg_glBlendFuncSeparatei(GLuint buf, GLenum srcRGB, GLenum dstRGB, GLenum srcAlpha, GLenum dstAlpha) {
    (void)buf;
    glBlendFuncSeparate(srcRGB, dstRGB, srcAlpha, dstAlpha);
}

static void mg_glDrawElementsInstancedBaseInstance(GLenum mode, GLsizei count, GLenum type, const void* indices, GLsizei instancecount, GLuint baseinstance) {
    (void)baseinstance;
    glDrawElementsInstanced(mode, count, type, indices, instancecount);
}

static void mg_glGetQueryObjectiv(GLuint id, GLenum pname, GLint* params) {
    GLuint v = 0;
    glGetQueryObjectuiv(id, pname, &v);
    if (params) *params = (GLint)v;
}

static void mg_glShaderSource(GLuint shader, GLsizei count, const GLchar* const* string, const GLint* length) {
    static int once = 0; if (once < 3) { once++; printf("[SHIM] glShaderSource #%d\n", once); }
    size_t total = 0;
    for (GLsizei i = 0; i < count; i++) {
        if (!string[i]) continue;
        total += (length && length[i] >= 0) ? (size_t)length[i] : strlen(string[i]);
    }
    char* raw = (char*)malloc(total + 1);
    if (!raw) return;
    size_t pos = 0;
    for (GLsizei i = 0; i < count; i++) {
        if (!string[i]) continue;
        size_t len = (length && length[i] >= 0) ? (size_t)length[i] : strlen(string[i]);
        memcpy(raw + pos, string[i], len);
        pos += len;
    }
    raw[pos] = '\0';

    /* Strip desktop #version 110/120/130/140/150 line if present */
    const char* body = raw;
    while (*body == ' ' || *body == '\t' || *body == '\r' || *body == '\n') body++;
    if (strncmp(body, "#version", 8) == 0) {
        const char* nl = strchr(body, '\n');
        if (nl) body = nl + 1;
    }

    const char* prefix =
        "#ifdef GL_ES\n"
        "precision highp float;\n"
        "precision highp int;\n"
        "#endif\n";
    size_t plen = strlen(prefix);
    size_t blen = strlen(body);
    char* patched = (char*)malloc(plen + blen + 1);
    if (!patched) {
        free(raw);
        return;
    }
    memcpy(patched, prefix, plen);
    memcpy(patched + plen, body, blen + 1);

    const GLchar* srcs[1] = { patched };
    GLint lens[1] = { (GLint)(plen + blen) };
    glShaderSource(shader, 1, srcs, lens);
    free(patched);
    free(raw);
}

static void mg_glTexImage2D(GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height, GLint border, GLenum format, GLenum type, const void* pixels) {
    if (target == GL_TEXTURE_2D && level == 0) {
        GLint tex = 0;
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex);
        mg_track_tex_dim((GLuint)tex, width, height);
    }
    /* WebGL2 requires compatible internalformat/format/type combinations */
    if (internalformat == GL_RGBA && type == GL_UNSIGNED_BYTE) {
        internalformat = GL_RGBA8;
    } else if (internalformat == GL_RGB && type == GL_UNSIGNED_BYTE) {
        internalformat = GL_RGB8;
    } else if (internalformat == 0x8058 /* GL_RGBA8 */ && format == GL_RGBA && type == GL_UNSIGNED_BYTE) {
        internalformat = GL_RGBA8;
    } else if (internalformat == 0x80E1 /* GL_BGRA */ || format == 0x80E1 /* GL_BGRA */) {
        internalformat = GL_RGBA8;
        format = GL_RGBA;
    }
    glTexImage2D(target, level, internalformat, width, height, border, format, type, pixels);
}

static void mg_glTexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLsizei width, GLsizei height, GLenum format, GLenum type, const void* pixels) {
    if (format == 0x80E1 /* GL_BGRA */) format = GL_RGBA;
    glTexSubImage2D(target, level, xoffset, yoffset, width, height, format, type, pixels);
}

static const GLubyte* mg_glGetString(GLenum name) {
    if (name == GL_EXTENSIONS) {
        static char extBuf[8192];
        const GLubyte* s = glGetString(name);
        snprintf(extBuf, sizeof(extBuf),
            "%s GL_ARB_framebuffer_object GL_EXT_framebuffer_object GL_EXT_framebuffer_blit "
            "GL_EXT_framebuffer_multisample GL_ARB_texture_non_power_of_two "
            "GL_ARB_instanced_arrays GL_ARB_draw_instanced GL_EXT_packed_depth_stencil "
            "GL_ARB_occlusion_query GL_EXT_texture_filter_anisotropic GL_ARB_vertex_array_object",
            s ? (const char*)s : "");
        return (const GLubyte*)extBuf;
    }
    if (name == GL_VERSION) {
        return (const GLubyte*)"3.3.0 WebGL2";
    }
    return glGetString(name);
}

static void mg_glTexParameteri(GLenum target, GLenum pname, GLint param) {
    /* Drop desktop-only params unsupported in WebGL2 */
    if (pname == 0x8501 /* GL_TEXTURE_LOD_BIAS */ || pname == 0x84FE /* GL_TEXTURE_MAX_ANISOTROPY_EXT */) return;
    if (param == 0x812D /* GL_CLAMP_TO_BORDER */) param = GL_CLAMP_TO_EDGE;
    glTexParameteri(target, pname, param);
}

static void mg_glTexParameterf(GLenum target, GLenum pname, GLfloat param) {
    if (pname == 0x8501 /* GL_TEXTURE_LOD_BIAS */ || pname == 0x84FE /* GL_TEXTURE_MAX_ANISOTROPY_EXT */) return;
    if ((GLint)param == 0x812D) param = (GLfloat)GL_CLAMP_TO_EDGE;
    glTexParameterf(target, pname, param);
}

static void mg_glTexParameterfv(GLenum target, GLenum pname, const GLfloat* params) {
    if (pname == 0x1004 /* GL_TEXTURE_BORDER_COLOR */) return;
    glTexParameterfv(target, pname, params);
}

/* ---- OpenAL EFX no-op stubs (Emscripten OpenAL is core 1.1) ---- */
static void mg_alNoop1i(ALuint a) { (void)a; }
static void mg_alNoop2i(ALuint a, ALint b) { (void)a; (void)b; }
static void mg_alNoop3i(ALuint a, ALenum b, ALint c) { (void)a; (void)b; (void)c; }
static void mg_alNoop3f(ALuint a, ALenum b, ALfloat c) { (void)a; (void)b; (void)c; }
static void mg_alNoopGen(ALsizei n, ALuint* ids) { for (ALsizei i = 0; i < n; i++) ids[i] = (ALuint)(i + 1); }
static void mg_alNoopDel(ALsizei n, const ALuint* ids) { (void)n; (void)ids; }
static void mg_alBufferi(ALuint buffer, ALenum param, ALint value) { (void)buffer; (void)param; (void)value; }
static void mg_alBufferiv(ALuint buffer, ALenum param, const ALint* values) { (void)buffer; (void)param; (void)values; }

/* ---- SDL2 shims for desktop-only functions ---- */
static SDL_bool mg_SDL_GetWindowWMInfo(SDL_Window* window, SDL_SysWMinfo* info) {
    (void)window;
    if (info) memset(info, 0, sizeof(*info));
    return SDL_FALSE;
}
static int mg_SDL_GetWindowBordersSize(SDL_Window* w, int* top, int* left, int* bottom, int* right) {
    (void)w;
    if (top) *top = 0;
    if (left) *left = 0;
    if (bottom) *bottom = 0;
    if (right) *right = 0;
    return 0;
}
static Uint32 mg_SDL_GetGlobalMouseState(int* x, int* y) {
    return SDL_GetMouseState(x, y);
}
static int mg_SDL_PumpEvents(void) {
    SDL_PumpEvents();
    return 0;
}
static ALCdevice* mg_alcOpenDevice(const ALCchar* devicename) {
    if (devicename && devicename[0] == '\0') devicename = NULL;
    ALCdevice* d = alcOpenDevice(devicename);
    if (!d && devicename != NULL) d = alcOpenDevice(NULL);
    printf("[SHIM] alcOpenDevice -> %p\n", (void*)d);
    return d;
}
static void mg_alcMakeContextCurrent(ALCcontext* c) {
    (void)alcMakeContextCurrent(c);
}
static void mg_alcCloseDevice(ALCdevice* d) {
    (void)alcCloseDevice(d);
}
static void* mg_alcCaptureStart(ALCdevice* d) {
    alcCaptureStart(d);
    return NULL;
}
static void* mg_alcCaptureStop(ALCdevice* d) {
    alcCaptureStop(d);
    return NULL;
}
static void* mg_alcCaptureCloseDevice(ALCdevice* d) {
    return (void*)(intptr_t)alcCaptureCloseDevice(d);
}
static void mg_SDL_SetWindowIcon(SDL_Window* w, SDL_Surface* icon) { (void)w; (void)icon; }
static void mg_SDL_SetWindowResizable(SDL_Window* w, SDL_bool r) { (void)w; (void)r; }
static void mg_SDL_SetWindowBordered(SDL_Window* w, SDL_bool b) { (void)w; (void)b; }
static int mg_SDL_GL_SetSwapInterval(int interval) { (void)interval; return 0; }
static int mg_SDL_GL_GetSwapInterval(void) { return 1; }
static int mg_SDL_GL_MakeCurrent(SDL_Window* w, SDL_GLContext ctx) { (void)w; (void)ctx; return 0; }

static void* mg_SDL_GL_GetProcAddress(const char* proc);

static SDL_GLContext mg_SDL_GL_CreateContext(SDL_Window* window) {
    (void)window;
    EmscriptenWebGLContextAttributes attrs;
    emscripten_webgl_init_context_attributes(&attrs);
    attrs.majorVersion = 2;
    attrs.minorVersion = 0;
    attrs.alpha = 0;
    attrs.depth = 1;
    attrs.stencil = 1;
    attrs.antialias = 0;
    attrs.preserveDrawingBuffer = 0;
    attrs.powerPreference = EM_WEBGL_POWER_PREFERENCE_HIGH_PERFORMANCE;
    EMSCRIPTEN_WEBGL_CONTEXT_HANDLE ctx = emscripten_webgl_create_context("#canvas", &attrs);
    if (ctx > 0) {
        emscripten_webgl_make_context_current(ctx);
        return (SDL_GLContext)(intptr_t)ctx;
    }
    return SDL_GL_CreateContext(window);
}

static void mg_SDL_GL_DeleteContext(SDL_GLContext ctx) {
    if (ctx) emscripten_webgl_destroy_context((EMSCRIPTEN_WEBGL_CONTEXT_HANDLE)(intptr_t)ctx);
}

static SDL_GLContext mg_SDL_GL_GetCurrentContext(void) {
    return (SDL_GLContext)(intptr_t)emscripten_webgl_get_current_context();
}

static void mg_SDL_GL_SwapWindow(SDL_Window* window) {
    (void)window;
    /* In browser requestAnimationFrame, WebGL auto-presents on return to event loop */
}

static const SymEntry kGlSyms[] = {
    {"glActiveTexture", (void*)glActiveTexture},
    {"glAttachShader", (void*)glAttachShader},
    {"glBeginQuery", (void*)glBeginQuery},
    {"glBindBuffer", (void*)glBindBuffer},
    {"glBindFramebuffer", (void*)glBindFramebuffer},
    {"glBindFramebufferEXT", (void*)glBindFramebuffer},
    {"glBindRenderbuffer", (void*)glBindRenderbuffer},
    {"glBindRenderbufferEXT", (void*)glBindRenderbuffer},
    {"glBindTexture", (void*)glBindTexture},
    {"glBlendColor", (void*)glBlendColor},
    {"glBlendEquationSeparate", (void*)glBlendEquationSeparate},
    {"glBlendEquationSeparatei", (void*)mg_glBlendEquationSeparatei},
    {"glBlendFuncSeparate", (void*)glBlendFuncSeparate},
    {"glBlendFuncSeparatei", (void*)mg_glBlendFuncSeparatei},
    {"glBlitFramebuffer", (void*)glBlitFramebuffer},
    {"glBlitFramebufferEXT", (void*)glBlitFramebuffer},
    {"glBlitFramebufferNV", (void*)glBlitFramebuffer},
    {"glBufferData", (void*)glBufferData},
    {"glBufferSubData", (void*)glBufferSubData},
    {"glCheckFramebufferStatus", (void*)glCheckFramebufferStatus},
    {"glCheckFramebufferStatusEXT", (void*)glCheckFramebufferStatus},
    {"glClear", (void*)glClear},
    {"glClearColor", (void*)glClearColor},
    {"glClearDepth", (void*)mg_glClearDepth},
    {"glClearDepthf", (void*)glClearDepthf},
    {"glClearStencil", (void*)glClearStencil},
    {"glColorMask", (void*)glColorMask},
    {"glCompileShader", (void*)glCompileShader},
    {"glCompressedTexImage2D", (void*)glCompressedTexImage2D},
    {"glCompressedTexSubImage2D", (void*)glCompressedTexSubImage2D},
    {"glCreateProgram", (void*)glCreateProgram},
    {"glCreateShader", (void*)glCreateShader},
    {"glCullFace", (void*)glCullFace},
    {"glDeleteBuffers", (void*)glDeleteBuffers},
    {"glDeleteFramebuffers", (void*)glDeleteFramebuffers},
    {"glDeleteFramebuffersEXT", (void*)glDeleteFramebuffers},
    {"glDeleteProgram", (void*)glDeleteProgram},
    {"glDeleteQueries", (void*)glDeleteQueries},
    {"glDeleteRenderbuffers", (void*)glDeleteRenderbuffers},
    {"glDeleteRenderbuffersEXT", (void*)glDeleteRenderbuffers},
    {"glDeleteShader", (void*)glDeleteShader},
    {"glDeleteTextures", (void*)glDeleteTextures},
    {"glDepthFunc", (void*)glDepthFunc},
    {"glDepthMask", (void*)glDepthMask},
    {"glDepthRange", (void*)mg_glDepthRange},
    {"glDepthRangef", (void*)glDepthRangef},
    {"glDetachShader", (void*)glDetachShader},
    {"glDisable", (void*)mg_glDisable},
    {"glDisableVertexAttribArray", (void*)glDisableVertexAttribArray},
    {"glDiscardFramebufferEXT", (void*)mg_glDiscardFramebufferEXT},
    {"glDrawArrays", (void*)glDrawArrays},
    {"glDrawBuffer", (void*)mg_glDrawBuffer},
    {"glDrawBuffers", (void*)glDrawBuffers},
    {"glDrawElements", (void*)glDrawElements},
    {"glDrawElementsInstanced", (void*)glDrawElementsInstanced},
    {"glDrawElementsInstancedBaseInstance", (void*)mg_glDrawElementsInstancedBaseInstance},
    {"glEnable", (void*)mg_glEnable},
    {"glEnableVertexAttribArray", (void*)glEnableVertexAttribArray},
    {"glEndQuery", (void*)glEndQuery},
    {"glFinish", (void*)glFinish},
    {"glFlush", (void*)glFlush},
    {"glFramebufferRenderbuffer", (void*)glFramebufferRenderbuffer},
    {"glFramebufferRenderbufferEXT", (void*)glFramebufferRenderbuffer},
    {"glFramebufferTexture2D", (void*)glFramebufferTexture2D},
    {"glFramebufferTexture2DEXT", (void*)glFramebufferTexture2D},
    {"glFrontFace", (void*)glFrontFace},
    {"glGenBuffers", (void*)glGenBuffers},
    {"glGenFramebuffers", (void*)glGenFramebuffers},
    {"glGenFramebuffersEXT", (void*)glGenFramebuffers},
    {"glGenQueries", (void*)glGenQueries},
    {"glGenRenderbuffers", (void*)glGenRenderbuffers},
    {"glGenRenderbuffersEXT", (void*)glGenRenderbuffers},
    {"glGenTextures", (void*)glGenTextures},
    {"glGenerateMipmap", (void*)glGenerateMipmap},
    {"glGenerateMipmapEXT", (void*)glGenerateMipmap},
    {"glGetAttribLocation", (void*)glGetAttribLocation},
    {"glGetCompressedTexImage", (void*)mg_glGetCompressedTexImage},
    {"glGetError", (void*)glGetError},
    {"glGetIntegerv", (void*)glGetIntegerv},
    {"glGetProgramInfoLog", (void*)glGetProgramInfoLog},
    {"glGetProgramiv", (void*)glGetProgramiv},
    {"glGetQueryObjectiv", (void*)mg_glGetQueryObjectiv},
    {"glGetQueryObjectivARB", (void*)mg_glGetQueryObjectiv},
    {"glGetQueryObjectuiv", (void*)glGetQueryObjectuiv},
    {"glGetShaderInfoLog", (void*)glGetShaderInfoLog},
    {"glGetShaderiv", (void*)glGetShaderiv},
    {"glGetString", (void*)mg_glGetString},
    {"glGetTexImage", (void*)mg_glGetTexImage},
    {"glGetUniformLocation", (void*)glGetUniformLocation},
    {"glIsProgram", (void*)glIsProgram},
    {"glIsShader", (void*)glIsShader},
    {"glLinkProgram", (void*)glLinkProgram},
    {"glMapBuffer", (void*)mg_glMapBuffer},
    {"glPixelStorei", (void*)glPixelStorei},
    {"glPolygonMode", (void*)mg_glPolygonMode},
    {"glPolygonOffset", (void*)glPolygonOffset},
    {"glReadBuffer", (void*)glReadBuffer},
    {"glReadPixels", (void*)glReadPixels},
    {"glRenderbufferStorage", (void*)glRenderbufferStorage},
    {"glRenderbufferStorageEXT", (void*)glRenderbufferStorage},
    {"glRenderbufferStorageMultisample", (void*)glRenderbufferStorageMultisample},
    {"glRenderbufferStorageMultisampleEXT", (void*)glRenderbufferStorageMultisample},
    {"glScissor", (void*)glScissor},
    {"glShaderSource", (void*)mg_glShaderSource},
    {"glStencilFunc", (void*)glStencilFunc},
    {"glStencilFuncSeparate", (void*)glStencilFuncSeparate},
    {"glStencilMask", (void*)glStencilMask},
    {"glStencilOp", (void*)glStencilOp},
    {"glStencilOpSeparate", (void*)glStencilOpSeparate},
    {"glTexImage2D", (void*)mg_glTexImage2D},
    {"glTexImage3D", (void*)glTexImage3D},
    {"glTexParameterf", (void*)mg_glTexParameterf},
    {"glTexParameterfv", (void*)mg_glTexParameterfv},
    {"glTexParameteri", (void*)mg_glTexParameteri},
    {"glTexSubImage2D", (void*)mg_glTexSubImage2D},
    {"glTexSubImage3D", (void*)glTexSubImage3D},
    {"glUniform1i", (void*)glUniform1i},
    {"glUniform4fv", (void*)glUniform4fv},
    {"glUnmapBuffer", (void*)mg_glUnmapBuffer},
    {"glUseProgram", (void*)glUseProgram},
    {"glVertexAttribDivisor", (void*)glVertexAttribDivisor},
    {"glVertexAttribPointer", (void*)glVertexAttribPointer},
    {"glViewport", (void*)glViewport},
    {NULL, NULL}
};

static void* mg_SDL_GL_GetProcAddress(const char* proc) {
    if (!proc) return NULL;
    for (int i = 0; kGlSyms[i].name; i++) {
        if (strcmp(kGlSyms[i].name, proc) == 0) return kGlSyms[i].fn;
    }
    return NULL;
}

static const SymEntry kSdlSyms[] = {
    {"SDL_ClearError", (void*)SDL_ClearError},
    {"SDL_CreateColorCursor", (void*)SDL_CreateColorCursor},
    {"SDL_CreateRGBSurfaceFrom", (void*)SDL_CreateRGBSurfaceFrom},
    {"SDL_CreateSystemCursor", (void*)SDL_CreateSystemCursor},
    {"SDL_CreateWindow", (void*)SDL_CreateWindow},
    {"SDL_DestroyWindow", (void*)SDL_DestroyWindow},
    {"SDL_DisableScreenSaver", (void*)SDL_DisableScreenSaver},
    {"SDL_FreeCursor", (void*)SDL_FreeCursor},
    {"SDL_FreeSurface", (void*)SDL_FreeSurface},
    {"SDL_GL_CreateContext", (void*)mg_SDL_GL_CreateContext},
    {"SDL_GL_DeleteContext", (void*)mg_SDL_GL_DeleteContext},
    {"SDL_GL_GetCurrentContext", (void*)mg_SDL_GL_GetCurrentContext},
    {"SDL_GL_GetProcAddress", (void*)mg_SDL_GL_GetProcAddress},
    {"SDL_GL_GetSwapInterval", (void*)mg_SDL_GL_GetSwapInterval},
    {"SDL_GL_MakeCurrent", (void*)mg_SDL_GL_MakeCurrent},
    {"SDL_GL_SetAttribute", (void*)SDL_GL_SetAttribute},
    {"SDL_GL_SetSwapInterval", (void*)mg_SDL_GL_SetSwapInterval},
    {"SDL_GL_SwapWindow", (void*)mg_SDL_GL_SwapWindow},
    {"SDL_GameControllerAddMapping", (void*)SDL_GameControllerAddMapping},
    {"SDL_GameControllerAddMappingsFromRW", (void*)SDL_GameControllerAddMappingsFromRW},
    {"SDL_GameControllerClose", (void*)SDL_GameControllerClose},
    {"SDL_GameControllerGetAxis", (void*)SDL_GameControllerGetAxis},
    {"SDL_GameControllerGetButton", (void*)SDL_GameControllerGetButton},
    {"SDL_GameControllerGetJoystick", (void*)SDL_GameControllerGetJoystick},
    {"SDL_GameControllerMapping", (void*)SDL_GameControllerMapping},
    {"SDL_GameControllerName", (void*)SDL_GameControllerName},
    {"SDL_GameControllerOpen", (void*)SDL_GameControllerOpen},
    {"SDL_GetClosestDisplayMode", (void*)SDL_GetClosestDisplayMode},
    {"SDL_GetCurrentDisplayMode", (void*)SDL_GetCurrentDisplayMode},
    {"SDL_GetDisplayBounds", (void*)SDL_GetDisplayBounds},
    {"SDL_GetDisplayMode", (void*)SDL_GetDisplayMode},
    {"SDL_GetDisplayName", (void*)SDL_GetDisplayName},
    {"SDL_GetError", (void*)SDL_GetError},
    {"SDL_GetGlobalMouseState", (void*)mg_SDL_GetGlobalMouseState},
    {"SDL_GetHint", (void*)SDL_GetHint},
    {"SDL_GetModState", (void*)SDL_GetModState},
    {"SDL_GetMouseState", (void*)SDL_GetMouseState},
    {"SDL_GetNumDisplayModes", (void*)SDL_GetNumDisplayModes},
    {"SDL_GetNumVideoDisplays", (void*)SDL_GetNumVideoDisplays},
    {"SDL_GetVersion", (void*)SDL_GetVersion},
    {"SDL_GetWindowBordersSize", (void*)mg_SDL_GetWindowBordersSize},
    {"SDL_GetWindowDisplayIndex", (void*)SDL_GetWindowDisplayIndex},
    {"SDL_GetWindowFlags", (void*)SDL_GetWindowFlags},
    {"SDL_GetWindowID", (void*)SDL_GetWindowID},
    {"SDL_GetWindowPosition", (void*)SDL_GetWindowPosition},
    {"SDL_GetWindowSize", (void*)SDL_GetWindowSize},
    {"SDL_GetWindowWMInfo", (void*)mg_SDL_GetWindowWMInfo},
    {"SDL_Init", (void*)SDL_Init},
    {"SDL_IsGameController", (void*)SDL_IsGameController},
    {"SDL_JoystickClose", (void*)SDL_JoystickClose},
    {"SDL_JoystickFromInstanceID", (void*)SDL_JoystickFromInstanceID},
    {"SDL_JoystickGetAxis", (void*)SDL_JoystickGetAxis},
    {"SDL_JoystickGetButton", (void*)SDL_JoystickGetButton},
    {"SDL_JoystickGetGUID", (void*)SDL_JoystickGetGUID},
    {"SDL_JoystickGetHat", (void*)SDL_JoystickGetHat},
    {"SDL_JoystickInstanceID", (void*)SDL_JoystickInstanceID},
    {"SDL_JoystickIsHaptic", (void*)SDL_JoystickIsHaptic},
    {"SDL_JoystickName", (void*)SDL_JoystickName},
    {"SDL_JoystickNumAxes", (void*)SDL_JoystickNumAxes},
    {"SDL_JoystickNumButtons", (void*)SDL_JoystickNumButtons},
    {"SDL_JoystickNumHats", (void*)SDL_JoystickNumHats},
    {"SDL_JoystickOpen", (void*)SDL_JoystickOpen},
    {"SDL_LoadBMP_RW", (void*)SDL_LoadBMP_RW},
    {"SDL_NumJoysticks", (void*)SDL_NumJoysticks},
    {"SDL_PollEvent", (void*)SDL_PollEvent},
    {"SDL_PumpEvents", (void*)mg_SDL_PumpEvents},
    {"SDL_Quit", (void*)SDL_Quit},
    {"SDL_RWFromMem", (void*)SDL_RWFromMem},
    {"SDL_SetCursor", (void*)SDL_SetCursor},
    {"SDL_SetHint", (void*)SDL_SetHint},
    {"SDL_SetWindowBordered", (void*)mg_SDL_SetWindowBordered},
    {"SDL_SetWindowFullscreen", (void*)SDL_SetWindowFullscreen},
    {"SDL_SetWindowIcon", (void*)mg_SDL_SetWindowIcon},
    {"SDL_SetWindowPosition", (void*)SDL_SetWindowPosition},
    {"SDL_SetWindowResizable", (void*)mg_SDL_SetWindowResizable},
    {"SDL_SetWindowSize", (void*)SDL_SetWindowSize},
    {"SDL_SetWindowTitle", (void*)SDL_SetWindowTitle},
    {"SDL_ShowCursor", (void*)SDL_ShowCursor},
    {"SDL_ShowWindow", (void*)SDL_ShowWindow},
    {"SDL_WarpMouseInWindow", (void*)SDL_WarpMouseInWindow},
    {"SDL_GetClipboardText", (void*)SDL_GetClipboardText},
    {"SDL_SetClipboardText", (void*)SDL_SetClipboardText},
    {"SDL_free", (void*)SDL_free},
    {NULL, NULL}
};

static const SymEntry kAlSyms[] = {
    {"alAuxiliaryEffectSlotf", (void*)mg_alNoop3f},
    {"alAuxiliaryEffectSloti", (void*)mg_alNoop3i},
    {"alBufferData", (void*)alBufferData},
    {"alBufferi", (void*)mg_alBufferi},
    {"alBufferiv", (void*)mg_alBufferiv},
    {"alDeleteAuxiliaryEffectSlots", (void*)mg_alNoopDel},
    {"alDeleteBuffers", (void*)alDeleteBuffers},
    {"alDeleteEffects", (void*)mg_alNoopDel},
    {"alDeleteFilters", (void*)mg_alNoopDel},
    {"alDeleteSources", (void*)alDeleteSources},
    {"alDistanceModel", (void*)alDistanceModel},
    {"alDopplerFactor", (void*)alDopplerFactor},
    {"alEffectf", (void*)mg_alNoop3f},
    {"alEffecti", (void*)mg_alNoop3i},
    {"alEnable", (void*)alEnable},
    {"alFilterf", (void*)mg_alNoop3f},
    {"alFilteri", (void*)mg_alNoop3i},
    {"alGenAuxiliaryEffectSlots", (void*)mg_alNoopGen},
    {"alGenBuffers", (void*)alGenBuffers},
    {"alGenEffects", (void*)mg_alNoopGen},
    {"alGenFilters", (void*)mg_alNoopGen},
    {"alGenSources", (void*)alGenSources},
    {"alGetBufferi", (void*)alGetBufferi},
    {"alGetEnumValue", (void*)alGetEnumValue},
    {"alGetError", (void*)alGetError},
    {"alGetListener3f", (void*)alGetListener3f},
    {"alGetProcAddress", (void*)alGetProcAddress},
    {"alGetSourcei", (void*)alGetSourcei},
    {"alGetString", (void*)alGetString},
    {"alIsBuffer", (void*)alIsBuffer},
    {"alIsExtensionPresent", (void*)alIsExtensionPresent},
    {"alIsSource", (void*)alIsSource},
    {"alSource3f", (void*)alSource3f},
    {"alSource3i", (void*)alSource3i},
    {"alSourcePause", (void*)alSourcePause},
    {"alSourcePlay", (void*)alSourcePlay},
    {"alSourceQueueBuffers", (void*)alSourceQueueBuffers},
    {"alSourceStop", (void*)alSourceStop},
    {"alSourceUnqueueBuffers", (void*)alSourceUnqueueBuffers},
    {"alSourcef", (void*)alSourcef},
    {"alSourcei", (void*)alSourcei},
    {"alcCaptureCloseDevice", (void*)mg_alcCaptureCloseDevice},
    {"alcCaptureOpenDevice", (void*)alcCaptureOpenDevice},
    {"alcCaptureSamples", (void*)alcCaptureSamples},
    {"alcCaptureStart", (void*)mg_alcCaptureStart},
    {"alcCaptureStop", (void*)mg_alcCaptureStop},
    {"alcCloseDevice", (void*)mg_alcCloseDevice},
    {"alcCreateContext", (void*)alcCreateContext},
    {"alcDestroyContext", (void*)alcDestroyContext},
    {"alcGetCurrentContext", (void*)alcGetCurrentContext},
    {"alcGetError", (void*)alcGetError},
    {"alcGetIntegerv", (void*)alcGetIntegerv},
    {"alcGetString", (void*)alcGetString},
    {"alcIsExtensionPresent", (void*)alcIsExtensionPresent},
    {"alcMakeContextCurrent", (void*)mg_alcMakeContextCurrent},
    {"alcOpenDevice", (void*)mg_alcOpenDevice},
    {NULL, NULL}
};

void* mg_dlopen(const char* filename, int flags) {
    (void)flags;
    if (!filename) return (void*)1;
    if (strstr(filename, "SDL") || strstr(filename, "sdl")) return (void*)1;
    if (strstr(filename, "openal") || strstr(filename, "soft_oal")) return (void*)2;
    if (strstr(filename, "GL") || strstr(filename, "gl")) return (void*)3;
    return (void*)1;
}

void* mg_dlsym(void* handle, const char* symbol) {
    if (!symbol) return NULL;
    if (handle == (void*)2) {
        for (int i = 0; kAlSyms[i].name; i++)
            if (strcmp(kAlSyms[i].name, symbol) == 0) return kAlSyms[i].fn;
    }
    if (handle == (void*)3) {
        for (int i = 0; kGlSyms[i].name; i++)
            if (strcmp(kGlSyms[i].name, symbol) == 0) return kGlSyms[i].fn;
    }
    for (int i = 0; kSdlSyms[i].name; i++)
        if (strcmp(kSdlSyms[i].name, symbol) == 0) return kSdlSyms[i].fn;
    for (int i = 0; kAlSyms[i].name; i++)
        if (strcmp(kAlSyms[i].name, symbol) == 0) return kAlSyms[i].fn;
    for (int i = 0; kGlSyms[i].name; i++)
        if (strcmp(kGlSyms[i].name, symbol) == 0) return kGlSyms[i].fn;
    return NULL;
}

int mg_uname(void* buf) {
    if (buf) {
        memset(buf, 0, 512);
        memcpy(buf, "Linux", 6);
    }
    return 0;
}

void* dlopen(const char* filename, int flags) {
    return mg_dlopen(filename, flags);
}

void* dlsym(void* handle, const char* symbol) {
    return mg_dlsym(handle, symbol);
}

int uname(void* buf) {
    return mg_uname(buf);
}

const char* gnu_get_libc_version(void) {
    return "2.35";
}
