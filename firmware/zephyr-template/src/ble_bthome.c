#include <errno.h>

#include <zephyr/kernel.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/gap.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>

#include "ble_bthome.h"
#include "plt1_status.h"
#include "scan_schedule_logic.h"
#include "status_led.h"

LOG_MODULE_DECLARE(pilot);

#define BTHOME_BURST_COUNT 4U
#define BTHOME_BURST_MS    35U
#define BURST_RADIO_RETRY_MS 15U
#ifndef STATUS_SCAN_MS
#define STATUS_SCAN_MS     200U
#endif
#define STATUS_SCAN_RETRY_MS 200U
#define RADIO_STOP_RETRY_LIMIT 5U
#define MOTION_SCAN_RETRY_LIMIT 10U
#define STATUS_SCAN_INTERVAL K_MINUTES(5)
#define STATUS_INPUT_QUEUE_SIZE 8U

static struct k_work_delayable bthome_burst_work;
static struct k_work_delayable bthome_burst_stop_work;
static struct k_work_delayable scan_window_work;
static struct k_work_delayable scan_stop_work;
static struct k_work_delayable motion_scan_retry_work;
static struct k_work status_work;
static uint8_t motion_scan_retry_count;

enum bthome_burst_frame_type {
    BTHOME_BURST_BUTTON,
    BTHOME_BURST_MOTION,
};

struct bthome_burst_request {
    enum bthome_burst_frame_type frame_type;
    union {
        struct {
            bool plus;
            enum btn_event_type event;
        } button;
        enum motion_event_type motion_event;
    } payload;
    uint8_t packet_id;
    uint8_t packets_sent;
    uint8_t repeat_count;
    uint32_t interval_ms;
};

static struct bthome_burst_request bthome_burst_request;
static uint8_t bthome_packet_id;

static struct status_cmd status_input_queue[STATUS_INPUT_QUEUE_SIZE];
static uint8_t status_input_head;
static uint8_t status_input_tail;
static uint8_t status_input_count;
static struct k_spinlock status_lock;
K_MUTEX_DEFINE(radio_mutex);
static bool scan_active;
static bool adv_active;
static bool burst_active;
static bool scan_state_uncertain;
static bool adv_state_uncertain;
static bool scan_stop_scheduled;
static uint8_t burst_stop_failures;
static uint8_t scan_stop_failures;
static uint32_t bthome_burst_generation;
static uint32_t bthome_burst_stop_generation;

static bool radio_stop_retry_exhausted(uint8_t *failures,
                                       const char *operation)
{
    (*failures)++;
    if (*failures < RADIO_STOP_RETRY_LIMIT) {
        return false;
    }

    LOG_ERR("%s stop failed after %u attempts; clearing radio state",
            operation, (unsigned int)*failures);
    *failures = 0U;
    return true;
}

static void schedule_scan_stop_locked(uint32_t delay_ms)
{
    k_work_reschedule(&scan_stop_work, K_MSEC(delay_ms));
    scan_stop_scheduled = true;
}

static void abandon_burst_locked(void)
{
    scan_state_uncertain = scan_state_uncertain || scan_active;
    adv_state_uncertain = adv_state_uncertain || adv_active;
    scan_active = false;
    adv_active = false;
    burst_active = false;
    bthome_burst_request.packets_sent = 0U;
    burst_stop_failures = 0U;
    scan_stop_scheduled = false;
    k_work_cancel_delayable(&scan_stop_work);
    k_work_reschedule(&scan_window_work, STATUS_SCAN_INTERVAL);
}

static int stop_status_scan_locked(void)
{
    if (!scan_active && !scan_state_uncertain) {
        return 0;
    }

    int ret = bt_le_scan_stop();
    if (ret == 0 || ret == -EALREADY) {
        scan_active = false;
        scan_state_uncertain = false;
        return 0;
    }
    scan_state_uncertain = true;
    LOG_WRN("Passive status scan stop failed: %d", ret);
    return ret;
}

static int stop_advertising_locked(void)
{
    if (!adv_active && !adv_state_uncertain) {
        return 0;
    }

    int ret = bt_le_adv_stop();
    if (ret == 0 || ret == -EALREADY) {
        adv_active = false;
        adv_state_uncertain = false;
        return 0;
    }
    adv_state_uncertain = true;
    LOG_WRN("BTHome advertisement stop failed: %d", ret);
    return ret;
}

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

static size_t build_bthome_ad(struct bthome_burst_request *request,
                              struct bt_data ad[3],
                              uint8_t flags[1],
                              uint8_t svc_data[9],
                              uint8_t manufacturer_data[8])
{
    size_t svc_data_len = 0U;
    flags[0] = BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR;

    svc_data[0] = 0xD2;
    svc_data[1] = 0xFC;
    svc_data[2] = 0x40;
    svc_data[3] = 0x00;
    svc_data[4] = request->packet_id;

    manufacturer_data[0] = 0xFF;
    manufacturer_data[1] = 0xFF;
    manufacturer_data[2] = 'P';
    manufacturer_data[3] = 'L';
    manufacturer_data[4] = 'T';
    manufacturer_data[5] = '1';
    manufacturer_data[6] = 0x00;
    manufacturer_data[7] = 0x00;

    if (request->frame_type == BTHOME_BURST_BUTTON) {
        svc_data_len = 9U;
        svc_data[5] = 0x3A;
        svc_data[6] = 0x00;
        svc_data[7] = 0x3A;
        svc_data[8] = 0x00;
        uint8_t button_event = 0x01U;
        if (request->payload.button.event == BTN_EVT_DOUBLE) {
            button_event = 0x02U;
        } else if (request->payload.button.event == BTN_EVT_LONG) {
            button_event = 0x04U;
        }
        svc_data[6] = request->payload.button.plus ? button_event : 0x00U;
        svc_data[8] = request->payload.button.plus ? 0x00U : button_event;
        manufacturer_data[6] =
            request->payload.button.plus ? '+' : '-';
        manufacturer_data[7] = button_event;
    } else if (request->frame_type == BTHOME_BURST_MOTION) {
        svc_data_len = 7U;
        svc_data[5] = 0x21;
        svc_data[6] = request->payload.motion_event == MOTION_EVT_MOVE ?
                      0x01U : 0x00U;
        manufacturer_data[6] = 'M';
        manufacturer_data[7] = (uint8_t)request->payload.motion_event;
    }

    ad[0].type = BT_DATA_FLAGS;
    ad[0].data = flags;
    ad[0].data_len = 1U;
    ad[1].type = BT_DATA_SVC_DATA16;
    ad[1].data = svc_data;
    ad[1].data_len = svc_data_len;
    ad[2].type = BT_DATA_MANUFACTURER_DATA;
    ad[2].data = manufacturer_data;
    ad[2].data_len = 8U;
    return 3U;
}

static void bthome_burst_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    k_mutex_lock(&radio_mutex, K_FOREVER);
    if (!burst_active) {
        k_mutex_unlock(&radio_mutex);
        return;
    }
    uint32_t generation = bthome_burst_generation;
    struct bthome_burst_request request = bthome_burst_request;

    k_work_cancel_delayable(&scan_stop_work);
    scan_stop_scheduled = false;
    int ret = stop_status_scan_locked();
    if (ret == 0) {
        ret = stop_advertising_locked();
    }
    if (ret != 0) {
        if (radio_stop_retry_exhausted(&burst_stop_failures,
                                       "BTHome burst radio")) {
            abandon_burst_locked();
        } else {
            k_work_reschedule(&bthome_burst_work,
                              K_MSEC(BURST_RADIO_RETRY_MS));
        }
        k_mutex_unlock(&radio_mutex);
        return;
    }
    burst_stop_failures = 0U;

    uint8_t flags[1];
    uint8_t svc_data[9];
    uint8_t manufacturer_data[8];
    struct bt_data ad[3];
    size_t ad_count =
        build_bthome_ad(&request, ad, flags, svc_data, manufacturer_data);

    static const struct bt_le_adv_param adv_param =
        BT_LE_ADV_PARAM_INIT(BT_LE_ADV_OPT_USE_IDENTITY, 32U, 48U, NULL);
    ret = bt_le_adv_start(&adv_param, ad, ad_count, NULL, 0);
    if (ret != 0) {
        LOG_WRN("BTHome burst advertisement failed: %d", ret);
        if (ret == -EALREADY) {
            adv_active = true;
            adv_state_uncertain = false;
            (void)stop_advertising_locked();
        } else {
            adv_active = false;
            adv_state_uncertain = false;
        }
        bthome_burst_request.packets_sent = 0U;
        burst_active = false;
        k_work_reschedule(&scan_window_work,
                          K_MSEC(STATUS_SCAN_RETRY_MS));
        k_mutex_unlock(&radio_mutex);
        return;
    }

    adv_active = true;
    adv_state_uncertain = false;
    bthome_burst_request.packets_sent++;
    uint8_t packets = bthome_burst_request.packets_sent;
    uint32_t interval_ms = bthome_burst_request.interval_ms;
    if (packets >= request.repeat_count) {
        bthome_burst_stop_generation = generation;
        k_work_reschedule(&bthome_burst_stop_work,
                          K_MSEC(interval_ms));
    } else {
        k_work_reschedule(&bthome_burst_work,
                          K_MSEC(interval_ms));
    }
    k_mutex_unlock(&radio_mutex);
}

static void bthome_burst_stop_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    k_mutex_lock(&radio_mutex, K_FOREVER);
    if (!burst_active ||
        bthome_burst_stop_generation != bthome_burst_generation) {
        k_mutex_unlock(&radio_mutex);
        return;
    }

    if (stop_advertising_locked() != 0) {
        if (radio_stop_retry_exhausted(&burst_stop_failures,
                                       "BTHome burst advertisement")) {
            abandon_burst_locked();
        } else {
            k_work_reschedule(&bthome_burst_stop_work,
                              K_MSEC(BURST_RADIO_RETRY_MS));
        }
        k_mutex_unlock(&radio_mutex);
        return;
    }
    burst_stop_failures = 0U;
    burst_active = false;
    bthome_burst_request.packets_sent = 0U;
    k_mutex_unlock(&radio_mutex);
}

static void start_burst(struct bthome_burst_request *request)
{
    k_mutex_lock(&radio_mutex, K_FOREVER);
    k_work_cancel_delayable(&bthome_burst_work);
    k_work_cancel_delayable(&bthome_burst_stop_work);
    k_work_cancel_delayable(&scan_stop_work);
    scan_stop_scheduled = false;
    burst_stop_failures = 0U;
    burst_active = true;
    bthome_packet_id++;
    request->packet_id = bthome_packet_id;
    request->packets_sent = 0U;
    request->repeat_count = BTHOME_BURST_COUNT;
    request->interval_ms = BTHOME_BURST_MS;
    bthome_burst_request = *request;
    bthome_burst_generation++;
    k_work_reschedule(&bthome_burst_work, K_NO_WAIT);
    k_mutex_unlock(&radio_mutex);
}

void ble_bthome_burst_button_event(bool plus, enum btn_event_type event)
{
    struct bthome_burst_request request = {
        .frame_type = BTHOME_BURST_BUTTON,
    };
    request.payload.button.plus = plus;
    request.payload.button.event = event;
    start_burst(&request);
}

void ble_bthome_burst_motion_event(enum motion_event_type event)
{
    struct bthome_burst_request request = {
        .frame_type = BTHOME_BURST_MOTION,
    };
    request.payload.motion_event = event;
    start_burst(&request);
}


static bool status_ad_callback(struct bt_data *data, void *user_data)
{
    ARG_UNUSED(user_data);
    if (data->type != BT_DATA_MANUFACTURER_DATA) {
        return true;
    }

    struct status_cmd cmd;
    enum plt1_status_result result =
        plt1_status_decode(data->data, data->data_len, &cmd);
    if (result == PLT1_STATUS_NOT_MATCHED) {
        return true;
    }
    if (result == PLT1_STATUS_INVALID) {
        LOG_WRN("Rejected invalid Home Assistant status frame");
        return true;
    }

    LOG_INF("Accepted Home Assistant status frame");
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

static int start_status_scan_locked(void)
{
    if (burst_active) {
        return -EBUSY;
    }
    if (scan_active) {
        return 0;
    }

    int ret = stop_advertising_locked();
    if (ret != 0) {
        return ret;
    }

    struct bt_le_scan_param scan_param = {
        .type = BT_LE_SCAN_TYPE_PASSIVE,
        .options = BT_LE_SCAN_OPT_NONE,
        .interval = BT_GAP_SCAN_FAST_INTERVAL,
        .window = BT_GAP_SCAN_FAST_WINDOW,
    };
    ret = bt_le_scan_start(&scan_param, device_found);
    if (ret == 0) {
        scan_active = true;
        scan_state_uncertain = false;
        scan_stop_failures = 0U;
        return 0;
    }
    if (ret == -EALREADY) {
        LOG_WRN("Passive status scan was already active; adopting it");
        scan_active = true;
        scan_state_uncertain = false;
        scan_stop_failures = 0U;
        return 0;
    }

    scan_active = false;
    LOG_ERR("Passive status scan start failed: %d", ret);
    return ret;
}

static void scan_stop_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    k_mutex_lock(&radio_mutex, K_FOREVER);
    scan_stop_scheduled = false;
    int ret = stop_status_scan_locked();
    if (ret != 0) {
        if (radio_stop_retry_exhausted(&scan_stop_failures,
                                       "Passive status scan")) {
            scan_active = false;
            scan_state_uncertain = true;
        } else {
            schedule_scan_stop_locked(STATUS_SCAN_RETRY_MS);
        }
    } else {
        scan_stop_failures = 0U;
    }
    k_mutex_unlock(&radio_mutex);
}

static void scan_window_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    k_mutex_lock(&radio_mutex, K_FOREVER);
    bool scan_was_active = scan_active;
    int ret = start_status_scan_locked();
    if (ret == 0) {
        if (scan_window_stop_decide(scan_was_active,
                                    scan_stop_scheduled) ==
            SCAN_STOP_RESCHEDULE) {
            schedule_scan_stop_locked(STATUS_SCAN_MS);
        }
        k_work_reschedule(&scan_window_work, STATUS_SCAN_INTERVAL);
    } else if (ret == -EBUSY) {
        k_work_reschedule(&scan_window_work,
                          K_MSEC(STATUS_SCAN_RETRY_MS));
    } else {
        k_work_reschedule(&scan_window_work, STATUS_SCAN_INTERVAL);
    }
    k_mutex_unlock(&radio_mutex);
}

void ble_bthome_start_status_scan_from_motion(void)
{
    k_mutex_lock(&radio_mutex, K_FOREVER);
    int ret = start_status_scan_locked();
    if (ret == 0) {
        k_work_cancel_delayable(&motion_scan_retry_work);
        motion_scan_retry_count = 0U;
        schedule_scan_stop_locked(STATUS_SCAN_MS);
    } else if (motion_scan_start_decide(
                   ret, motion_scan_retry_count,
                   MOTION_SCAN_RETRY_LIMIT) ==
               MOTION_SCAN_START_RETRY) {
        motion_scan_retry_count++;
        k_work_reschedule(&motion_scan_retry_work,
                          K_MSEC(STATUS_SCAN_RETRY_MS));
    } else {
        motion_scan_retry_count = 0U;
    }
    k_mutex_unlock(&radio_mutex);
}

static void motion_scan_retry_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    ble_bthome_start_status_scan_from_motion();
}

int ble_bthome_init(void)
{
    k_work_init_delayable(&bthome_burst_work, bthome_burst_handler);
    k_work_init_delayable(&bthome_burst_stop_work, bthome_burst_stop_handler);
    k_work_init_delayable(&scan_window_work, scan_window_handler);
    k_work_init_delayable(&scan_stop_work, scan_stop_handler);
    k_work_init_delayable(&motion_scan_retry_work, motion_scan_retry_handler);
    motion_scan_retry_count = 0U;
    k_work_init(&status_work, status_work_handler);
    k_work_reschedule(&scan_window_work, K_SECONDS(2));
    return 0;
}
