/* Status screen for the bugged-out-sentry: 1.28" round GC9A01, 240x240 RGB565.
 * Minimalist, pink brand accents. The firmware fills a disp_state once a second and
 * calls display_show(); all drawing is hand-rolled (no LVGL) over the Zephyr display
 * API, so it stays small and predictable alongside the BLE stack. */
#ifndef SENTRY_DISPLAY_H
#define SENTRY_DISPLAY_H
#include <stdbool.h>
#include <stdint.h>

struct disp_state {
	uint32_t epoch;        /* wall-clock seconds (0 until the browser sets the clock) */
	bool     clock_set;
	uint32_t uptime_s;
	int      devices;      /* distinct recorders currently tracked */
	uint32_t total_hits;   /* total detections seen */
	uint32_t last_epoch;   /* wall time of the most recent detection (0 if none/clock unset) */
	int      batt_pct;     /* 0..100, or -1 if unknown */
	bool     charging;     /* USB/VBUS present */
	const char *mode;      /* "SCANNING" / "HELD" / "MITM" */
	bool     mode_active;  /* holding or MITMing a target (accent colour) */
};

int  display_init(void);                    /* 0 on success, negative if the panel is absent */
void display_test(void);                     /* boot self-test: solid red, green, blue fills */
void display_show(const struct disp_state *s);

#endif /* SENTRY_DISPLAY_H */
