#include "victron_ble.h"
#include "victron_settings.h"

#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "mbedtls/aes.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/util/util.h"

#define VICTRON_HDR_LEN    7
#define VICTRON_MAX_CIPHER 16

static const char *TAG = "victron_ble";

struct victron_adv_hdr {
    uint16_t prefix;
    uint16_t model_id;
    uint8_t  readout_type;
    uint16_t iv;
};

static struct victron_solar   solar_data;
static struct victron_battery batt_data;

static inline int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

const char *victron_solar_state_str(uint8_t state)
{
    switch (state) {
    case 0:   return "off";
    case 1:   return "low power";
    case 2:   return "fault";
    case 3:   return "bulk";
    case 4:   return "absorption";
    case 5:   return "float";
    case 6:   return "storage";
    case 7:   return "equalize";
    case 9:   return "inverting";
    case 11:  return "power supply";
    case 245: return "starting-up";
    case 246: return "repeated absorption";
    case 247: return "auto equalize";
    case 248: return "battery safe";
    case 252: return "external control";
    default:  return "unknown";
    }
}

const struct victron_solar *victron_get_solar(void)
{
    return &solar_data;
}

const struct victron_battery *victron_get_battery(void)
{
    return &batt_data;
}

/* AES-CTR keystream: ECB-encrypt the 16-byte IV block, XOR with ciphertext. */
static int decrypt_payload(const uint8_t *cipher, uint8_t cipher_len,
                           uint16_t iv_counter,
                           const uint8_t key[VICTRON_KEY_LEN], uint8_t *plain)
{
    uint8_t iv[16] = {0};

    iv[0] = (uint8_t)(iv_counter & 0xFF);
    iv[1] = (uint8_t)(iv_counter >> 8);

    uint8_t keystream[16];
    mbedtls_aes_context ctx;

    mbedtls_aes_init(&ctx);
    if (mbedtls_aes_setkey_enc(&ctx, key, 128) != 0) {
        mbedtls_aes_free(&ctx);
        return -1;
    }
    int err = mbedtls_aes_crypt_ecb(&ctx, MBEDTLS_AES_ENCRYPT, iv, keystream);

    mbedtls_aes_free(&ctx);
    if (err != 0) {
        return -1;
    }

    for (int i = 0; i < cipher_len && i < 16; i++) {
        plain[i] = cipher[i] ^ keystream[i];
    }
    return 0;
}

static uint32_t extract_bits(const uint8_t *data, int *bit_offset, int bits)
{
    uint32_t val = 0;
    int bo = *bit_offset;

    for (int i = 0; i < bits; i++) {
        int byte_idx = (bo + i) / 8;
        int bit_idx = (bo + i) % 8;

        if (data[byte_idx] & (1 << bit_idx)) {
            val |= (1U << i);
        }
    }
    *bit_offset = bo + bits;
    return val;
}

static int32_t extract_signed(const uint8_t *data, int *bit_offset, int bits)
{
    uint32_t raw = extract_bits(data, bit_offset, bits);

    if (raw & (1U << (bits - 1))) {
        raw |= ~((1U << bits) - 1);
    }
    return (int32_t)raw;
}

static void parse_solar(const uint8_t *plain, uint8_t len)
{
    if (len < 12) {
        return;
    }

    int bo = 0;
    uint8_t state = extract_bits(plain, &bo, 8);
    uint8_t error = extract_bits(plain, &bo, 8);
    int16_t bat_v = (int16_t)extract_signed(plain, &bo, 16);
    int16_t bat_i = (int16_t)extract_signed(plain, &bo, 16);
    uint16_t yield = extract_bits(plain, &bo, 16);
    uint16_t pv_w = extract_bits(plain, &bo, 16);
    uint16_t load = extract_bits(plain, &bo, 9);

    solar_data.state = (state != 0xFF) ? state : 0;
    solar_data.error = (error != 0xFF) ? error : 0;
    solar_data.bat_voltage = (bat_v != 0x7FFF) ? bat_v : 0;
    solar_data.bat_current = (bat_i != 0x7FFF) ? bat_i : 0;
    solar_data.yield_today = (yield != 0xFFFF) ? yield * 10 : 0;
    solar_data.pv_power = (pv_w != 0xFFFF) ? pv_w : 0;
    solar_data.load_current = (load != 0x1FF) ? load : 0;
    solar_data.timestamp_ms = now_ms();
    solar_data.valid = true;
}

static void parse_battery(const uint8_t *plain, uint8_t len)
{
    if (len < 15) {
        return;
    }

    int bo = 0;
    uint16_t ttg = extract_bits(plain, &bo, 16);
    int16_t volt = (int16_t)extract_signed(plain, &bo, 16);
    uint16_t alarm = extract_bits(plain, &bo, 16);
    int16_t aux = (int16_t)extract_signed(plain, &bo, 16);
    uint8_t aux_mode = extract_bits(plain, &bo, 2);
    int32_t current = extract_signed(plain, &bo, 22);
    uint32_t consumed = extract_bits(plain, &bo, 20);
    uint16_t soc = extract_bits(plain, &bo, 10);

    batt_data.remaining_mins = (ttg != 0xFFFF) ? ttg : 0;
    batt_data.voltage = (volt != 0x7FFF) ? volt : 0;
    batt_data.alarm = alarm;
    batt_data.aux = aux;
    batt_data.aux_mode = aux_mode;
    batt_data.current = (current != 0x3FFFFF && current != -1) ? current : 0;
    batt_data.consumed_ah = (consumed != 0xFFFFF) ? consumed : 0;
    batt_data.soc = (soc != 0x3FF) ? soc : 0;
    batt_data.timestamp_ms = now_ms();
    batt_data.valid = true;
}

/* NimBLE addr.val is little-endian (val[0] = LSB); our stored addr[] is
 * big-endian display order (addr[0] = MSB). Match across the reversal. */
static enum victron_dev match_addr(const ble_addr_t *addr)
{
    for (int i = 0; i < VICTRON_DEV_COUNT; i++) {
        const struct victron_dev_cfg *cfg = victron_settings_get(i);

        if (!cfg->addr_set) {
            continue;
        }
        bool eq = true;

        for (int b = 0; b < 6; b++) {
            if (cfg->addr[b] != addr->val[5 - b]) {
                eq = false;
                break;
            }
        }
        if (eq) {
            return i;
        }
    }
    return VICTRON_DEV_COUNT;
}

static void handle_mfr_data(const ble_addr_t *addr, const uint8_t *mfr,
                            uint8_t mfr_len)
{
    if (mfr_len < 2) {
        return;
    }

    uint16_t company_id = (uint16_t)mfr[0] | ((uint16_t)mfr[1] << 8);

    if (company_id != VICTRON_MFR_ID) {
        return;
    }

    const uint8_t *vdata = mfr + 2;
    uint8_t vlen = mfr_len - 2;

    if (vlen < VICTRON_HDR_LEN + 2) {
        return;
    }

    struct victron_adv_hdr hdr = {
        .prefix       = (uint16_t)vdata[0] | ((uint16_t)vdata[1] << 8),
        .model_id     = (uint16_t)vdata[2] | ((uint16_t)vdata[3] << 8),
        .readout_type = vdata[4],
        .iv           = (uint16_t)vdata[5] | ((uint16_t)vdata[6] << 8),
    };

    uint8_t key_check = vdata[VICTRON_HDR_LEN];
    const uint8_t *cipher = &vdata[VICTRON_HDR_LEN + 1];
    uint8_t cipher_len = vlen - VICTRON_HDR_LEN - 1;

    if (cipher_len > VICTRON_MAX_CIPHER) {
        cipher_len = VICTRON_MAX_CIPHER;
    }

    enum victron_dev dev = match_addr(addr);

    if (dev >= VICTRON_DEV_COUNT) {
        return;
    }

    const struct victron_dev_cfg *cfg = victron_settings_get(dev);

    if (!cfg->key_set || cfg->key[0] != key_check) {
        return;
    }

    uint8_t plain[VICTRON_MAX_CIPHER];

    if (decrypt_payload(cipher, cipher_len, hdr.iv, cfg->key, plain) < 0) {
        return;
    }

    if (hdr.readout_type == VICTRON_RECORD_SOLAR) {
        parse_solar(plain, cipher_len);
    } else if (hdr.readout_type == VICTRON_RECORD_BATTERY) {
        parse_battery(plain, cipher_len);
    }
}

static int gap_event(struct ble_gap_event *event, void *arg)
{
    if (event->type != BLE_GAP_EVENT_DISC) {
        return 0;
    }

    struct ble_hs_adv_fields fields;

    if (ble_hs_adv_parse_fields(&fields, event->disc.data,
                                event->disc.length_data) != 0) {
        return 0;
    }

    if (fields.mfg_data && fields.mfg_data_len) {
        handle_mfr_data(&event->disc.addr, fields.mfg_data,
                        fields.mfg_data_len);
    }
    return 0;
}

static void start_scan(void)
{
    struct ble_gap_disc_params params = {
        .passive = 1,
        .filter_duplicates = 0,  /* IV changes each advert; keep them all */
        .itvl = 0,
        .window = 0,
        .filter_policy = 0,
        .limited = 0,
    };

    int rc = ble_gap_disc(BLE_OWN_ADDR_PUBLIC, BLE_HS_FOREVER, &params,
                          gap_event, NULL);

    if (rc != 0) {
        ESP_LOGE(TAG, "ble_gap_disc failed: %d", rc);
    } else {
        ESP_LOGI(TAG, "passive scan started");
    }
}

static void on_sync(void)
{
    ble_hs_util_ensure_addr(0);
    start_scan();
}

static void on_reset(int reason)
{
    ESP_LOGW(TAG, "nimble reset, reason=%d", reason);
}

static void host_task(void *param)
{
    nimble_port_run();
    nimble_port_freertos_deinit();
}

int victron_ble_init(void)
{
    esp_err_t err = nimble_port_init();

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nimble_port_init: %s", esp_err_to_name(err));
        return err;
    }

    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.reset_cb = on_reset;

    nimble_port_freertos_init(host_task);
    return ESP_OK;
}
