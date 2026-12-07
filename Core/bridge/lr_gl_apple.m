/* lr_gl.h on iOS: an OpenGL ES 3 context of EAGL's (deprecated by Apple, still there) and a framebuffer of its own. */
#include "lr_gl.h"

#include <TargetConditionals.h>
#if TARGET_OS_IOS || TARGET_OS_TV
#define GLES_SILENCE_DEPRECATION 1
#import <OpenGLES/EAGL.h>
#import <OpenGLES/ES3/gl.h>
#include <dlfcn.h>
#include <stdlib.h>
#include <string.h>

#include "libretro.h"

static EAGLContext* context;
static GLuint fbo, colour, depth;
static int fbW, fbH;
static uint8_t* rowBuf;

int lr_gl_context_type(void) { return RETRO_HW_CONTEXT_OPENGLES3; }

void* lr_gl_proc(const char* name) { return dlsym(RTLD_DEFAULT, name); }

bool lr_gl_create(int width, int height) {
	context = [[EAGLContext alloc] initWithAPI:kEAGLRenderingAPIOpenGLES3];
	if (!context || ![EAGLContext setCurrentContext:context]) return false;
	glGenFramebuffers(1, &fbo);
	glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	glGenRenderbuffers(1, &colour);
	glBindRenderbuffer(GL_RENDERBUFFER, colour);
	glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, width, height);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, colour);
	glGenRenderbuffers(1, &depth);
	glBindRenderbuffer(GL_RENDERBUFFER, depth);
	glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width, height);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depth);
	fbW = width, fbH = height;
	rowBuf = malloc((size_t) width * 4);
	return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE && rowBuf;
}

void lr_gl_make_current(void) {
	if (context && [EAGLContext currentContext] != context) [EAGLContext setCurrentContext:context];
}

void lr_gl_release(void) {
	if (context && [EAGLContext currentContext] == context) [EAGLContext setCurrentContext:nil];
}

uintptr_t lr_gl_framebuffer(void) { return fbo; }

void lr_gl_read(uint8_t* rgba, unsigned width, unsigned height) {
	if (!fbo || !rgba) return;
	if ((int) width > fbW) width = (unsigned) fbW;
	if ((int) height > fbH) height = (unsigned) fbH;
	glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
	glPixelStorei(GL_PACK_ALIGNMENT, 1);
	glReadPixels(0, 0, (GLsizei) width, (GLsizei) height, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
	size_t stride = (size_t) width * 4;
	for (unsigned y = 0; y < height / 2; y++) {
		uint8_t* a = rgba + y * stride;
		uint8_t* b = rgba + (height - 1 - y) * stride;
		memcpy(rowBuf, a, stride);
		memcpy(a, b, stride);
		memcpy(b, rowBuf, stride);
	}
	for (size_t i = 0; i < (size_t) width * height; i++) rgba[i * 4 + 3] = 0xFF;
	glBindFramebuffer(GL_FRAMEBUFFER, fbo);
}

void lr_gl_destroy(void) {
	if (!context) return;
	lr_gl_make_current();
	glDeleteFramebuffers(1, &fbo);
	glDeleteRenderbuffers(1, &colour);
	glDeleteRenderbuffers(1, &depth);
	fbo = colour = depth = 0;
	free(rowBuf);
	rowBuf = NULL;
	[EAGLContext setCurrentContext:nil];
	context = nil;
}

#else
/* A Mac build (the core's tests): no GPU for the cores. */
#include "libretro.h"
int lr_gl_context_type(void) { return RETRO_HW_CONTEXT_OPENGL_CORE; }
bool lr_gl_create(int width, int height) { (void) width, (void) height; return false; }
void lr_gl_make_current(void) {}
void lr_gl_release(void) {}
uintptr_t lr_gl_framebuffer(void) { return 0; }
void* lr_gl_proc(const char* name) { (void) name; return 0; }
void lr_gl_read(uint8_t* rgba, unsigned width, unsigned height) { (void) rgba, (void) width, (void) height; }
void lr_gl_destroy(void) {}
#endif
