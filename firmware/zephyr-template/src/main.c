#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(template, LOG_LEVEL_INF);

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
static const struct device *const accel_dev =
    DEVICE_DT_GET(DT_ALIAS(accel0));
static const struct device *const pwm_dev =
    DEVICE_DT_GET(DT_ALIAS(buzzer_pwm));

static void set_rgb(bool r, bool g, bool b)
{
    gpio_pin_set_dt(&led_r, r ? 1 : 0);
    gpio_pin_set_dt(&led_g, g ? 1 : 0);
    gpio_pin_set_dt(&led_b, b ? 1 : 0);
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

static void log_accel_sample(const struct device *dev)
{
    struct sensor_value val[3];

    if (sensor_sample_fetch(dev) != 0) {
        LOG_WRN("LIS2DH sample fetch failed");
        return;
    }

    if (sensor_channel_get(dev, SENSOR_CHAN_ACCEL_XYZ, val) != 0) {
        LOG_WRN("LIS2DH channel get failed");
        return;
    }

    LOG_INF("Accel X=%.2f Y=%.2f Z=%.2f m/s2",
        sensor_value_to_double(&val[0]),
        sensor_value_to_double(&val[1]),
        sensor_value_to_double(&val[2]));
}

int main(void)
{
    k_msleep(200);
    LOG_INF("Zephyr template starting on nRF52832 pilot board");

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
        gpio_pin_configure_dt(&btn_plus, GPIO_INPUT) ||
        gpio_pin_configure_dt(&btn_minus, GPIO_INPUT)) {
        LOG_ERR("Failed to configure one or more pilot GPIO pins");
        return 0;
    }

    if (!device_is_ready(accel_dev)) {
        LOG_ERR("LIS2DH accelerometer is not ready");
        set_rgb(true, false, false);
        k_sleep(K_MSEC(500));
        set_rgb(false, false, false);
    } else {
        LOG_INF("LIS2DH ready on I2C0 (SCL=P0.12, SDA=P0.11, ADDR=0x19)");
        log_accel_sample(accel_dev);
        gpio_pin_set_dt(&led_g, 1);
        k_sleep(K_MSEC(150));
        gpio_pin_set_dt(&led_g, 0);
    }

    if (!device_is_ready(pwm_dev)) {
        LOG_WRN("Differential buzzer PWM is not ready");
    }

    while (1) {
        k_sleep(K_SECONDS(5));
    }
}
