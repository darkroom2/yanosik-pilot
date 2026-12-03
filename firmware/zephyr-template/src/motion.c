#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/logging/log.h>

#include "motion.h"
#include "pilot_events.h"
#include "status_led.h"
#include "ble_bthome.h"

LOG_MODULE_DECLARE(pilot);

#define MOTION_SCAN_COOLDOWN_MS 60000LL

static const struct gpio_dt_spec accel_int1 =
    GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), accel_int1_gpios);
static const struct device *const accel_dev =
    DEVICE_DT_GET(DT_ALIAS(accel0));
static const struct i2c_dt_spec accel_i2c =
    I2C_DT_SPEC_GET(DT_ALIAS(accel0));

static struct gpio_callback accel_int1_cb;
static struct k_work accel_int1_work;
static struct k_work motion_scan_work;
static int64_t last_motion_scan_ms = -MOTION_SCAN_COOLDOWN_MS;

static int init_lis2dh_interrupt(void)
{
    if (!device_is_ready(accel_i2c.bus)) {
        return -ENODEV;
    }

    const struct {
        uint8_t reg;
        uint8_t value;
    } lis_config[] = {
        {0x20, 0x57},
        {0x21, 0x09},
        {0x22, 0x40},
        {0x23, 0x88},
        {0x24, 0x08},
        {0x30, 0x2A},
        {0x32, 0x18},
        {0x33, 0x02},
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

static void motion_scan_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    ble_bthome_start_status_scan_from_motion();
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

static void accel_int1_isr(const struct device *dev,
                           struct gpio_callback *cb, uint32_t pins)
{
    ARG_UNUSED(dev); ARG_UNUSED(cb); ARG_UNUSED(pins);
    k_work_submit(&accel_int1_work);
}

int motion_init(void)
{
    k_work_init(&accel_int1_work, accel_int1_handler);
    k_work_init(&motion_scan_work, motion_scan_handler);

    if (!device_is_ready(accel_dev)) {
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
