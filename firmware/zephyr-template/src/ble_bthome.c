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
#define STATUS_SCAN_RETRY_MS 200U
#define STATUS_SCAN_INTERVAL K_MINUTES(5)
#define STATUS_INPUT_QUEUE_SIZE 8U

static struct k_work_delayable bthome_burst_work;
static struct k_work_delayable bthome_burst_stop_work;
static struct k_work_delayable scan_window_work;
static struct k_work_delayable scan_stop_work;
static struct k_work status_work;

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
static struct k_spinlock radio_lock;
static bool scan_active;
static bool adv_active;
static bool burst_active;
static bool scan_starting;
static bool scan_cancel_requested;
static uint32_t bthome_burst_generation;
static uint32_t bthome_burst_stop_generation;

static void stop_status_scan(void)
{
    k_work_cancel_delayable(&scan_stop_work);
    k_spinlock_key_t key = k_spin_lock(&radio_lock);
    bool should_stop = scan_active;
    scan_active = false;
    if (scan_starting) {
        scan_cancel_requested = true;
        should_stop = false;
    } else {
        scan_cancel_requested = false;
    }
    k_spin_unlock(&radio_lock, key);
    if (should_stop) {
        (void)bt_le_scan_stop();
    }
}

static void stop_advertising(void)
{
    k_spinlock_key_t key = k_spin_lock(&radio_lock);
    bool should_stop = adv_active;
    adv_active = false;
    k_spin_unlock(&radio_lock, key);
    if (should_stop) {
        (void)bt_le_adv_stop();
    }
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
    uint32_t generation;
    struct bthome_burst_request request;

    k_spinlock_key_t key = k_spin_lock(&radio_lock);
    if (!burst_active) {
        k_spin_unlock(&radio_lock, key);
        return;
    }
    generation = bthome_burst_generation;
    request = bthome_burst_request;
    k_spin_unlock(&radio_lock, key);

    stop_status_scan();
    stop_advertising();

    uint8_t flags[1];
    uint8_t svc_data[9];
    uint8_t manufacturer_data[8];
    struct bt_data ad[3];
    size_t ad_count =
        build_bthome_ad(&request, ad, flags, svc_data, manufacturer_data);

    static const struct bt_le_adv_param adv_param =
        BT_LE_ADV_PARAM_INIT(BT_LE_ADV_OPT_USE_IDENTITY, 32U, 48U, NULL);
    if (bt_le_adv_start(&adv_param, ad, ad_count, NULL, 0) != 0) {
        LOG_WRN("BTHome burst advertisement failed");
        key = k_spin_lock(&radio_lock);
        if (bthome_burst_generation == generation) {
            bthome_burst_request.packets_sent = 0U;
            burst_active = false;
        }
        k_spin_unlock(&radio_lock, key);
        return;
    }
    key = k_spin_lock(&radio_lock);
    if (bthome_burst_generation == generation) {
        adv_active = true;
        bthome_burst_request.packets_sent++;
        uint8_t packets = bthome_burst_request.packets_sent;
        uint32_t interval_ms = bthome_burst_request.interval_ms;
        k_spin_unlock(&radio_lock, key);
        if (packets >= request.repeat_count) {
            key = k_spin_lock(&radio_lock);
            bthome_burst_stop_generation = bthome_burst_generation;
            k_spin_unlock(&radio_lock, key);
            k_work_reschedule(&bthome_burst_stop_work,
                              K_MSEC(interval_ms));
        } else {
            k_work_reschedule(&bthome_burst_work,
                              K_MSEC(interval_ms));
        }
        return;
    }
    k_spin_unlock(&radio_lock, key);
    (void)bt_le_adv_stop();
}

static void bthome_burst_stop_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    k_spinlock_key_t key = k_spin_lock(&radio_lock);
    bool stop_current_burst =
        bthome_burst_stop_generation == bthome_burst_generation;
    k_spin_unlock(&radio_lock, key);
    if (!stop_current_burst) {
        return;
    }
    stop_advertising();
    key = k_spin_lock(&radio_lock);
    burst_active = false;
    bthome_burst_request.packets_sent = 0U;
    k_spin_unlock(&radio_lock, key);
}

static void start_burst(struct bthome_burst_request *request)
{
    k_work_cancel_delayable(&bthome_burst_work);
    k_work_cancel_delayable(&bthome_burst_stop_work);
    k_work_cancel_delayable(&scan_stop_work);
    stop_status_scan();
    stop_advertising();

    k_spinlock_key_t key = k_spin_lock(&radio_lock);
    burst_active = true;
    bthome_packet_id++;
    request->packet_id = bthome_packet_id;
    request->packets_sent = 0U;
    request->repeat_count = BTHOME_BURST_COUNT;
    request->interval_ms = BTHOME_BURST_MS;
    bthome_burst_request = *request;
    bthome_burst_generation++;
    k_spin_unlock(&radio_lock, key);
    k_work_reschedule(&bthome_burst_work, K_NO_WAIT);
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
        cmd.blinks < 1U || cmd.blinks > 8U ||
        cmd.beep_freq_hz < 1U || cmd.beep_freq_hz > 5000U ||
        cmd.beep_ms < 1U || cmd.beep_ms > 500U) {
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
    k_spinlock_key_t key = k_spin_lock(&radio_lock);
    bool should_stop = scan_active;
    scan_active = false;
    if (scan_starting) {
        scan_cancel_requested = true;
        should_stop = false;
    } else {
        scan_cancel_requested = false;
    }
    k_spin_unlock(&radio_lock, key);
    if (should_stop) {
        (void)bt_le_scan_stop();
    }
}

static void scan_window_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    int ret = start_status_scan();
    if (ret == 0) {
        k_work_reschedule(&scan_stop_work, K_MSEC(STATUS_SCAN_MS));
        k_work_reschedule(&scan_window_work, STATUS_SCAN_INTERVAL);
    } else if (ret == -EBUSY) {
        k_work_reschedule(&scan_window_work,
                          K_MSEC(STATUS_SCAN_RETRY_MS));
    } else {
        k_work_reschedule(&scan_window_work, STATUS_SCAN_INTERVAL);
    }
}

static int start_status_scan(void)
{
    k_spinlock_key_t key = k_spin_lock(&radio_lock);
    if (burst_active) {
        k_spin_unlock(&radio_lock, key);
        return -EBUSY;
    }
    if (scan_active || scan_starting) {
        k_spin_unlock(&radio_lock, key);
        k_work_cancel_delayable(&scan_stop_work);
        k_work_reschedule(&scan_stop_work, K_MSEC(STATUS_SCAN_MS));
        return 0;
    }
    scan_starting = true;
    bool stop_adv = adv_active;
    adv_active = false;
    k_spin_unlock(&radio_lock, key);
    if (stop_adv) {
        (void)bt_le_adv_stop();
    }

    struct bt_le_scan_param scan_param = {
        .type = BT_LE_SCAN_TYPE_PASSIVE,
        .options = BT_LE_SCAN_OPT_NONE,
        .interval = BT_GAP_SCAN_FAST_INTERVAL,
        .window = BT_GAP_SCAN_FAST_WINDOW,
    };
    int ret = bt_le_scan_start(&scan_param, device_found);
    k_spinlock_key_t state_key = k_spin_lock(&radio_lock);
    scan_starting = false;
    bool cancel_requested = scan_cancel_requested;
    scan_cancel_requested = false;
    bool abort_scan = false;
    if (ret != 0) {
        scan_active = false;
        LOG_ERR("Passive status scan start failed: %d", ret);
    } else {
        abort_scan = cancel_requested || burst_active;
        scan_active = !abort_scan;
    }
    k_spin_unlock(&radio_lock, state_key);

    if (ret == 0 && abort_scan) {
        (void)bt_le_scan_stop();
        return -EBUSY;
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
