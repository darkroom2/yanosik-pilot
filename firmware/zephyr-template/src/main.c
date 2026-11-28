#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(template, LOG_LEVEL_INF);

static const struct gpio_dt_spec led_r =
    GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);
static const struct gpio_dt_spec led_g =
    GPIO_DT_SPEC_GET(DT_ALIAS(led1), gpios);
static const struct gpio_dt_spec led_b =
    GPIO_DT_SPEC_GET(DT_ALIAS(led2), gpios);
static const struct gpio_dt_spec btn_plus =
    GPIO_DT_SPEC_GET(DT_ALIAS(sw0), gpios);
static const struct gpio_dt_spec btn_minus =
    GPIO_DT_SPEC_GET(DT_ALIAS(sw1), gpios);
static const struct gpio_dt_spec accel_cs =
    GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), accel_cs_gpios);
static const struct gpio_dt_spec accel_sa0 =
    GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), accel_sa0_gpios);

static const struct device *const accel_dev =
    DEVICE_DT_GET(DT_ALIAS(accel0));
static const struct device *const pwm_dev =
    DEVICE_DT_GET(DT_ALIAS(buzzer_pwm));

static int board_early_init(void)
{
    if (!gpio_is_ready_dt(&accel_cs) || !gpio_is_ready_dt(&accel_sa0)) {
        return -ENODEV;
    }

    gpio_pin_configure_dt(&accel_cs, GPIO_OUTPUT_ACTIVE);
    gpio_pin_configure_dt(&accel_sa0, GPIO_OUTPUT_INACTIVE);
    k_busy_wait(5000);

    return 0;
}

SYS_INIT(board_early_init, POST_KERNEL, 0);

int main(void)
{
    LOG_INF("Zephyr template starting on nRF52832 pilot board");

    if (!gpio_is_ready_dt(&led_r)) {
        LOG_ERR("LED GPIO device is not ready");
        return 0;
    }

    gpio_pin_configure_dt(&led_r, GPIO_OUTPUT_INACTIVE);
    gpio_pin_configure_dt(&led_g, GPIO_OUTPUT_INACTIVE);
    gpio_pin_configure_dt(&led_b, GPIO_OUTPUT_INACTIVE);
    gpio_pin_configure_dt(&btn_plus, GPIO_INPUT);
    gpio_pin_configure_dt(&btn_minus, GPIO_INPUT);

    if (!device_is_ready(accel_dev)) {
        LOG_ERR("LIS2DH accelerometer is not ready");
    } else {
        LOG_INF("LIS2DH initialized");
    }

    if (!device_is_ready(pwm_dev)) {
        LOG_WRN("Differential buzzer PWM is not ready");
    }

    gpio_pin_set_dt(&led_g, 1);
    k_sleep(K_MSEC(150));
    gpio_pin_set_dt(&led_g, 0);

    while (1) {
        k_sleep(K_SECONDS(5));
    }
}
