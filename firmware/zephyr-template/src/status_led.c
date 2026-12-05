#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>

#include "status_led_logic.h"
#include "status_led.h"

LOG_MODULE_DECLARE(pilot);

#define PWM_CHANNEL       0U
#define STATUS_QUEUE_SIZE 8U
#define STATUS_ON_MS      70U
#define STATUS_GAP_MS     90U

static const struct gpio_dt_spec led_r =
    GPIO_DT_SPEC_GET(DT_ALIAS(led_red), gpios);
static const struct gpio_dt_spec led_g =
    GPIO_DT_SPEC_GET(DT_ALIAS(led_green), gpios);
static const struct gpio_dt_spec led_b =
    GPIO_DT_SPEC_GET(DT_ALIAS(led_blue), gpios);
static const struct device *const pwm_dev =
    DEVICE_DT_GET(DT_ALIAS(buzzer_pwm));

static struct k_work_delayable beep_stop_work;
static struct k_work_delayable led_step_work;

static struct status_cmd status_queue[STATUS_QUEUE_SIZE];
static uint8_t status_head;
static uint8_t status_tail;
static uint8_t status_count;
static struct status_cmd active_status;
static uint8_t active_blinks;
static bool active_led_phase;
static uint8_t active_prio;
static bool active_status_present;
static struct k_spinlock status_lock;

static bool pwm_ready;
static bool pwm_active;

static void set_rgb(bool r, bool g, bool b)
{
    gpio_pin_set_dt(&led_r, r ? 1 : 0);
    gpio_pin_set_dt(&led_g, g ? 1 : 0);
    gpio_pin_set_dt(&led_b, b ? 1 : 0);
}

static void stop_pwm(void)
{
    if (!pwm_ready || !pwm_active) {
        return;
    }

    int ret = pwm_set(pwm_dev, PWM_CHANNEL, 0U, 0U,
                      PWM_POLARITY_NORMAL);
    if (ret != 0) {
        LOG_ERR("PWM stop failed: %d", ret);
        return;
    }
    pwm_active = false;
}

static void beep_stop_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    stop_pwm();
}

static void play_beep(uint16_t freq_hz, uint16_t duration_ms)
{
    if (!pwm_ready ||
        status_pwm_action_for(pwm_active, false, freq_hz, duration_ms) !=
            STATUS_PWM_START ||
        freq_hz > (NSEC_PER_SEC / 2U)) {
        return;
    }

    uint32_t period_ns = NSEC_PER_SEC / freq_hz;
    uint32_t pulse_ns = period_ns / 2U;

    k_work_cancel_delayable(&beep_stop_work);
    int ret = pwm_set(pwm_dev, PWM_CHANNEL, period_ns, pulse_ns,
                      PWM_POLARITY_NORMAL);
    if (ret == 0) {
        pwm_active = true;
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

static void start_status_locked(const struct status_cmd *cmd)
{
    active_status = *cmd;
    active_prio = cmd->prio;
    active_blinks = cmd->blinks;
    active_led_phase = false;
    active_status_present = true;
}

static bool status_complete(struct status_cmd *next)
{
    active_prio = PRIO_LOW;
    if (!status_dequeue(next)) {
        active_status = (struct status_cmd){0};
        active_blinks = 0U;
        active_led_phase = false;
        active_status_present = false;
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

    set_rgb(false, false, false);
    if (has_gap) {
        k_work_reschedule(&led_step_work, K_MSEC(STATUS_GAP_MS));
    } else if (has_next_status) {
        k_work_reschedule(&led_step_work, K_NO_WAIT);
    }
}

void trigger_status(const struct status_cmd *cmd)
{
    if (cmd == NULL) {
        return;
    }
    /* PLT1 requires a tone; local statuses may use 0/0 for silence. */
    if (cmd->blinks < 1U || cmd->blinks > 8U ||
        cmd->beep_freq_hz > 5000U || cmd->beep_ms > 500U) {
        LOG_WRN("Rejected invalid status command");
        return;
    }

    bool need_kick = false;
    bool cancel_active = false;
    k_spinlock_key_t key = k_spin_lock(&status_lock);
    cancel_active = status_command_preempts_active(
        active_status_present, cmd->prio, active_prio);
    if (!active_status_present || cancel_active) {
        start_status_locked(cmd);
        need_kick = true;
    } else if (!status_enqueue(cmd)) {
        LOG_WRN("Status queue full; command dropped");
    }
    k_spin_unlock(&status_lock, key);

    enum status_pwm_action pwm_action =
        status_pwm_action_for(pwm_active, cancel_active,
                              cmd->beep_freq_hz, cmd->beep_ms);
    if (cancel_active) {
        k_work_cancel_delayable(&led_step_work);
        k_work_cancel_delayable(&beep_stop_work);
    }
    if (pwm_action == STATUS_PWM_STOP) {
        stop_pwm();
    }
    if (need_kick) {
        k_work_reschedule(&led_step_work, K_NO_WAIT);
    }
}

int status_led_init(void)
{
    k_work_init_delayable(&beep_stop_work, beep_stop_handler);
    k_work_init_delayable(&led_step_work, led_step_handler);

    if (!gpio_is_ready_dt(&led_r) ||
        !gpio_is_ready_dt(&led_g) ||
        !gpio_is_ready_dt(&led_b)) {
        LOG_ERR("Pilot RGB GPIO device is not ready");
        return -ENODEV;
    }
    if (gpio_pin_configure_dt(&led_r, GPIO_OUTPUT_INACTIVE) ||
        gpio_pin_configure_dt(&led_g, GPIO_OUTPUT_INACTIVE) ||
        gpio_pin_configure_dt(&led_b, GPIO_OUTPUT_INACTIVE)) {
        LOG_ERR("Pilot RGB GPIO initialization failed");
        return -EIO;
    }

    pwm_ready = device_is_ready(pwm_dev);
    return 0;
}
