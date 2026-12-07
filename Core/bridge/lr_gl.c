/* lr_gl.h: the bridge's own off-screen OpenGL context (EGL on Android and Linux, WGL on Windows). */
#include "lr_gl.h"

#if !defined(__APPLE__)

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "libretro.h"

/* The few GL entry points used here, by pointer (no GL headers or libraries to link: the context hands them out). */
typedef unsigned int GLenum, GLuint, GLbitfield;
typedef int GLint, GLsizei;
#define GL_FRAMEBUFFER 0x8D40
#define GL_RENDERBUFFER 0x8D41
#define GL_COLOR_ATTACHMENT0 0x8CE0
#define GL_DEPTH_STENCIL_ATTACHMENT 0x821A
#define GL_RGBA8 0x8058
#define GL_DEPTH24_STENCIL8 0x88F0
#define GL_RGBA 0x1908
#define GL_UNSIGNED_BYTE 0x1401
#define GL_PACK_ALIGNMENT 0x0D05
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#define GL_READ_FRAMEBUFFER 0x8CA8
#define GL_READ_FRAMEBUFFER_BINDING 0x8CAA
#define GL_PIXEL_PACK_BUFFER 0x88EB
#define GL_PIXEL_PACK_BUFFER_BINDING 0x88ED
#define GL_PACK_ROW_LENGTH 0x0D02
#define GL_PACK_SKIP_ROWS 0x0D03
#define GL_PACK_SKIP_PIXELS 0x0D04
#define GL_READ_BUFFER 0x0C02
#define GL_COLOR_ATTACHMENT0_ 0x8CE0

#ifdef _WIN32
#define GLAPI __stdcall
#else
#define GLAPI
#endif
static void(GLAPI* glGenFramebuffers_)(GLsizei, GLuint*);
static void(GLAPI* glBindFramebuffer_)(GLenum, GLuint);
static void(GLAPI* glGenRenderbuffers_)(GLsizei, GLuint*);
static void(GLAPI* glBindRenderbuffer_)(GLenum, GLuint);
static void(GLAPI* glRenderbufferStorage_)(GLenum, GLenum, GLsizei, GLsizei);
static void(GLAPI* glFramebufferRenderbuffer_)(GLenum, GLenum, GLenum, GLuint);
static GLenum(GLAPI* glCheckFramebufferStatus_)(GLenum);
static void(GLAPI* glReadPixels_)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*);
static void(GLAPI* glPixelStorei_)(GLenum, GLint);
static void(GLAPI* glDeleteFramebuffers_)(GLsizei, const GLuint*);
static void(GLAPI* glDeleteRenderbuffers_)(GLsizei, const GLuint*);
static void(GLAPI* glFinish_)(void);
static void(GLAPI* glGetIntegerv_)(GLenum, GLint*);
static void(GLAPI* glBindBuffer_)(GLenum, GLuint);
static void(GLAPI* glReadBuffer_)(GLenum);

static GLuint fbo, colour, depth;
static int fbW, fbH;
static uint8_t* rowBuf;

static bool load_gl(void) {
#define L(name) *(void**) &name##_ = lr_gl_proc(#name)
	L(glGenFramebuffers);
	L(glBindFramebuffer);
	L(glGenRenderbuffers);
	L(glBindRenderbuffer);
	L(glRenderbufferStorage);
	L(glFramebufferRenderbuffer);
	L(glCheckFramebufferStatus);
	L(glReadPixels);
	L(glPixelStorei);
	L(glDeleteFramebuffers);
	L(glDeleteRenderbuffers);
	L(glFinish);
	L(glGetIntegerv);
	L(glBindBuffer);
	L(glReadBuffer);
#undef L
	return glGenFramebuffers_ && glBindFramebuffer_ && glGenRenderbuffers_ && glBindRenderbuffer_ && glRenderbufferStorage_ &&
	       glFramebufferRenderbuffer_ && glCheckFramebufferStatus_ && glReadPixels_ && glPixelStorei_;
}

static bool make_fbo(int w, int h) {
	glGenFramebuffers_(1, &fbo);
	glBindFramebuffer_(GL_FRAMEBUFFER, fbo);
	glGenRenderbuffers_(1, &colour);
	glBindRenderbuffer_(GL_RENDERBUFFER, colour);
	glRenderbufferStorage_(GL_RENDERBUFFER, GL_RGBA8, w, h);
	glFramebufferRenderbuffer_(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, colour);
	glGenRenderbuffers_(1, &depth);
	glBindRenderbuffer_(GL_RENDERBUFFER, depth);
	glRenderbufferStorage_(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
	glFramebufferRenderbuffer_(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depth);
	fbW = w, fbH = h;
	rowBuf = malloc((size_t) w * 4);
	return glCheckFramebufferStatus_(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE && rowBuf;
}

uintptr_t lr_gl_framebuffer(void) { return fbo; }

void lr_gl_read(uint8_t* rgba, unsigned width, unsigned height) {
	if (!fbo || !rgba) return;
	if ((int) width > fbW) width = (unsigned) fbW;
	if ((int) height > fbH) height = (unsigned) fbH;
	/* The core's GL state as it left it (a pixel-pack buffer bound would take the pixels instead of rgba: a black
	   picture), set for the read, then put back - the core keeps its own copy of that state. */
	GLint readFb = 0, packBuf = 0, align = 4, rowLen = 0, skipRows = 0, skipPixels = 0, readBuf = 0;
	if (glGetIntegerv_) {
		glGetIntegerv_(GL_READ_FRAMEBUFFER_BINDING, &readFb);
		glGetIntegerv_(GL_PIXEL_PACK_BUFFER_BINDING, &packBuf);
		glGetIntegerv_(GL_PACK_ALIGNMENT, &align);
		glGetIntegerv_(GL_PACK_ROW_LENGTH, &rowLen);
		glGetIntegerv_(GL_PACK_SKIP_ROWS, &skipRows);
		glGetIntegerv_(GL_PACK_SKIP_PIXELS, &skipPixels);
	}
	glBindFramebuffer_(GL_READ_FRAMEBUFFER, fbo);
	if (glGetIntegerv_) glGetIntegerv_(GL_READ_BUFFER, &readBuf);
	if (glReadBuffer_) glReadBuffer_(GL_COLOR_ATTACHMENT0_);
	if (packBuf && glBindBuffer_) glBindBuffer_(GL_PIXEL_PACK_BUFFER, 0);
	glPixelStorei_(GL_PACK_ALIGNMENT, 1);
	glPixelStorei_(GL_PACK_ROW_LENGTH, 0);
	glPixelStorei_(GL_PACK_SKIP_ROWS, 0);
	glPixelStorei_(GL_PACK_SKIP_PIXELS, 0);
	glReadPixels_(0, 0, (GLsizei) width, (GLsizei) height, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
	glPixelStorei_(GL_PACK_ALIGNMENT, align);
	glPixelStorei_(GL_PACK_ROW_LENGTH, rowLen);
	glPixelStorei_(GL_PACK_SKIP_ROWS, skipRows);
	glPixelStorei_(GL_PACK_SKIP_PIXELS, skipPixels);
	if (packBuf && glBindBuffer_) glBindBuffer_(GL_PIXEL_PACK_BUFFER, (GLuint) packBuf);
	if (readBuf && glReadBuffer_) glReadBuffer_((GLenum) readBuf);
	glBindFramebuffer_(GL_READ_FRAMEBUFFER, (GLuint) readFb);
	/* GL's rows go up: the top row first, as the other cores' pictures. */
	size_t stride = (size_t) width * 4;
	for (unsigned y = 0; y < height / 2; y++) {
		uint8_t* a = rgba + y * stride;
		uint8_t* b = rgba + (height - 1 - y) * stride;
		memcpy(rowBuf, a, stride);
		memcpy(a, b, stride);
		memcpy(b, rowBuf, stride);
	}
	for (size_t i = 0; i < (size_t) width * height; i++) rgba[i * 4 + 3] = 0xFF;
}

static void drop_fbo(void) {
	if (fbo && glDeleteFramebuffers_) glDeleteFramebuffers_(1, &fbo);
	if (colour && glDeleteRenderbuffers_) glDeleteRenderbuffers_(1, &colour);
	if (depth && glDeleteRenderbuffers_) glDeleteRenderbuffers_(1, &depth);
	fbo = colour = depth = 0;
	free(rowBuf);
	rowBuf = NULL;
}

/* The context's OpenGL (ES) version, as major * 10 + minor (0: none current). */
int lr_gl_version(void) {
	void (*get)(unsigned, int*) = (void (*)(unsigned, int*)) lr_gl_proc("glGetIntegerv");
	if (!get) return 0;
	int major = 0, minor = 0;
	get(0x821B /* GL_MAJOR_VERSION */, &major);
	get(0x821C /* GL_MINOR_VERSION */, &minor);
	return major * 10 + minor;
}

#if defined(_WIN32)
/* ---- WGL: an OpenGL 3.3 core context on a hidden window ---- */
#include <windows.h>

#define WGL_CONTEXT_MAJOR_VERSION_ARB 0x2091
#define WGL_CONTEXT_MINOR_VERSION_ARB 0x2092
#define WGL_CONTEXT_PROFILE_MASK_ARB 0x9126
#define WGL_CONTEXT_CORE_PROFILE_BIT_ARB 0x00000001

static HWND wnd;
static HDC dc;
static HGLRC rc;
static HMODULE opengl32;

int lr_gl_context_type(void) { return RETRO_HW_CONTEXT_OPENGL_CORE; }

void* lr_gl_proc(const char* name) {
	void* p = (void*) wglGetProcAddress(name);
	if (p == NULL || p == (void*) 1 || p == (void*) 2 || p == (void*) 3 || p == (void*) -1) {
		if (!opengl32) opengl32 = LoadLibraryA("opengl32.dll");
		p = opengl32 ? (void*) GetProcAddress(opengl32, name) : NULL;
	}
	return p;
}

bool lr_gl_create(int width, int height) {
	WNDCLASSA wc;
	memset(&wc, 0, sizeof wc);
	wc.lpfnWndProc = DefWindowProcA;
	wc.hInstance = GetModuleHandleA(NULL);
	wc.lpszClassName = "CapsuleGL";
	RegisterClassA(&wc);
	wnd = CreateWindowA("CapsuleGL", "", WS_OVERLAPPEDWINDOW, 0, 0, 16, 16, NULL, NULL, wc.hInstance, NULL);
	if (!wnd) return false;
	dc = GetDC(wnd);
	PIXELFORMATDESCRIPTOR pfd;
	memset(&pfd, 0, sizeof pfd);
	pfd.nSize = sizeof pfd;
	pfd.nVersion = 1;
	pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
	pfd.iPixelType = PFD_TYPE_RGBA;
	pfd.cColorBits = 32;
	pfd.cDepthBits = 24;
	pfd.cStencilBits = 8;
	int format = ChoosePixelFormat(dc, &pfd);
	if (!format || !SetPixelFormat(dc, format, &pfd)) return false;
	HGLRC legacy = wglCreateContext(dc);
	if (!legacy || !wglMakeCurrent(dc, legacy)) return false;
	HGLRC(WINAPI * create)(HDC, HGLRC, const int*) = (HGLRC(WINAPI*)(HDC, HGLRC, const int*)) wglGetProcAddress("wglCreateContextAttribsARB");
	/* The newest core profile the driver gives (a 3DS core wants 4.3), down to 3.3. */
	static const int versions[][2] = {{4, 6}, {4, 5}, {4, 4}, {4, 3}, {4, 2}, {4, 1}, {4, 0}, {3, 3}};
	for (size_t i = 0; create && !rc && i < sizeof versions / sizeof versions[0]; i++) {
		const int attrs[] = {WGL_CONTEXT_MAJOR_VERSION_ARB, versions[i][0], WGL_CONTEXT_MINOR_VERSION_ARB, versions[i][1],
		                     WGL_CONTEXT_PROFILE_MASK_ARB, WGL_CONTEXT_CORE_PROFILE_BIT_ARB, 0};
		rc = create(dc, NULL, attrs);
	}
	wglMakeCurrent(NULL, NULL);
	wglDeleteContext(legacy);
	if (!rc || !wglMakeCurrent(dc, rc)) return false;
	return load_gl() && make_fbo(width, height);
}

void lr_gl_make_current(void) {
	if (rc && wglGetCurrentContext() != rc) wglMakeCurrent(dc, rc);
}

void lr_gl_release(void) {
	if (rc && wglGetCurrentContext() == rc) wglMakeCurrent(NULL, NULL);
}

void lr_gl_destroy(void) {
	if (!rc) return;
	lr_gl_make_current();
	drop_fbo();
	wglMakeCurrent(NULL, NULL);
	wglDeleteContext(rc);
	ReleaseDC(wnd, dc);
	DestroyWindow(wnd);
	rc = NULL, dc = NULL, wnd = NULL;
}

#else
/* ---- EGL: an OpenGL ES 3 context on a 1 x 1 pbuffer (libEGL opened by name: nothing to link, no headers) ---- */
#include <dlfcn.h>

typedef void* EGLDisplay;
typedef void* EGLContext;
typedef void* EGLSurface;
typedef void* EGLConfig;
typedef int EGLint;
typedef unsigned EGLBoolean;
#define EGL_NONE 0x3038
#define EGL_SURFACE_TYPE 0x3033
#define EGL_PBUFFER_BIT 0x0001
#define EGL_RENDERABLE_TYPE 0x3040
#define EGL_OPENGL_ES3_BIT 0x0040
#define EGL_RED_SIZE 0x3024
#define EGL_GREEN_SIZE 0x3023
#define EGL_BLUE_SIZE 0x3022
#define EGL_CONTEXT_CLIENT_VERSION 0x3098
#define EGL_WIDTH 0x3057
#define EGL_HEIGHT 0x3056
#define EGL_OPENGL_ES_API 0x30A0

static void* libegl;
static EGLDisplay (*eglGetDisplay_)(void*);
static EGLBoolean (*eglInitialize_)(EGLDisplay, EGLint*, EGLint*);
static EGLBoolean (*eglBindAPI_)(unsigned);
static EGLBoolean (*eglChooseConfig_)(EGLDisplay, const EGLint*, EGLConfig*, EGLint, EGLint*);
static EGLContext (*eglCreateContext_)(EGLDisplay, EGLConfig, EGLContext, const EGLint*);
static EGLSurface (*eglCreatePbufferSurface_)(EGLDisplay, EGLConfig, const EGLint*);
static EGLBoolean (*eglMakeCurrent_)(EGLDisplay, EGLSurface, EGLSurface, EGLContext);
static EGLContext (*eglGetCurrentContext_)(void);
static EGLBoolean (*eglDestroySurface_)(EGLDisplay, EGLSurface);
static EGLBoolean (*eglDestroyContext_)(EGLDisplay, EGLContext);
static void* (*eglGetProcAddress_)(const char*);

static EGLDisplay display;
static EGLContext context;
static EGLSurface surface;

/* Android: OpenGL ES 3; a Linux desktop (the tests): OpenGL 3.3 core, as the cores built for it ask. */
#ifdef __ANDROID__
#define DESKTOP_GL 0
#else
#define DESKTOP_GL 1
#endif
#define EGL_OPENGL_API 0x30A2
#define EGL_OPENGL_BIT 0x0008
#define EGL_CONTEXT_MAJOR_VERSION 0x3098
#define EGL_CONTEXT_MINOR_VERSION 0x30FB
#define EGL_CONTEXT_OPENGL_PROFILE_MASK 0x30FD
#define EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT 0x00000001

int lr_gl_context_type(void) { return DESKTOP_GL ? RETRO_HW_CONTEXT_OPENGL_CORE : RETRO_HW_CONTEXT_OPENGLES3; }

void* lr_gl_proc(const char* name) {
	void* p = eglGetProcAddress_ ? eglGetProcAddress_(name) : NULL;
	if (!p) {
		static void* gles;
		if (!gles) gles = dlopen("libGLESv3.so", RTLD_NOW);
		if (!gles) gles = dlopen("libGLESv2.so", RTLD_NOW);
		if (!gles) gles = dlopen("libGLESv2.so.2", RTLD_NOW);
		p = gles ? dlsym(gles, name) : NULL;
	}
	return p;
}

bool lr_gl_create(int width, int height) {
	if (!libegl) libegl = dlopen("libEGL.so", RTLD_NOW);
	if (!libegl) libegl = dlopen("libEGL.so.1", RTLD_NOW);
	if (!libegl) return false;
#define E(name) *(void**) &name##_ = dlsym(libegl, #name)
	E(eglGetDisplay);
	E(eglInitialize);
	E(eglBindAPI);
	E(eglChooseConfig);
	E(eglCreateContext);
	E(eglCreatePbufferSurface);
	E(eglMakeCurrent);
	E(eglGetCurrentContext);
	E(eglDestroySurface);
	E(eglDestroyContext);
	E(eglGetProcAddress);
#undef E
	if (!eglGetDisplay_ || !eglInitialize_ || !eglChooseConfig_ || !eglCreateContext_ || !eglMakeCurrent_) return false;
	display = eglGetDisplay_(NULL);
	if (!display || !eglInitialize_(display, NULL, NULL)) return false;
	eglBindAPI_(DESKTOP_GL ? EGL_OPENGL_API : EGL_OPENGL_ES_API);
	const EGLint config[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, DESKTOP_GL ? EGL_OPENGL_BIT : EGL_OPENGL_ES3_BIT,
	                         EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_NONE};
	EGLConfig chosen;
	EGLint count = 0;
	if (!eglChooseConfig_(display, config, &chosen, 1, &count) || count < 1) return false;
	const EGLint attrs[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, DESKTOP_GL ? 3 : 0,
	                        DESKTOP_GL ? EGL_CONTEXT_OPENGL_PROFILE_MASK : EGL_NONE, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE};
	context = eglCreateContext_(display, chosen, NULL, attrs);
	if (!context) return false;
	const EGLint pb[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
	surface = eglCreatePbufferSurface_(display, chosen, pb);
	if (!eglMakeCurrent_(display, surface, surface, context)) return false;
	return load_gl() && make_fbo(width, height);
}

void lr_gl_make_current(void) {
	if (context && eglGetCurrentContext_() != context) eglMakeCurrent_(display, surface, surface, context);
}

void lr_gl_release(void) {
	if (context && eglGetCurrentContext_() == context) eglMakeCurrent_(display, NULL, NULL, NULL);
}

void lr_gl_destroy(void) {
	if (!context) return;
	lr_gl_make_current();
	drop_fbo();
	eglMakeCurrent_(display, NULL, NULL, NULL);
	if (surface) eglDestroySurface_(display, surface);
	eglDestroyContext_(display, context);
	context = NULL, surface = NULL;
}
#endif

#endif /* !__APPLE__ */
