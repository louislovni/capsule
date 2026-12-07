/* A GPU for the cores that draw with one (the 3DS's, Azahar): an OpenGL context of the bridge's own, off screen, its
 * frames read back into the bridge's RGBA picture so the frontends show them as any other core's.
 *   EGL (Android, Linux): an OpenGL ES 3 context on a 1 x 1 pbuffer (or none: Mesa's surfaceless).
 *   WGL (Windows): an OpenGL 3.3 core context on a hidden window.
 *   EAGL (iOS): lr_gl_apple.m.
 * All on the thread that runs the core's frames (lr_gl_make_current before each). */
#ifndef LR_GL_H
#define LR_GL_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The kind of context this platform gives (libretro's retro_hw_context_type: RETRO_HW_CONTEXT_OPENGLES3 or
 * RETRO_HW_CONTEXT_OPENGL_CORE). */
int lr_gl_context_type(void);
/* A context and a framebuffer of [w] x [h] (the core's largest picture): false when the device has no GPU for it. */
/* The current context's version, major * 10 + minor. */
int lr_gl_version(void);
bool lr_gl_create(int width, int height);
void lr_gl_make_current(void);
/* Not current on this thread any more (the frames may run on another: a context is current on one thread at a time). */
void lr_gl_release(void);
/* The framebuffer the core draws into (libretro's get_current_framebuffer). */
uintptr_t lr_gl_framebuffer(void);
/* A GL function by name (libretro's get_proc_address). */
void* lr_gl_proc(const char* name);
/* The frame just drawn ([w] x [h] at the framebuffer's bottom left, GL's origin) into [rgba], top row first. */
void lr_gl_read(uint8_t* rgba, unsigned width, unsigned height);
void lr_gl_destroy(void);

#ifdef __cplusplus
}
#endif
#endif
