/* lr_3ds_ui.h: Capsule's own menus drawn over a 3DS game's top screen (lr_3ds_screen.c's): boxes and text in Pixel
 * Operator (the engine's 1-bit font, Engine/ui/pd_font_gen.c, kept to this file), in the top screen's pixels (400 x
 * 240) at the picture's scale. */
#pragma once

#include <stdint.h>

typedef struct {
	uint8_t* px; /* R G B A */
	int w, h;    /* the picture's size */
	int k;       /* its scale: one top screen pixel = k x k */
} LR3DSCanvas;

/* everything darker (keep: 0-256) */
void lr3dsui_dim(const LR3DSCanvas* c, int keep);
void lr3dsui_fill(const LR3DSCanvas* c, int x, int y, int w, int h, uint32_t rgb);
/* a box with corners stepped in whole pixels (r), a frame (line px, 0: none) round its fill */
void lr3dsui_box(const LR3DSCanvas* c, int x, int y, int w, int h, int r, uint32_t fill, uint32_t frame, int line);
/* text (UTF-8, French letters) from its top left; shadow 0xFF000000: none. Returns its width. */
int lr3dsui_text(const LR3DSCanvas* c, int x, int y, const char* s, uint32_t rgb, uint32_t shadow);
int lr3dsui_text_width(const char* s);
/* centred on x */
void lr3dsui_text_center(const LR3DSCanvas* c, int x, int y, const char* s, uint32_t rgb, uint32_t shadow);
#define LR3DSUI_NO_SHADOW 0xFF000000u
#define LR3DSUI_LINE 16 /* a line of text's height */
