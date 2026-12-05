#ifndef STATUS_LED_LOGIC_H
#define STATUS_LED_LOGIC_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum status_pwm_action {
    STATUS_PWM_NO_ACTION,
    STATUS_PWM_START,
    STATUS_PWM_STOP,
};

bool status_command_preempts_active(bool active_status_present,
                                    uint8_t command_priority,
                                    uint8_t active_priority);
enum status_pwm_action status_pwm_action_for(bool pwm_active,
                                             bool cancel_active,
                                             uint16_t frequency_hz,
                                             uint16_t duration_ms);

#ifdef __cplusplus
}
#endif

#endif
