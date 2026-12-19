/* test_3dsscreen.c: a 3DS game on one screen (lr_3ds_screen.c): the picture always the top screen's size, the touch
 * screen's window over it (L3, X in Sun / Moon / Ultra, a battle's team screen by itself), touches into it, a tap on
 * the dimmed sides closing it. On a drawn picture, no game. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../bridge/lr_3ds_screen.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

enum { K = 2, W = 400 * K, H = 480 * K };
static uint8_t pic[W * H * 4];

static void fill(int x0, int y0, int w, int h, uint32_t rgb) {
	for (int y = y0 * K; y < (y0 + h) * K; y++)
		for (int x = x0 * K; x < (x0 + w) * K; x++) {
			uint8_t* p = pic + ((size_t) y * W + x) * 4;
			p[0] = rgb >> 16, p[1] = rgb >> 8 & 255, p[2] = rgb & 255, p[3] = 255;
		}
}
/* a bottom screen pixel (x, y) in the whole picture */
static void bottom(int x, int y, uint32_t rgb) { fill(40 + x, 240 + y, 1, 1, rgb); }

static void frames(int n) {
	for (int i = 0; i < n; i++) lr3ds_screen_frame(pic, W, H);
}
/* the app's pointer over the picture shown (400 x 240 in its pixels) */
static int ax(double x) { return (int) (x / 400.0 * 65534.0) - 32767; }
static int ay(double y) { return (int) (y / 240.0 * 65534.0) - 32767; }

int main(void) {
	memset(pic, 0, sizeof pic);
	fill(0, 0, 400, 240, 0xC08040);   /* the top screen */
	fill(40, 240, 320, 240, 0x204060); /* the bottom one */
	lr3ds_screen.action = -1;
	lr3ds_screen.single = true;
	unsigned w = 0, h = 0;

	/* closed: the top screen alone, untouchable */
	frames(2);
	CHECK(lr3ds_screen_view(pic, W, H, &w, &h) == pic && w == 400 * K && h == 240 * K);
	int x, y;
	CHECK(!lr3ds_screen_pointer(true, ax(200), ay(120), &x, &y));
	lr3ds_screen_pointer(false, 0, 0, &x, &y);

	/* L3: the window comes in, the picture keeps its size, the sides dimmed, the touch screen in the middle */
	lr3ds_screen_keys(1u << 14, 0);
	frames(LR3DS_FADE + 1);
	CHECK(lr3ds_screen.bottom && lr3ds_screen.fade == LR3DS_FADE);
	const uint8_t* v = lr3ds_screen_view(pic, W, H, &w, &h);
	CHECK(v && v != pic && w == 400 * K && h == 240 * K);
	CHECK(v[(10 * K * W + 10 * K) * 4] < 0xC0 / 2);                        /* a side: dimmed */
	CHECK(v[((120 * K) * W + 200 * K) * 4 + 2] == 0x60);                   /* the middle: the touch screen */
	/* a touch in it: its place on the bottom screen in the whole picture (x 40 + 160, y 240 + 120) */
	CHECK(lr3ds_screen_pointer(true, ax(200), ay(120), &x, &y));
	CHECK(abs(x - ((int) (200 / 400.0 * 65534) - 32767)) < 200 && abs(y - ((int) (360 / 480.0 * 65534) - 32767)) < 200);
	lr3ds_screen_pointer(false, 0, 0, &x, &y);
	/* a tap on a dimmed side closes it, and goes nowhere */
	CHECK(!lr3ds_screen_pointer(true, ax(10), ay(120), &x, &y));
	lr3ds_screen_pointer(false, 0, 0, &x, &y);
	frames(LR3DS_FADE + 1);
	CHECK(!lr3ds_screen.bottom && lr3ds_screen.fade == 0);
	CHECK(lr3ds_screen_view(pic, W, H, &w, &h) == pic);

	/* X: only in Sun / Moon / Ultra */
	lr3ds_screen_keys(1u << 9, 0);
	frames(2);
	CHECK(!lr3ds_screen.bottom);
	lr3ds_screen.gen7 = true;
	lr3ds_screen_keys(1u << 9, 0);
	frames(2);
	CHECK(lr3ds_screen.bottom && !lr3ds_screen.autoOpen);
	lr3ds_screen_keys(1u << 14, 0); /* L3 closes it */
	frames(LR3DS_FADE + 1);
	CHECK(!lr3ds_screen.bottom);
	lr3ds_screen.gen7 = false;

	/* a battle's team screen (X / Y's: the round blue Back, green slots on red) opens it by itself, and its end closes it */
	bottom(298, 219, 0x65CFEE);
	bottom(30, 20, 0x76E16A);
	bottom(10, 60, 0xA6A6A6);
	bottom(160, 90, 0xB32020);
	frames(5);
	CHECK(lr3ds_screen.menu == LR3DS_MENU_TEAM && lr3ds_screen.bottom && lr3ds_screen.autoOpen);
	fill(40, 240, 320, 240, 0x204060);
	frames(12 + LR3DS_FADE);
	CHECK(lr3ds_screen.menu == LR3DS_MENU_NONE && !lr3ds_screen.bottom);

	/* both screens: no window, the picture the core's */
	lr3ds_screen.single = false;
	CHECK(lr3ds_screen_view(pic, W, H, &w, &h) == NULL);
	lr3ds_screen_keys(1u << 14, 0);
	CHECK(!lr3ds_screen.bottom);

	printf(fails ? "%d failed\n" : "3dsscreen: all passed\n", fails);
	return fails != 0;
}
