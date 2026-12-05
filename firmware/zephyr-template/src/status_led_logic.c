#include "status_led_logic.h"

bool status_command_preempts_active(bool active_status_present,
                                    uint8_t command_priority,
                                    uint8_t active_priority)
{
    return active_status_present && command_priority > active_priority;
}

enum status_pwm_action status_pwm_action_for(bool pwm_active,
                                             bool cancel_active,
                                             uint16_t frequency_hz,
                                             uint16_t duration_ms)
{
    if (cancel_active) {
        return pwm_active ? STATUS_PWM_STOP : STATUS_PWM_NO_ACTION;
    }
    if (frequency_hz == 0U || duration_ms == 0U) {
        return STATUS_PWM_NO_ACTION;
    }
    return STATUS_PWM_START;
}
