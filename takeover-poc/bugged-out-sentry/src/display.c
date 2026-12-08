/* Hand-rolled status screen for the round GC9A01. See display.h.
 * Pixels are RGB565, stored big-endian in the framebuffer (the panel wants MSB first),
 * and the whole 240x240 frame is pushed in one display_write once a second. */
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/display.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/logging/log.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include "display.h"
#include "font8x8.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

LOG_MODULE_REGISTER(sydisp, LOG_LEVEL_INF);

#define W 240
#define H 240
#define CX 120
#define CY 120
#define STRIP_H 24   /* strip height (240/24 = 10 strips); also keeps each display_write small */

/* RGB565 from 8-bit components */
#define RGB(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
#define C_BLACK  RGB(0x00, 0x00, 0x00)
#define C_WHITE  RGB(0xFF, 0xFF, 0xFF)
#define C_PINK   RGB(0xFF, 0x1F, 0x8E)   /* brand highlight */
#define C_DIM    RGB(0x7A, 0x7A, 0x88)   /* secondary text */
#define C_RINGBG RGB(0x16, 0x16, 0x1C)   /* unfilled gauge track (dim, so the fill stands out) */
#define C_GREEN  RGB(0x2A, 0xD0, 0x70)   /* charging / healthy */
#define C_RED    RGB(0xFF, 0x33, 0x44)   /* low battery */

static const struct device *disp;
static const struct gpio_dt_spec bl = GPIO_DT_SPEC_GET(DT_ALIAS(sybl), gpios);

/* Strip renderer: instead of a 115 KB full framebuffer (which pushed RAM to 85% and
 * risks a stack overflow when BLE gets busy), we keep one ~11 KB strip and redraw the
 * whole scene into it once per strip. px() writes only pixels that fall in the current
 * strip, so all the drawing code can keep using absolute screen coordinates. */
static uint16_t strip[W * STRIP_H];   /* big-endian RGB565 */
static int strip_y0;                  /* top screen-y of the strip currently being drawn */

static inline void px(int x, int y, uint16_t c)
{
	int sy = y - strip_y0;
	if ((unsigned)x < W && (unsigned)sy < STRIP_H) strip[sy * W + x] = sys_cpu_to_be16(c);
}
static void clear_strip(uint16_t c)
{
	uint16_t v = sys_cpu_to_be16(c);
	for (int i = 0; i < W * STRIP_H; i++) strip[i] = v;
}
static void blit_strip(void)
{
	int h = (strip_y0 + STRIP_H <= H) ? STRIP_H : (H - strip_y0);
	struct display_buffer_descriptor desc = {
		.buf_size = (size_t)W * h * sizeof(uint16_t), .width = W, .pitch = W, .height = h };
	display_write(disp, 0, strip_y0, &desc, strip);
}
static void fill_rect(int x, int y, int w, int h, uint16_t c)
{
	for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) px(i, j, c);
}

/* 8x8 font scaled by an integer factor; transparent background (only fg pixels drawn). */
static void draw_char(int x, int y, char ch, int s, uint16_t c)
{
	unsigned char u = (unsigned char)ch;
	if (u >= 128) u = '?';
	const uint8_t *g = sentry_font8x8[u];
	for (int r = 0; r < 8; r++) {
		uint8_t row = g[r];
		for (int col = 0; col < 8; col++)
			if (row & (1u << col)) fill_rect(x + col * s, y + r * s, s, s, c);
	}
}
static int text_w(const char *str, int s) { return (int)strlen(str) * 8 * s; }
static void draw_text(int x, int y, const char *str, int s, uint16_t c)
{
	for (; *str; str++) { draw_char(x, y, *str, s, c); x += 8 * s; }
}
static void draw_text_center(int cx, int y, const char *str, int s, uint16_t c)
{
	draw_text(cx - text_w(str, s) / 2, y, str, s, c);
}

/* Battery gauge: a thick ring around the rim. The filled arc runs clockwise from the
 * top (12 o'clock) to pct%. Track drawn first, then the filled portion over it. */
static void batt_ring(int pct, uint16_t fg)
{
	if (pct < 0) pct = 0;
	if (pct > 100) pct = 100;
	const int r_out = 119, r_in = 116;   /* thin gauge right at the rim (a few px) */
	const double fill_deg = pct * 3.6;
	for (double t = 0.0; t < 360.0; t += 0.2) {
		double rad = t * (M_PI / 180.0);
		double sx = sin(rad), sy = -cos(rad);   /* t=0 at top, clockwise, screen y down */
		uint16_t c = (t <= fill_deg) ? fg : C_RINGBG;
		for (int rr = r_in; rr <= r_out; rr++)
			px((int)(CX + rr * sx + 0.5), (int)(CY + rr * sy + 0.5), c);
	}
}

/* Boot self-test: solid red, green, blue. If these show, the panel + SPI + blit work. */
void display_test(void)
{
	static const uint16_t cols[3] = { RGB(0xFF,0,0), RGB(0,0xFF,0), RGB(0,0,0xFF) };
	for (int i = 0; i < 3; i++) {
		for (strip_y0 = 0; strip_y0 < H; strip_y0 += STRIP_H) { clear_strip(cols[i]); blit_strip(); }
		k_msleep(450);
	}
}

int display_init(void)
{
	disp = DEVICE_DT_GET(DT_CHOSEN(zephyr_display));
	for (int i = 0; i < 20 && !device_is_ready(disp); i++) k_msleep(100);   /* wait for the driver */
	if (!device_is_ready(disp)) { LOG_WRN("display not ready (wiring/SPI?)"); return -1; }
	if (bl.port) gpio_pin_configure_dt(&bl, GPIO_OUTPUT_ACTIVE);   /* backlight on */
	display_blanking_off(disp);
	LOG_INF("display ready");
	return 0;
}

/* Draw the whole scene in absolute screen coordinates. Called once per strip; px()
 * keeps only the pixels that land in the current strip. */
static void draw_scene(const struct disp_state *s)
{
	char line[40];

	/* rim = battery gauge: green charging, red when low, else pink */
	uint16_t ring = s->charging ? C_GREEN : (s->batt_pct >= 0 && s->batt_pct < 15 ? C_RED : C_PINK);
	batt_ring(s->batt_pct, ring);

	/* mode */
	draw_text_center(CX, 50, s->mode ? s->mode : "", 2, s->mode_active ? C_PINK : C_DIM);

	/* clock (hero) */
	if (s->clock_set) {
		int hh = (s->epoch / 3600) % 24, mm = (s->epoch / 60) % 60, ss = s->epoch % 60;
		snprintf(line, sizeof line, "%02d:%02d:%02d", hh, mm, ss);
	} else {
		strcpy(line, "--:--:--");
	}
	draw_text_center(CX, 84, line, 3, C_WHITE);

	/* devices spotted (count in pink, label dim) */
	snprintf(line, sizeof line, "%d", s->devices);
	int wn = text_w(line, 2), wl = text_w(" SEEN", 2);
	int x = CX - (wn + wl) / 2;
	draw_text(x, 120, line, 2, C_PINK);
	draw_text(x + wn, 120, " SEEN", 2, C_DIM);

	/* last detection time */
	if (s->last_epoch) {
		int hh = (s->last_epoch / 3600) % 24, mm = (s->last_epoch / 60) % 60, ss = s->last_epoch % 60;
		snprintf(line, sizeof line, "LAST %02d:%02d:%02d", hh, mm, ss);
	} else {
		strcpy(line, "LAST --");
	}
	draw_text_center(CX, 144, line, 2, C_DIM);

	/* uptime */
	snprintf(line, sizeof line, "UP %luH %02luM",
		 (unsigned long)(s->uptime_s / 3600), (unsigned long)((s->uptime_s / 60) % 60));
	draw_text_center(CX, 166, line, 2, C_DIM);

	/* battery percentage */
	if (s->batt_pct >= 0) snprintf(line, sizeof line, "%d%%%s", s->batt_pct, s->charging ? " CHG" : "");
	else strcpy(line, "-- %");
	draw_text_center(CX, 190, line, 2, s->charging ? C_GREEN : (s->batt_pct >= 0 && s->batt_pct < 15 ? C_RED : C_PINK));
}

void display_show(const struct disp_state *s)
{
	for (strip_y0 = 0; strip_y0 < H; strip_y0 += STRIP_H) {
		clear_strip(C_BLACK);
		draw_scene(s);      /* redraw the whole scene; px() clips to this strip */
		blit_strip();
	}
}
