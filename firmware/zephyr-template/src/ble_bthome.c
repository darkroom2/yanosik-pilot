#include <zephyr/kernel.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/gap.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>

#include "ble_bthome.h"
#include "status_led.h"

LOG_MODULE_DECLARE(pilot);

#define BTHOME_BURST_COUNT 4U
#define BTHOME_BURST_MS    35U
#define STATUS_SCAN_MS     200U
#define STATUS_SCAN_INTERVAL K_MINUTES(5)
#define STATUS_INPUT_QUEUE_SIZE 8U

static struct k_work_delayable bthome_burst_work;
static struct k_work_delayable bthome_burst_stop_work;
static struct k_work_delayable scan_window_work;
static struct k_work_delayable scan_stop_work;
static struct k_work status_work;

static enum btn_event_type bthome_burst_event;
static bool bthome_burst_plus;
static uint8_t bthome_burst_packets;

static struct status_cmd status_input_queue[STATUS_INPUT_QUEUE_SIZE];
static uint8_t status_input_head;
static uint8_t status_input_tail;
static uint8_t status_input_count;
static struct k_spinlock status_lock;

static const struct bt_data ad_plus_single[] = {
    BT_DATA_BYTES(BT_DATA_FLAGS, BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR),
    BT_DATA_BYTES(BT_DATA_SVC_DATA16, 0xD2, 0xFC, 0x40, 0x3A, 0x01),
    BT_DATA_BYTES(BT_DATA_MANUFACTURER_DATA,
                  0xFF, 0xFF, 'P', 'L', 'T', '1', '+', 0x01),
};
static const struct bt_data ad_plus_double[] = {
    BT_DATA_BYTES(BT_DATA_FLAGS, BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR),
    BT_DATA_BYTES(BT_DATA_SVC_DATA16, 0xD2, 0xFC, 0x40, 0x3A, 0x02),
    BT_DATA_BYTES(BT_DATA_MANUFACTURER_DATA,
                  0xFF, 0xFF, 'P', 'L', 'T', '1', '+', 0x02),
};
static const struct bt_data ad_plus_long[] = {
    BT_DATA_BYTES(BT_DATA_FLAGS, BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR),
    BT_DATA_BYTES(BT_DATA_SVC_DATA16, 0xD2, 0xFC, 0x40, 0x3A, 0x04),
    BT_DATA_BYTES(BT_DATA_MANUFACTURER_DATA,
                  0xFF, 0xFF, 'P', 'L', 'T', '1', '+', 0x04),
};
static const struct bt_data ad_minus_single[] = {
    BT_DATA_BYTES(BT_DATA_FLAGS, BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR),
    BT_DATA_BYTES(BT_DATA_SVC_DATA16, 0xD2, 0xFC, 0x40, 0x3A, 0x01),
    BT_DATA_BYTES(BT_DATA_MANUFACTURER_DATA,
                  0xFF, 0xFF, 'P', 'L', 'T', '1', '-', 0x01),
};
static const struct bt_data ad_minus_double[] = {
    BT_DATA_BYTES(BT_DATA_FLAGS, BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR),
    BT_DATA_BYTES(BT_DATA_SVC_DATA16, 0xD2, 0xFC, 0x40, 0x3A, 0x02),
    BT_DATA_BYTES(BT_DATA_MANUFACTURER_DATA,
                  0xFF, 0xFF, 'P', 'L', 'T', '1', '-', 0x02),
};
static const struct bt_data ad_minus_long[] = {
    BT_DATA_BYTES(BT_DATA_FLAGS, BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR),
    BT_DATA_BYTES(BT_DATA_SVC_DATA16, 0xD2, 0xFC, 0x40, 0x3A, 0x04),
    BT_DATA_BYTES(BT_DATA_MANUFACTURER_DATA,
                  0xFF, 0xFF, 'P', 'L', 'T', '1', '-', 0x04),
};

static bool status_input_enqueue(const struct status_cmd *cmd)
{
    if (status_input_count >= STATUS_INPUT_QUEUE_SIZE) {
        return false;
    }
    status_input_queue[status_input_head] = *cmd;
    status_input_head = (status_input_head + 1U) % STATUS_INPUT_QUEUE_SIZE;
    status_input_count++;
    return true;
}

static bool status_input_dequeue(struct status_cmd *cmd)
{
    if (status_input_count == 0U) {
        return false;
    }
    *cmd = status_input_queue[status_input_tail];
    status_input_tail = (status_input_tail + 1U) % STATUS_INPUT_QUEUE_SIZE;
    status_input_count--;
    return true;
}

static void status_work_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    struct status_cmd cmd;
    for (;;) {
        k_spinlock_key_t key = k_spin_lock(&status_lock);
        bool available = status_input_dequeue(&cmd);
        k_spin_unlock(&status_lock, key);
        if (!available) {
            break;
        }
        trigger_status(&cmd);
    }
}

static void bthome_burst_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    const struct bt_data *ad;
    size_t ad_len;
    (void)bt_le_adv_stop();

    if (bthome_burst_plus) {
        if (bthome_burst_event == BTN_EVT_DOUBLE) {
            ad = ad_plus_double; ad_len = ARRAY_SIZE(ad_plus_double);
        } else if (bthome_burst_event == BTN_EVT_LONG) {
            ad = ad_plus_long; ad_len = ARRAY_SIZE(ad_plus_long);
        } else {
            ad = ad_plus_single; ad_len = ARRAY_SIZE(ad_plus_single);
        }
    } else if (bthome_burst_event == BTN_EVT_DOUBLE) {
        ad = ad_minus_double; ad_len = ARRAY_SIZE(ad_minus_double);
    } else if (bthome_burst_event == BTN_EVT_LONG) {
        ad = ad_minus_long; ad_len = ARRAY_SIZE(ad_minus_long);
    } else {
        ad = ad_minus_single; ad_len = ARRAY_SIZE(ad_minus_single);
    }

    static const struct bt_le_adv_param adv_param =
        BT_LE_ADV_PARAM_INIT(BT_LE_ADV_OPT_NONE, 32U, 48U, NULL);
    if (bt_le_adv_start(&adv_param, ad, ad_len, NULL, 0) != 0) {
        LOG_WRN("BTHome burst advertisement failed");
        bthome_burst_packets = 0U;
        return;
    }

    bthome_burst_packets++;
    if (bthome_burst_packets >= BTHOME_BURST_COUNT) {
        k_work_reschedule(&bthome_burst_stop_work, K_MSEC(BTHOME_BURST_MS));
        return;
    }
    k_work_reschedule(&bthome_burst_work, K_MSEC(BTHOME_BURST_MS));
}

static void bthome_burst_stop_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    (void)bt_le_adv_stop();
    bthome_burst_packets = 0U;
}

void ble_bthome_burst_button_event(bool plus, enum btn_event_type event)
{
    k_work_cancel_delayable(&bthome_burst_work);
    k_work_cancel_delayable(&bthome_burst_stop_work);
    (void)bt_le_adv_stop();
    bthome_burst_plus = plus;
    bthome_burst_event = event;
    bthome_burst_packets = 0U;
    k_work_reschedule(&bthome_burst_work, K_NO_WAIT);
}

static bool status_ad_callback(struct bt_data *data, void *user_data)
{
    ARG_UNUSED(user_data);
    if (data->type != BT_DATA_MANUFACTURER_DATA ||
        data->data_len < 13U ||
        data->data[0] != 0xFF || data->data[1] != 0xFF ||
        data->data[2] != 'P' || data->data[3] != 'L' ||
        data->data[4] != 'T' || data->data[5] != '1') {
        return true;
    }

    struct status_cmd cmd = {
        .prio = data->data[6],
        .rgb_mask = data->data[7],
        .blinks = data->data[8],
        .beep_freq_hz = (uint16_t)data->data[9] |
                        ((uint16_t)data->data[10] << 8),
        .beep_ms = (uint16_t)data->data[11] |
                   ((uint16_t)data->data[12] << 8),
    };
    if (cmd.prio > PRIO_HIGH || cmd.rgb_mask > 0x07U ||
        cmd.blinks > 8U || cmd.beep_freq_hz > 5000U ||
        cmd.beep_ms > 500U) {
        LOG_WRN("Rejected invalid Home Assistant status frame");
        return true;
    }

    k_spinlock_key_t key = k_spin_lock(&status_lock);
    if (!status_input_enqueue(&cmd)) {
        LOG_WRN("Status input queue full; frame dropped");
    }
    k_spin_unlock(&status_lock, key);
    k_work_submit(&status_work);
    return false;
}

static void device_found(const bt_addr_le_t *addr, int8_t rssi,
                         uint8_t type, struct net_buf_simple *ad)
{
    ARG_UNUSED(addr); ARG_UNUSED(rssi); ARG_UNUSED(type);
    bt_data_parse(ad, status_ad_callback, NULL);
}

static int start_status_scan(void);

static void scan_stop_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    (void)bt_le_scan_stop();
}

static void scan_window_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    if (start_status_scan() == 0) {
        k_work_reschedule(&scan_stop_work, K_MSEC(STATUS_SCAN_MS));
    }
    k_work_reschedule(&scan_window_work, STATUS_SCAN_INTERVAL);
}

static int start_status_scan(void)
{
    k_work_cancel_delayable(&scan_stop_work);
    struct bt_le_scan_param scan_param = {
        .type = BT_LE_SCAN_TYPE_PASSIVE,
        .options = BT_LE_SCAN_OPT_NONE,
        .interval = BT_GAP_SCAN_FAST_INTERVAL,
        .window = BT_GAP_SCAN_FAST_WINDOW,
    };
    int ret = bt_le_scan_start(&scan_param, device_found);
    if (ret != 0) {
        LOG_ERR("Passive status scan start failed: %d", ret);
    }
    return ret;
}

void ble_bthome_start_status_scan_from_motion(void)
{
    if (start_status_scan() == 0) {
        k_work_cancel_delayable(&scan_stop_work);
        k_work_reschedule(&scan_stop_work, K_MSEC(STATUS_SCAN_MS));
    }
}

int ble_bthome_init(void)
{
    k_work_init_delayable(&bthome_burst_work, bthome_burst_handler);
    k_work_init_delayable(&bthome_burst_stop_work, bthome_burst_stop_handler);
    k_work_init_delayable(&scan_window_work, scan_window_handler);
    k_work_init_delayable(&scan_stop_work, scan_stop_handler);
    k_work_init(&status_work, status_work_handler);
    k_work_reschedule(&scan_window_work, K_SECONDS(2));
    return 0;
}
