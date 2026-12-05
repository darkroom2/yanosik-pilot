#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/logging/log.h>

#include "motion.h"
#include "pilot_events.h"
#include "status_led.h"
#include "ble_bthome.h"
#include "lis2dh_init.h"
#include "motion_retry_logic.h"

LOG_MODULE_DECLARE(pilot);

#ifndef MOTION_SCAN_COOLDOWN_MS
#define MOTION_SCAN_COOLDOWN_MS 60000LL
#endif
#define INT1_RETRY_LIMIT 8U
#define INT1_RETRY_MS 10U
#define INT1_IO_RETRY_MS 100U

static const struct gpio_dt_spec accel_int1 =
    GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), accel_int1_gpios);
static const struct i2c_dt_spec accel_i2c =
    I2C_DT_SPEC_GET(DT_ALIAS(accel0));

static struct gpio_callback accel_int1_cb;
static struct k_work_delayable accel_int1_work;
static struct k_work motion_scan_work;
static struct k_spinlock int1_retry_lock;
static uint8_t int1_retry_count;
static uint32_t int1_edge_generation;
static int64_t last_motion_scan_ms = -MOTION_SCAN_COOLDOWN_MS;

static int lis2dh_write_reg(const void *context, uint8_t reg, uint8_t value)
{
    const struct i2c_dt_spec *i2c = context;
    return i2c_reg_write_byte_dt(i2c, reg, value);
}

static int lis2dh_read_reg(const void *context, uint8_t reg, uint8_t *value)
{
    const struct i2c_dt_spec *i2c = context;
    return i2c_reg_read_byte_dt(i2c, reg, value);
}

static int init_lis2dh_interrupt(void)
{
    if (!device_is_ready(accel_i2c.bus)) {
        return -ENODEV;
    }

    int ret = lis2dh_configure_wake_on_motion(
        &accel_i2c, lis2dh_write_reg, lis2dh_read_reg);
    if (ret != 0) {
        LOG_ERR("LIS2DH configuration or interrupt latch clear failed: %d",
                ret);
    }
    return ret;
}

static void motion_scan_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    ble_bthome_start_status_scan_from_motion();
}

static void reset_int1_retry_count(void)
{
    k_spinlock_key_t key = k_spin_lock(&int1_retry_lock);
    int1_retry_count = 0U;
    k_spin_unlock(&int1_retry_lock, key);
}

static bool schedule_int1_retry(k_timeout_t delay,
                                uint32_t captured_generation)
{
    k_spinlock_key_t key = k_spin_lock(&int1_retry_lock);
    bool edge_arrived = int1_edge_generation != captured_generation;
    struct int1_retry_decision decision =
        int1_retry_decide(int1_retry_count, INT1_RETRY_LIMIT, edge_arrived);
    if (decision.action == INT1_RETRY_IMMEDIATE) {
        k_work_reschedule(&accel_int1_work, K_NO_WAIT);
        k_spin_unlock(&int1_retry_lock, key);
        return true;
    }
    if (decision.limit_reached) {
        k_spin_unlock(&int1_retry_lock, key);
        LOG_WRN("LIS2DH INT1 retry limit reached: %u/%u; waiting for next edge",
                (unsigned int)decision.next_retry_count,
                (unsigned int)INT1_RETRY_LIMIT);
        return false;
    }
    int1_retry_count = decision.next_retry_count;
    k_work_reschedule(&accel_int1_work, delay);
    k_spin_unlock(&int1_retry_lock, key);
    return true;
}

static void retry_int1_if_asserted(uint32_t captured_generation)
{
    int pin_state = gpio_pin_get_dt(&accel_int1);
    if (pin_state < 0) {
        LOG_ERR("LIS2DH INT1 GPIO read failed: %d", pin_state);
        (void)schedule_int1_retry(K_MSEC(INT1_IO_RETRY_MS),
                                  captured_generation);
    } else if (pin_state > 0) {
        (void)schedule_int1_retry(K_MSEC(INT1_RETRY_MS),
                                  captured_generation);
    } else {
        reset_int1_retry_count();
    }
}

static void accel_int1_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    k_spinlock_key_t key = k_spin_lock(&int1_retry_lock);
    uint32_t handler_generation = int1_edge_generation;
    k_spin_unlock(&int1_retry_lock, key);

    uint8_t src = 0U;
    int64_t now_ms = k_uptime_get();

    int ret = i2c_reg_read_byte_dt(&accel_i2c, 0x31, &src);
    if (ret != 0) {
        LOG_ERR("LIS2DH INT1 source read failed: %d", ret);
        (void)schedule_int1_retry(K_MSEC(INT1_IO_RETRY_MS),
                                  handler_generation);
        return;
    }
    if ((src & BIT(6)) == 0U) {
        retry_int1_if_asserted(handler_generation);
        return;
    }
    LOG_DBG("LIS2DH INT1 source=0x%02x", src);

    ble_bthome_burst_motion_event(MOTION_EVT_MOVE);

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

    retry_int1_if_asserted(handler_generation);
}

static void accel_int1_isr(const struct device *dev,
                           struct gpio_callback *cb, uint32_t pins)
{
    ARG_UNUSED(dev); ARG_UNUSED(cb); ARG_UNUSED(pins);
    k_spinlock_key_t key = k_spin_lock(&int1_retry_lock);
    int1_retry_count = 0U;
    int1_edge_generation++;
    k_spin_unlock(&int1_retry_lock, key);
    k_work_reschedule(&accel_int1_work, K_NO_WAIT);
}

int motion_init(void)
{
    k_work_init_delayable(&accel_int1_work, accel_int1_handler);
    k_work_init(&motion_scan_work, motion_scan_handler);

    if (!device_is_ready(accel_i2c.bus)) {
        struct status_cmd error_status = {
            .prio = PRIO_HIGH,
            .rgb_mask = BIT(0),
            .blinks = 3U,
            .beep_freq_hz = 440U,
            .beep_ms = 120U,
        };
        LOG_ERR("LIS2DH accelerometer is not ready");
        trigger_status(&error_status);
        return -ENODEV;
    }

    LOG_INF("LIS2DH ready on I2C0 (SCL=P0.12, SDA=P0.11, ADDR=0x19)");
    if (init_lis2dh_interrupt() == 0) {
        LOG_INF("LIS2DH wake-on-motion interrupt configured");
    } else {
        LOG_WRN("LIS2DH wake-on-motion configuration failed");
        return -EIO;
    }

    if (!gpio_is_ready_dt(&accel_int1)) {
        LOG_ERR("LIS2DH INT1 GPIO is not ready");
        return -ENODEV;
    }
    if (gpio_pin_configure_dt(&accel_int1,
                              GPIO_INPUT | accel_int1.dt_flags) != 0) {
        LOG_ERR("LIS2DH INT1 GPIO configuration failed");
        return -EIO;
    }

    gpio_init_callback(&accel_int1_cb, accel_int1_isr,
                       BIT(accel_int1.pin));
    if (gpio_add_callback(accel_int1.port, &accel_int1_cb) != 0) {
        LOG_ERR("LIS2DH INT1 callback registration failed");
        return -EIO;
    }
    if (gpio_pin_interrupt_configure_dt(
            &accel_int1, GPIO_INT_EDGE_TO_ACTIVE) != 0) {
        LOG_ERR("LIS2DH INT1 interrupt configuration failed");
        return -EIO;
    }
    return 0;
}
