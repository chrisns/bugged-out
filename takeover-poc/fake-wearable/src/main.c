/*
 * fake-wearable: a synthetic BLE recording pendant, used to prove two things
 * WITHOUT owning any particular rival device:
 *
 *   1. Device-agnosticism. This advertises a NON-Omi profile (a "Fieldy"-shaped
 *      128-bit audio service, taken from the public catalogue) with its own
 *      characteristic layout. If the bugged-out-mitm implant occupies, mirrors, clones
 *      and relays a profile it has never been told about, the attack is generic.
 *
 *   2. That encryption is the fix. Build the SAME peripheral with
 *      EXTRA_CONF_FILE=prj-encrypted.conf and its GATT values require LE Secure
 *      Connections. The implant can still see the structure but cannot read a
 *      value or enable a notification without the pairing keys, so nothing
 *      crosses. Same attacker, same code, a wall.
 *
 * The audio stream is synthetic: each notification carries a recognisable
 * marker ("FIELDY-LIVE-MITM") so a capture through the clone proves the exact
 * bytes crossed the man-in-the-middle. The relay is codec-agnostic, so the
 * payload need not be real Opus to prove the path.
 *
 * Authorised research. This emulates a device profile; it is not a claim about
 * any real product's security, only a stand-in to exercise the attack.
 */
#include <zephyr/kernel.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/uuid.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/logging/log.h>
#include <hal/nrf_power.h>
#include <string.h>

LOG_MODULE_REGISTER(fake_wearable, LOG_LEVEL_INF);

/* A deliberately non-Omi profile: the "Fieldy" 128-bit service from the public
 * catalogue, with our own audio-notify, codec-read and battery characteristics. */
#define FW_SVC_VAL   BT_UUID_128_ENCODE(0x4fafc201, 0x1fb5, 0x459e, 0x8fcc, 0xc5c9c331914b)
#define FW_AUDIO_VAL BT_UUID_128_ENCODE(0x4fafc202, 0x1fb5, 0x459e, 0x8fcc, 0xc5c9c331914b)
#define FW_CODEC_VAL BT_UUID_128_ENCODE(0x4fafc203, 0x1fb5, 0x459e, 0x8fcc, 0xc5c9c331914b)
static struct bt_uuid_128 fw_svc   = BT_UUID_INIT_128(FW_SVC_VAL);
static struct bt_uuid_128 fw_audio = BT_UUID_INIT_128(FW_AUDIO_VAL);
static struct bt_uuid_128 fw_codec = BT_UUID_INIT_128(FW_CODEC_VAL);

/* Access permissions: plain in the open build, encrypted in the secure build.
 * This single switch is the whole difference between "in scope" and "walled". */
#ifdef CONFIG_FAKE_ENCRYPTED
#define FW_READ_PERM BT_GATT_PERM_READ_ENCRYPT
#define FW_CCC_PERM  (BT_GATT_PERM_READ_ENCRYPT | BT_GATT_PERM_WRITE_ENCRYPT)
#define FW_MODE_STR  "ENCRYPTED (requires bonding)"
#else
#define FW_READ_PERM BT_GATT_PERM_READ
#define FW_CCC_PERM  (BT_GATT_PERM_READ | BT_GATT_PERM_WRITE)
#define FW_MODE_STR  "OPEN (no pairing)"
#endif

static uint8_t codec_id = 21;   /* Opus 16 kHz, as the class advertises */
static uint8_t battery  = 88;

static ssize_t read_codec(struct bt_conn *conn, const struct bt_gatt_attr *attr,
			  void *buf, uint16_t len, uint16_t offset)
{ return bt_gatt_attr_read(conn, attr, buf, len, offset, &codec_id, sizeof(codec_id)); }

static ssize_t read_battery(struct bt_conn *conn, const struct bt_gatt_attr *attr,
			    void *buf, uint16_t len, uint16_t offset)
{ return bt_gatt_attr_read(conn, attr, buf, len, offset, &battery, sizeof(battery)); }

static volatile bool audio_subscribed;
static void audio_ccc_cfg_changed(const struct bt_gatt_attr *attr, uint16_t value)
{
	audio_subscribed = (value == BT_GATT_CCC_NOTIFY);
	LOG_INF("audio %s", audio_subscribed ? "subscribed" : "unsubscribed");
}

/* [0] primary, [1] audio chrc decl, [2] audio value, [3] audio CCC,
 * [4] codec chrc decl, [5] codec value, [6] battery chrc decl, [7] battery value */
BT_GATT_SERVICE_DEFINE(fake_svc,
	BT_GATT_PRIMARY_SERVICE(&fw_svc),
	BT_GATT_CHARACTERISTIC(&fw_audio.uuid, BT_GATT_CHRC_NOTIFY, 0, NULL, NULL, NULL),
	BT_GATT_CCC(audio_ccc_cfg_changed, FW_CCC_PERM),
	BT_GATT_CHARACTERISTIC(&fw_codec.uuid, BT_GATT_CHRC_READ, FW_READ_PERM, read_codec, NULL, NULL),
	BT_GATT_CHARACTERISTIC(BT_UUID_BAS_BATTERY_LEVEL, BT_GATT_CHRC_READ, FW_READ_PERM,
			       read_battery, NULL, NULL),
);

/* Synthetic audio: Omi-style framing [seq(2), index(1), payload] so victim.py's
 * reassembler works unchanged; payload is a marker that proves the bytes crossed. */
static void stream_thread(void)
{
	static const char marker[] = "FIELDY-LIVE-MITM";
	uint8_t pkt[3 + sizeof(marker)];
	uint16_t seq = 0;
	k_msleep(1000);
	while (1) {
		if (audio_subscribed) {
			pkt[0] = seq & 0xff;
			pkt[1] = (seq >> 8) & 0xff;
			pkt[2] = 0;   /* index 0 = start of a frame */
			memcpy(pkt + 3, marker, sizeof(marker));
			if (bt_gatt_notify(NULL, &fake_svc.attrs[2], pkt, sizeof(pkt)) == 0)
				seq++;
		}
		k_msleep(20);   /* ~50 frames/s, like a real 16 kHz pendant */
	}
}
K_THREAD_DEFINE(stream_tid, 1024, stream_thread, NULL, NULL, NULL, 7, 0, 0);

/* hands-free reflash: open the console at 1200 baud -> UF2 bootloader */
#define ADAFRUIT_UF2_MAGIC 0x57
static void bootloader_touch_thread(void)
{
	const struct device *cdc = DEVICE_DT_GET(DT_CHOSEN(zephyr_console));
	if (!device_is_ready(cdc)) return;
	while (1) {
		uint32_t baud = 0;
		if (uart_line_ctrl_get(cdc, UART_LINE_CTRL_BAUD_RATE, &baud) == 0 && baud == 1200) {
			LOG_INF("1200bps touch: rebooting into UF2 bootloader");
			k_sleep(K_MSEC(50));
			nrf_power_gpregret_set(NRF_POWER, 0, ADAFRUIT_UF2_MAGIC);
			sys_reboot(SYS_REBOOT_COLD);
		}
		k_sleep(K_MSEC(200));
	}
}
K_THREAD_DEFINE(btldr_tid, 768, bootloader_touch_thread, NULL, NULL, NULL, 7, 0, 0);

static const struct bt_data ad[] = {
	BT_DATA_BYTES(BT_DATA_FLAGS, BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR),
	BT_DATA(BT_DATA_UUID128_ALL, fw_svc.val, 16),
};
static const struct bt_data sd[] = {
	BT_DATA(BT_DATA_NAME_COMPLETE, "Fieldy", 6),
};

static void connected(struct bt_conn *conn, uint8_t err)
{
	if (err) { LOG_WRN("connection failed (%u)", err); return; }
	LOG_INF("central connected (a MITM implant or a phone)");
}
static void disconnected(struct bt_conn *conn, uint8_t reason)
{
	audio_subscribed = false;
	LOG_INF("central disconnected (%u); re-advertising", reason);
}
BT_CONN_CB_DEFINE(conn_cbs) = { .connected = connected, .disconnected = disconnected };

int main(void)
{
	int err = bt_enable(NULL);
	if (err) { LOG_ERR("bt_enable failed (%d)", err); return 0; }
	LOG_INF("fake-wearable up: profile 'Fieldy' 4fafc201-... mode=%s", FW_MODE_STR);

	static const struct bt_le_adv_param advp = BT_LE_ADV_PARAM_INIT(
		BT_LE_ADV_OPT_CONNECTABLE, BT_GAP_ADV_FAST_INT_MIN_2, BT_GAP_ADV_FAST_INT_MAX_2, NULL);
	err = bt_le_adv_start(&advp, ad, ARRAY_SIZE(ad), sd, ARRAY_SIZE(sd));
	if (err) { LOG_ERR("adv start failed (%d)", err); return 0; }
	LOG_INF("advertising connectable 'Fieldy' with a 128-bit audio service");

	while (1) {
		k_sleep(K_SECONDS(5));
		LOG_INF("state: mode=%s audio_subscribed=%d", FW_MODE_STR, audio_subscribed);
	}
	return 0;
}
