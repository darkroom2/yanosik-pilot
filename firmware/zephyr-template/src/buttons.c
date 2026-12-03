#include <errno.h>

#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>

#include "buttons.h"

LOG_MODULE_DECLARE(pilot);

#define DEBOUNCE_MS     50U
#define DOUBLE_CLICK_MS 280U
#define LONG_PRESS_MS   700U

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

static const struct gpio_dt_spec btn_plus =
    GPIO_DT_SPEC_GET(DT_ALIAS(sw0), gpios);
static const struct gpio_dt_spec btn_minus =
    GPIO_DT_SPEC_GET(DT_ALIAS(sw1), gpios);
static struct gpio_callback btn_plus_cb;
static struct gpio_callback btn_minus_cb;
static button_action_cb action_callback;

static struct btn_fsm btn_plus_fsm = {
    .name = "+",
    .spec = &btn_plus,
};
static struct btn_fsm btn_minus_fsm = {
    .name = "-",
    .spec = &btn_minus,
};

static void btn_debounce_handler(struct k_work *work);
static void btn_double_handler(struct k_work *work);
static void btn_long_handler(struct k_work *work);

static void on_button_action(struct btn_fsm *fsm, enum btn_event_type event)
{
    LOG_INF("Button '%s' event=%d", fsm->name, (int)event);
    if (action_callback != NULL) {
        action_callback(fsm == &btn_plus_fsm, event);
    }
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

int buttons_init(button_action_cb action_cb)
{
    action_callback = action_cb;
    if (!gpio_is_ready_dt(&btn_plus) ||
        !gpio_is_ready_dt(&btn_minus)) {
        LOG_ERR("Button GPIO device is not ready");
        return -ENODEV;
    }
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
