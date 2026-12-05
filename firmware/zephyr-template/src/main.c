#include <errno.h>

#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/logging/log.h>
#include <zephyr/bluetooth/bluetooth.h>

#include "pilot_events.h"
#include "status_led.h"
#include "buttons.h"
#include "ble_bthome.h"
#include "motion.h"

LOG_MODULE_REGISTER(pilot, LOG_LEVEL_INF);

static const struct gpio_dt_spec accel_cs =
    GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), accel_cs_gpios);
static bool accel_cs_ready;

static int board_early_init(void)
{
    if (!gpio_is_ready_dt(&accel_cs)) {
        LOG_ERR("Accelerometer CS GPIO is not ready");
        return -ENODEV;
    }

    int ret = gpio_pin_configure_dt(&accel_cs, GPIO_OUTPUT_ACTIVE);
    if (ret != 0) {
        LOG_ERR("Accelerometer CS GPIO initialization failed: %d", ret);
        return ret;
    }
    accel_cs_ready = true;
    k_busy_wait(5000);
    return 0;
}

SYS_INIT(board_early_init, POST_KERNEL, 0);

static void on_button_action(bool plus, enum btn_event_type event)
{
    struct status_cmd feedback = {
        .prio = PRIO_NORMAL,
        .rgb_mask = BIT(1),
        .blinks = 1U,
        .beep_freq_hz = 784U,
        .beep_ms = 50U,
    };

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

    trigger_status(&feedback);
    ble_bthome_burst_button_event(plus, event);
}

int main(void)
{
    k_msleep(200);
    LOG_INF("nRF52832 pilot BTHome firmware starting");

    if (status_led_init() != 0) {
        LOG_ERR("Status LED initialization failed");
    }
    if (buttons_init(on_button_action) != 0) {
        LOG_ERR("Button initialization failed");
    }
    if (ble_bthome_init() != 0) {
        LOG_ERR("BLE/BTHome initialization failed");
        return 0;
    }
    if (!accel_cs_ready || !gpio_is_ready_dt(&accel_cs)) {
        LOG_ERR("Skipping LIS2DH initialization because CS GPIO is not ready");
    } else if (motion_init() != 0) {
        LOG_WRN("Motion initialization incomplete");
    }

    if (bt_enable(NULL) != 0) {
        LOG_ERR("Bluetooth initialization failed");
        return 0;
    }

    LOG_INF("BTHome button advertising and status scan ready");
    k_sleep(K_FOREVER);
    return 0;
}
