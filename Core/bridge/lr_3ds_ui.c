/* lr_3ds_ui.h: Capsule's own menus over a 3DS game's top screen. The font is the engine's (its table renamed here, so
 * nothing of it is shared with the cores' own copy). */
#include "lr_3ds_ui.h"

#include <stdbool.h>
#include <math.h>
#include <string.h>

#define pd_font_glyphs lr3ds_font_glyphs
#define pd_font_glyph_count lr3ds_font_glyph_count
#define pd_font_small_glyphs lr3ds_font_small_glyphs
#define pd_font_small_glyph_count lr3ds_font_small_glyph_count
#define pd_font_small_line lr3ds_font_small_line
#define pd_font_size_set lr3ds_font_size_set
#define pd_font_size_small lr3ds_font_size_small
#define pd_font_text_small lr3ds_font_text_small
#define pd_font_set lr3ds_font_set
#include "../../Engine/ui/pd_font_gen.c"

static void put(const LR3DSCanvas* c, int x, int y, uint32_t rgb) {
	if (x < 0 || y < 0 || (x + 1) * c->k > c->w || (y + 1) * c->k > c->h) return;
	for (int j = 0; j < c->k; j++) {
		uint8_t* p = c->px + ((size_t) (y * c->k + j) * c->w + (size_t) x * c->k) * 4;
		for (int i = 0; i < c->k; i++, p += 4) p[0] = (uint8_t) (rgb >> 16), p[1] = (uint8_t) (rgb >> 8), p[2] = (uint8_t) rgb, p[3] = 255;
	}
}

void lr3dsui_dim(const LR3DSCanvas* c, int keep) {
	const size_t n = (size_t) c->w * c->h * 4;
	for (size_t i = 0; i < n; i += 4) {
		c->px[i] = (uint8_t) (c->px[i] * keep >> 8);
		c->px[i + 1] = (uint8_t) (c->px[i + 1] * keep >> 8);
		c->px[i + 2] = (uint8_t) (c->px[i + 2] * keep >> 8);
	}
}

void lr3dsui_fill(const LR3DSCanvas* c, int x, int y, int w, int h, uint32_t rgb) {
	for (int j = y; j < y + h; j++)
		for (int i = x; i < x + w; i++) put(c, i, j, rgb);
}

/* how far row j (0 at the top) of a box h rows tall with corners of radius r is cut in at each end (whole pixels) */
static int cut(int j, int h, int r) {
	double dy;
	if (j < r) dy = r - j - 0.5;
	else if (j >= h - r) dy = j - (h - r) + 0.5;
	else return 0;
	return r - (int) floor(sqrt((double) r * r - dy * dy) + 0.5);
}

void lr3dsui_box(const LR3DSCanvas* c, int x, int y, int w, int h, int r, uint32_t fill, uint32_t frame, int line) {
	for (int j = 0; j < h; j++) {
		const int in = cut(j, h, r);
		for (int i = in; i < w - in; i++) {
			const bool edge = line > 0 && (j < line || j >= h - line || i < in + line || i >= w - in - line);
			put(c, x + i, y + j, edge ? frame : fill);
		}
	}
	/* the frame along the stepped corners: a pixel whose neighbour above / below is outside */
	if (line > 0)
		for (int j = 0; j < h; j++) {
			const int in = cut(j, h, r);
			for (int i = in; i < w - in; i++) {
				const int up = j > 0 ? cut(j - 1, h, r) : w, down = j < h - 1 ? cut(j + 1, h, r) : w;
				if (i < up || i >= w - up || i < down || i >= w - down) put(c, x + i, y + j, frame);
			}
		}
}

static uint32_t next_cp(const char** s) {
	const unsigned char* p = (const unsigned char*) *s;
	uint32_t cp = *p++;
	if (cp >= 0xF0) cp = (cp & 7) << 18 | (p[0] & 63u) << 12 | (p[1] & 63u) << 6 | (p[2] & 63u), p += 3;
	else if (cp >= 0xE0) cp = (cp & 15) << 12 | (p[0] & 63u) << 6 | (p[1] & 63u), p += 2;
	else if (cp >= 0xC0) cp = (cp & 31) << 6 | (p[0] & 63u), p += 1;
	*s = (const char*) p;
	return cp;
}

static const struct pd_glyph* glyph(uint32_t cp) {
	for (int i = 0; i < lr3ds_font_glyph_count; i++)
		if (lr3ds_font_glyphs[i].codepoint == cp) return &lr3ds_font_glyphs[i];
	for (int i = 0; i < lr3ds_font_glyph_count; i++)
		if (lr3ds_font_glyphs[i].codepoint == '?') return &lr3ds_font_glyphs[i];
	return NULL;
}

static int draw(const LR3DSCanvas* c, int x, int y, const char* s, uint32_t rgb) {
	int x0 = x;
	while (*s) {
		const struct pd_glyph* g = glyph(next_cp(&s));
		if (!g) continue;
		if (c)
			for (int j = 0; j < PD_FONT_HEIGHT; j++)
				for (int i = 0; i < 16; i++)
					if (g->rows[j] >> i & 1) put(c, x + i, y + j, rgb);
		x += g->advance;
	}
	return x - x0;
}

int lr3dsui_text(const LR3DSCanvas* c, int x, int y, const char* s, uint32_t rgb, uint32_t shadow) {
	if (shadow != LR3DSUI_NO_SHADOW) draw(c, x + 1, y + 1, s, shadow);
	return draw(c, x, y, s, rgb);
}

int lr3dsui_text_width(const char* s) { return draw(NULL, 0, 0, s, 0); }

void lr3dsui_text_center(const LR3DSCanvas* c, int x, int y, const char* s, uint32_t rgb, uint32_t shadow) {
	lr3dsui_text(c, x - lr3dsui_text_width(s) / 2, y, s, rgb, shadow);
}
