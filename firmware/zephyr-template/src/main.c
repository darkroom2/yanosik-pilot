#include <errno.h>
#include <stdint.h>

#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/gap.h>

LOG_MODULE_REGISTER(pilot, LOG_LEVEL_INF);

#define DEBOUNCE_MS         50U
#define DOUBLE_CLICK_MS     280U
#define LONG_PRESS_MS       700U
#define PWM_CHANNEL         0U
#define STATUS_QUEUE_SIZE   8U
#define STATUS_INPUT_QUEUE_SIZE 8U
#define STATUS_ON_MS        70U
#define STATUS_GAP_MS       90U
#define BTHOME_BURST_COUNT  4U
#define BTHOME_BURST_MS     35U
#define STATUS_SCAN_MS      200U
#define STATUS_SCAN_INTERVAL K_MINUTES(5)
#define MOTION_SCAN_COOLDOWN_MS 60000LL

enum btn_event_type {
    BTN_EVT_SINGLE = 1,
    BTN_EVT_DOUBLE = 2,
    BTN_EVT_LONG = 3,
};

enum alert_prio {
    PRIO_LOW = 0,
    PRIO_NORMAL = 1,
    PRIO_HIGH = 2,
};

struct status_cmd {
    uint8_t prio;
    uint8_t rgb_mask;
    uint8_t blinks;
    uint16_t beep_freq_hz;
    uint16_t beep_ms;
};

struct btn_fsm {
    const char *name;
    const struct gpio_dt_spec *spec;
    struct gpio_callback cb;
    struct k_work_delayable debounce_work;
    struct k_work_delayable double_work;
    struct k_work_delayable long_work;
    bool pressed;
    bool long_sent;
    uint8_t clicks_pending;
};

static const struct gpio_dt_spec led_r =
    GPIO_DT_SPEC_GET(DT_ALIAS(led_red), gpios);
static const struct gpio_dt_spec led_g =
    GPIO_DT_SPEC_GET(DT_ALIAS(led_green), gpios);
static const struct gpio_dt_spec led_b =
    GPIO_DT_SPEC_GET(DT_ALIAS(led_blue), gpios);
static const struct gpio_dt_spec btn_plus =
    GPIO_DT_SPEC_GET(DT_ALIAS(sw0), gpios);
static const struct gpio_dt_spec btn_minus =
    GPIO_DT_SPEC_GET(DT_ALIAS(sw1), gpios);
static const struct gpio_dt_spec accel_cs =
    GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), accel_cs_gpios);
static const struct gpio_dt_spec accel_int1 =
    GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), accel_int1_gpios);
static const struct device *const accel_dev =
    DEVICE_DT_GET(DT_ALIAS(accel0));
static const struct i2c_dt_spec accel_i2c =
    I2C_DT_SPEC_GET(DT_ALIAS(accel0));
static const struct device *const pwm_dev =
    DEVICE_DT_GET(DT_ALIAS(buzzer_pwm));

static struct gpio_callback btn_plus_cb;
static struct gpio_callback btn_minus_cb;
static struct gpio_callback accel_int1_cb;
static struct k_work_delayable beep_stop_work;
static struct k_work_delayable led_step_work;
static struct k_work_delayable scan_window_work;
static struct k_work_delayable scan_stop_work;
static struct k_work_delayable bthome_burst_work;
static struct k_work_delayable bthome_burst_stop_work;
static struct k_work accel_int1_work;
static struct k_work status_work;
static struct k_work motion_scan_work;

static struct status_cmd status_queue[STATUS_QUEUE_SIZE];
static uint8_t status_head;
static uint8_t status_tail;
static uint8_t status_count;
static struct status_cmd active_status;
static uint8_t active_blinks;
static bool active_led_phase;
static uint8_t active_prio;
static struct k_spinlock status_lock;
static struct status_cmd status_input_queue[STATUS_INPUT_QUEUE_SIZE];
static uint8_t status_input_head;
static uint8_t status_input_tail;
static uint8_t status_input_count;

static struct btn_fsm btn_plus_fsm = {
    .name = "+",
    .spec = &btn_plus,
};
static struct btn_fsm btn_minus_fsm = {
    .name = "-",
    .spec = &btn_minus,
};

static bool pwm_ready;
static bool accel_ready;
static enum btn_event_type bthome_burst_event;
static bool bthome_burst_plus;
static uint8_t bthome_burst_packets;
static int64_t last_motion_scan_ms = -MOTION_SCAN_COOLDOWN_MS;

static void set_rgb(bool r, bool g, bool b)
{
    gpio_pin_set_dt(&led_r, r ? 1 : 0);
    gpio_pin_set_dt(&led_g, g ? 1 : 0);
    gpio_pin_set_dt(&led_b, b ? 1 : 0);
}

static void stop_pwm(void)
{
    if (pwm_ready) {
        int ret = pwm_set(pwm_dev, PWM_CHANNEL, 0U, 0U,
                          PWM_POLARITY_NORMAL);
        if (ret != 0) {
            LOG_ERR("PWM stop failed: %d", ret);
        }
    }
}

static void beep_stop_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    stop_pwm();
}

static void play_beep(uint16_t freq_hz, uint16_t duration_ms)
{
    if (!pwm_ready || freq_hz == 0U || duration_ms == 0U ||
        freq_hz > (NSEC_PER_SEC / 2U)) {
        stop_pwm();
        return;
    }

    uint32_t period_ns = NSEC_PER_SEC / freq_hz;
    uint32_t pulse_ns = period_ns / 2U;

    k_work_cancel_delayable(&beep_stop_work);
    int ret = pwm_set(pwm_dev, PWM_CHANNEL, period_ns, pulse_ns,
                      PWM_POLARITY_NORMAL);
    if (ret == 0) {
        k_work_reschedule(&beep_stop_work, K_MSEC(duration_ms));
    } else {
        LOG_ERR("PWM setup failed: %d (freq=%u Hz)", ret, freq_hz);
        stop_pwm();
    }
}

static bool status_dequeue(struct status_cmd *cmd)
{
    if (status_count == 0U) {
        return false;
    }
    *cmd = status_queue[status_tail];
    status_tail = (status_tail + 1U) % STATUS_QUEUE_SIZE;
    status_count--;
    return true;
}

static bool status_enqueue(const struct status_cmd *cmd)
{
    if (status_count >= STATUS_QUEUE_SIZE) {
        return false;
    }
    status_queue[status_head] = *cmd;
    status_head = (status_head + 1U) % STATUS_QUEUE_SIZE;
    status_count++;
    return true;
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

static void start_status_locked(const struct status_cmd *cmd)
{
    active_status = *cmd;
    active_prio = cmd->prio;
    active_blinks = cmd->blinks == 0U ? 1U : cmd->blinks;
    active_led_phase = false;
}

static bool status_complete(struct status_cmd *next)
{
    active_prio = PRIO_LOW;
    if (!status_dequeue(next)) {
        active_status = (struct status_cmd){0};
        active_blinks = 0U;
        active_led_phase = false;
        return false;
    }

    start_status_locked(next);
    return true;
}

static void led_step_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    struct status_cmd next = {0};
    struct status_cmd pulse = {0};
    bool has_gap = false;
    bool has_next_status = false;
    k_spinlock_key_t key = k_spin_lock(&status_lock);

    if (!active_led_phase) {
        pulse = active_status;
        active_led_phase = true;
        if (active_blinks > 0U) {
            active_blinks--;
        }
        k_spin_unlock(&status_lock, key);

        set_rgb((pulse.rgb_mask & BIT(0)) != 0,
                (pulse.rgb_mask & BIT(1)) != 0,
                (pulse.rgb_mask & BIT(2)) != 0);
        play_beep(pulse.beep_freq_hz, pulse.beep_ms);
        k_work_reschedule(&led_step_work, K_MSEC(STATUS_ON_MS));
        return;
    }

    active_led_phase = false;

    if (active_blinks == 0U) {
        has_next_status = status_complete(&next);
    } else {
        has_gap = true;
    }
    k_spin_unlock(&status_lock, key);

    stop_pwm();
    set_rgb(false, false, false);
    if (has_gap) {
        k_work_reschedule(&led_step_work, K_MSEC(STATUS_GAP_MS));
    } else if (has_next_status) {
        k_work_reschedule(&led_step_work, K_NO_WAIT);
    }
}

static void trigger_status(const struct status_cmd *cmd)
{
    if (cmd == NULL) {
        return;
    }

    bool need_kick = false;
    bool cancel_active = false;
    k_spinlock_key_t key = k_spin_lock(&status_lock);
    if (cmd->prio >= active_prio) {
        start_status_locked(cmd);
        need_kick = true;
        cancel_active = true;
    } else {
        if (!status_enqueue(cmd)) {
            LOG_WRN("Status queue full; command dropped");
        }
    }
    k_spin_unlock(&status_lock, key);
    if (cancel_active) {
        k_work_cancel_delayable(&led_step_work);
        k_work_cancel_delayable(&beep_stop_work);
    }
    stop_pwm();
    if (need_kick) {
        k_work_reschedule(&led_step_work, K_NO_WAIT);
    }
}

static const struct bt_data ad_plus_single[] = {
    BT_DATA_BYTES(BT_DATA_FLAGS, BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR),
    BT_DATA_BYTES(BT_DATA_SVC_DATA16,
                  0xD2, 0xFC, 0x40, 0x3A, 0x01),
    BT_DATA_BYTES(BT_DATA_MANUFACTURER_DATA,
                  0xFF, 0xFF, 'P', 'L', 'T', '1', '+', 0x01),
};

static const struct bt_data ad_plus_double[] = {
    BT_DATA_BYTES(BT_DATA_FLAGS, BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR),
    BT_DATA_BYTES(BT_DATA_SVC_DATA16,
                  0xD2, 0xFC, 0x40, 0x3A, 0x02),
    BT_DATA_BYTES(BT_DATA_MANUFACTURER_DATA,
                  0xFF, 0xFF, 'P', 'L', 'T', '1', '+', 0x02),
};

static const struct bt_data ad_plus_long[] = {
    BT_DATA_BYTES(BT_DATA_FLAGS, BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR),
    BT_DATA_BYTES(BT_DATA_SVC_DATA16,
                  0xD2, 0xFC, 0x40, 0x3A, 0x04),
    BT_DATA_BYTES(BT_DATA_MANUFACTURER_DATA,
                  0xFF, 0xFF, 'P', 'L', 'T', '1', '+', 0x04),
};

static const struct bt_data ad_minus_single[] = {
    BT_DATA_BYTES(BT_DATA_FLAGS, BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR),
    BT_DATA_BYTES(BT_DATA_SVC_DATA16,
                  0xD2, 0xFC, 0x40, 0x3A, 0x01),
    BT_DATA_BYTES(BT_DATA_MANUFACTURER_DATA,
                  0xFF, 0xFF, 'P', 'L', 'T', '1', '-', 0x01),
};

static const struct bt_data ad_minus_double[] = {
    BT_DATA_BYTES(BT_DATA_FLAGS, BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR),
    BT_DATA_BYTES(BT_DATA_SVC_DATA16,
                  0xD2, 0xFC, 0x40, 0x3A, 0x02),
    BT_DATA_BYTES(BT_DATA_MANUFACTURER_DATA,
                  0xFF, 0xFF, 'P', 'L', 'T', '1', '-', 0x02),
};

static const struct bt_data ad_minus_long[] = {
    BT_DATA_BYTES(BT_DATA_FLAGS, BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR),
    BT_DATA_BYTES(BT_DATA_SVC_DATA16,
                  0xD2, 0xFC, 0x40, 0x3A, 0x04),
    BT_DATA_BYTES(BT_DATA_MANUFACTURER_DATA,
                  0xFF, 0xFF, 'P', 'L', 'T', '1', '-', 0x04),
};

static void bthome_burst_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    const struct bt_data *ad;
    size_t ad_len;

    (void)bt_le_adv_stop();

    if (bthome_burst_plus) {
        if (bthome_burst_event == BTN_EVT_DOUBLE) {
            ad = ad_plus_double;
            ad_len = ARRAY_SIZE(ad_plus_double);
        } else if (bthome_burst_event == BTN_EVT_LONG) {
            ad = ad_plus_long;
            ad_len = ARRAY_SIZE(ad_plus_long);
        } else {
            ad = ad_plus_single;
            ad_len = ARRAY_SIZE(ad_plus_single);
        }
    } else {
        if (bthome_burst_event == BTN_EVT_DOUBLE) {
            ad = ad_minus_double;
            ad_len = ARRAY_SIZE(ad_minus_double);
        } else if (bthome_burst_event == BTN_EVT_LONG) {
            ad = ad_minus_long;
            ad_len = ARRAY_SIZE(ad_minus_long);
        } else {
            ad = ad_minus_single;
            ad_len = ARRAY_SIZE(ad_minus_single);
        }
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
        k_work_reschedule(&bthome_burst_stop_work,
                          K_MSEC(BTHOME_BURST_MS));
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

static void ble_burst_button_event(bool plus, enum btn_event_type event)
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
        .beep_ms = data->data_len >= 13U ?
                   (uint16_t)data->data[11] |
                   ((uint16_t)data->data[12] << 8) : 0U,
    };

    if (cmd.prio > PRIO_HIGH ||
        cmd.rgb_mask > 0x07U ||
        cmd.blinks > 8U ||
        cmd.beep_freq_hz > 5000U ||
        cmd.beep_ms > 500U) {
        LOG_WRN("Rejected invalid Home Assistant status frame");
        return true;
    }

    LOG_INF("Status frame: prio=%u rgb=%u blinks=%u tone=%u Hz/%u ms",
            cmd.prio, cmd.rgb_mask, cmd.blinks,
            cmd.beep_freq_hz, cmd.beep_ms);
    k_spinlock_key_t key = k_spin_lock(&status_lock);
    if (!status_input_enqueue(&cmd)) {
        LOG_WRN("Status input queue full; frame dropped");
    }
    k_spin_unlock(&status_lock, key);
    k_work_submit(&status_work);
    return false;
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

static void device_found(const bt_addr_le_t *addr, int8_t rssi,
                         uint8_t type, struct net_buf_simple *ad)
{
    ARG_UNUSED(addr);
    ARG_UNUSED(rssi);
    ARG_UNUSED(type);
    bt_data_parse(ad, status_ad_callback, NULL);
}

static void scan_stop_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    (void)bt_le_scan_stop();
}

static int start_status_scan(void);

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



static void on_button_action(struct btn_fsm *fsm, enum btn_event_type event)
{
    struct status_cmd feedback = {
        .prio = PRIO_NORMAL,
        .rgb_mask = BIT(1),
        .blinks = 1U,
        .beep_freq_hz = 784U,
        .beep_ms = 50U,
    };
    bool plus = fsm == &btn_plus_fsm;

    if (event == BTN_EVT_DOUBLE) {
        feedback.rgb_mask = BIT(2);
        feedback.blinks = 2U;
        feedback.beep_freq_hz = 1046U;
    } else if (event == BTN_EVT_LONG) {
        feedback.prio = PRIO_HIGH;
        feedback.rgb_mask = BIT(0) | BIT(1);
        feedback.blinks = 2U;
        feedback.beep_freq_hz = 523U;
        feedback.beep_ms = 90U;
    }

    LOG_INF("Button '%s' event=%d", fsm->name, (int)event);
    trigger_status(&feedback);
    ble_burst_button_event(plus, event);
}

static void btn_debounce_handler(struct k_work *work)
{
    struct k_work_delayable *dwork = k_work_delayable_from_work(work);
    struct btn_fsm *fsm = CONTAINER_OF(dwork, struct btn_fsm, debounce_work);
    bool is_down = gpio_pin_get_dt(fsm->spec) > 0;

    if (is_down && !fsm->pressed) {
        fsm->pressed = true;
        fsm->long_sent = false;
        k_work_reschedule(&fsm->long_work, K_MSEC(LONG_PRESS_MS));
    } else if (!is_down && fsm->pressed) {
        k_work_cancel_delayable(&fsm->long_work);
        fsm->pressed = false;
        if (!fsm->long_sent) {
            fsm->clicks_pending++;
            k_work_reschedule(&fsm->double_work,
                              K_MSEC(DOUBLE_CLICK_MS));
        }
    }
}

static void btn_double_handler(struct k_work *work)
{
    struct k_work_delayable *dwork =
        k_work_delayable_from_work(work);
    struct btn_fsm *fsm = CONTAINER_OF(dwork, struct btn_fsm, double_work);

    if (fsm->clicks_pending != 0U) {
        enum btn_event_type event = fsm->clicks_pending >= 2U ?
                                    BTN_EVT_DOUBLE : BTN_EVT_SINGLE;
        fsm->clicks_pending = 0U;
        on_button_action(fsm, event);
    }
}

static void btn_long_handler(struct k_work *work)
{
    struct k_work_delayable *dwork =
        k_work_delayable_from_work(work);
    struct btn_fsm *fsm = CONTAINER_OF(dwork, struct btn_fsm, long_work);

    if (fsm->pressed && !fsm->long_sent) {
        fsm->long_sent = true;
        fsm->clicks_pending = 0U;
        k_work_cancel_delayable(&fsm->double_work);
        on_button_action(fsm, BTN_EVT_LONG);
    }
}

static void btn_plus_isr(const struct device *dev,
                         struct gpio_callback *cb, uint32_t pins)
{
    ARG_UNUSED(dev);
    ARG_UNUSED(cb);
    ARG_UNUSED(pins);
    k_work_reschedule(&btn_plus_fsm.debounce_work, K_MSEC(DEBOUNCE_MS));
}

static void btn_minus_isr(const struct device *dev,
                          struct gpio_callback *cb, uint32_t pins)
{
    ARG_UNUSED(dev);
    ARG_UNUSED(cb);
    ARG_UNUSED(pins);
    k_work_reschedule(&btn_minus_fsm.debounce_work, K_MSEC(DEBOUNCE_MS));
}

static int init_buttons(void)
{
    int ret = gpio_pin_configure_dt(&btn_plus,
                                    GPIO_INPUT | btn_plus.dt_flags);
    if (ret == 0) {
        ret = gpio_pin_configure_dt(&btn_minus,
                                    GPIO_INPUT | btn_minus.dt_flags);
    }
    if (ret != 0) {
        LOG_ERR("Button GPIO configuration failed");
        return ret;
    }

    k_work_init_delayable(&btn_plus_fsm.debounce_work, btn_debounce_handler);
    k_work_init_delayable(&btn_minus_fsm.debounce_work, btn_debounce_handler);
    k_work_init_delayable(&btn_plus_fsm.double_work, btn_double_handler);
    k_work_init_delayable(&btn_plus_fsm.long_work, btn_long_handler);
    k_work_init_delayable(&btn_minus_fsm.double_work, btn_double_handler);
    k_work_init_delayable(&btn_minus_fsm.long_work, btn_long_handler);

    gpio_init_callback(&btn_plus_cb, btn_plus_isr, BIT(btn_plus.pin));
    gpio_init_callback(&btn_minus_cb, btn_minus_isr, BIT(btn_minus.pin));

    ret = gpio_add_callback(btn_plus.port, &btn_plus_cb);
    if (ret == 0) {
        ret = gpio_add_callback(btn_minus.port, &btn_minus_cb);
    }
    if (ret == 0) {
        ret = gpio_pin_interrupt_configure_dt(&btn_plus,
                                              GPIO_INT_EDGE_BOTH);
    }
    if (ret == 0) {
        ret = gpio_pin_interrupt_configure_dt(&btn_minus,
                                              GPIO_INT_EDGE_BOTH);
    }
    return ret;
}

static int board_early_init(void)
{
    if (!gpio_is_ready_dt(&accel_cs)) {
        return -ENODEV;
    }
    gpio_pin_configure_dt(&accel_cs, GPIO_OUTPUT_ACTIVE);
    k_busy_wait(5000);
    return 0;
}

SYS_INIT(board_early_init, POST_KERNEL, 0);

static int init_lis2dh_interrupt(void)
{
    if (!device_is_ready(accel_i2c.bus)) {
        return -ENODEV;
    }

    const struct {
        uint8_t reg;
        uint8_t value;
    } lis_config[] = {
        {0x20, 0x57}, /* 100 Hz, low-power, X/Y/Z enabled */
        {0x21, 0x09}, /* normal HPF mode; HPF enabled for AOI1 */
        {0x22, 0x40}, /* interrupt 1 function enabled */
        {0x23, 0x88}, /* block update, 2 g */
        {0x24, 0x08}, /* latch interrupt 1 */
        {0x30, 0x2A}, /* OR, high-event X/Y/Z */
        {0x32, 0x18}, /* motion threshold */
        {0x33, 0x02}, /* minimum interrupt duration */
    };

    for (size_t i = 0U; i < ARRAY_SIZE(lis_config); i++) {
        if (i2c_reg_write_byte_dt(&accel_i2c,
                                  lis_config[i].reg,
                                  lis_config[i].value) != 0) {
            LOG_ERR("LIS2DH register 0x%02x configuration failed",
                    lis_config[i].reg);
            return -EIO;
        }
    }

    uint8_t dummy;
    (void)i2c_reg_read_byte_dt(&accel_i2c, 0x26, &dummy);
    (void)i2c_reg_read_byte_dt(&accel_i2c, 0x31, &dummy);
    return 0;
}

static void accel_int1_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    uint8_t src = 0U;
    int64_t now_ms = k_uptime_get();

    if (i2c_reg_read_byte_dt(&accel_i2c, 0x31, &src) == 0) {
        LOG_DBG("LIS2DH INT1 source=0x%02x", src);
    }

    struct status_cmd motion = {
        .prio = PRIO_LOW,
        .rgb_mask = BIT(1) | BIT(2),
        .blinks = 1U,
        .beep_freq_hz = 0U,
        .beep_ms = 0U,
    };
    trigger_status(&motion);
    if ((now_ms - last_motion_scan_ms) >= MOTION_SCAN_COOLDOWN_MS) {
        last_motion_scan_ms = now_ms;
        k_work_submit(&motion_scan_work);
    }
}

static void motion_scan_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    if (start_status_scan() == 0) {
        k_work_cancel_delayable(&scan_stop_work);
        k_work_reschedule(&scan_stop_work, K_MSEC(STATUS_SCAN_MS));
    }
}

static void accel_int1_isr(const struct device *dev,
                           struct gpio_callback *cb, uint32_t pins)
{
    ARG_UNUSED(dev);
    ARG_UNUSED(cb);
    ARG_UNUSED(pins);
    k_work_submit(&accel_int1_work);
}

int main(void)
{
    k_msleep(200);
    LOG_INF("nRF52832 pilot BTHome firmware starting");

    k_work_init_delayable(&beep_stop_work, beep_stop_handler);
    k_work_init_delayable(&led_step_work, led_step_handler);
    k_work_init_delayable(&scan_window_work, scan_window_handler);
    k_work_init_delayable(&scan_stop_work, scan_stop_handler);
    k_work_init_delayable(&bthome_burst_work, bthome_burst_handler);
    k_work_init_delayable(&bthome_burst_stop_work,
                          bthome_burst_stop_handler);
    k_work_init(&accel_int1_work, accel_int1_handler);
    k_work_init(&motion_scan_work, motion_scan_handler);
    k_work_init(&status_work, status_work_handler);

    if (!gpio_is_ready_dt(&led_r) ||
        !gpio_is_ready_dt(&led_g) ||
        !gpio_is_ready_dt(&led_b) ||
        !gpio_is_ready_dt(&btn_plus) ||
        !gpio_is_ready_dt(&btn_minus)) {
        LOG_ERR("Pilot GPIO device is not ready");
        return 0;
    }

    if (gpio_pin_configure_dt(&led_r, GPIO_OUTPUT_INACTIVE) ||
        gpio_pin_configure_dt(&led_g, GPIO_OUTPUT_INACTIVE) ||
        gpio_pin_configure_dt(&led_b, GPIO_OUTPUT_INACTIVE) ||
        init_buttons() != 0) {
        LOG_ERR("Pilot GPIO initialization failed");
        return 0;
    }

    pwm_ready = device_is_ready(pwm_dev);
    accel_ready = device_is_ready(accel_dev);

    if (!accel_ready) {
        struct status_cmd error_status = {
            .prio = PRIO_HIGH,
            .rgb_mask = BIT(0),
            .blinks = 3U,
            .beep_freq_hz = 440U,
            .beep_ms = 120U,
        };
        LOG_ERR("LIS2DH accelerometer is not ready");
        trigger_status(&error_status);
    } else {
        LOG_INF("LIS2DH ready on I2C0 (SCL=P0.12, SDA=P0.11, ADDR=0x19)");
        if (init_lis2dh_interrupt() == 0) {
            LOG_INF("LIS2DH wake-on-motion interrupt configured");
        } else {
            LOG_WRN("LIS2DH wake-on-motion configuration failed");
        }
    }

    if (gpio_is_ready_dt(&accel_int1) &&
        gpio_pin_configure_dt(&accel_int1,
                              GPIO_INPUT | accel_int1.dt_flags) == 0) {
        gpio_init_callback(&accel_int1_cb, accel_int1_isr,
                           BIT(accel_int1.pin));
        if (gpio_add_callback(accel_int1.port, &accel_int1_cb) == 0) {
            int ret = gpio_pin_interrupt_configure_dt(
                &accel_int1, GPIO_INT_EDGE_TO_ACTIVE);
            if (ret != 0) {
                LOG_ERR("LIS2DH INT1 interrupt configuration failed: %d", ret);
            }
        }
    } else {
        LOG_ERR("LIS2DH INT1 GPIO is not ready or configuration failed");
    }

    if (bt_enable(NULL) != 0) {
        LOG_ERR("Bluetooth initialization failed");
        return 0;
    }

    k_work_reschedule(&scan_window_work, K_SECONDS(2));
    LOG_INF("BTHome button advertising and status scan ready");

    k_sleep(K_FOREVER);
    return 0;
}
