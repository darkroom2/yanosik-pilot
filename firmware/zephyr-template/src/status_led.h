#ifndef STATUS_LED_H
#define STATUS_LED_H

#include "pilot_events.h"

int status_led_init(void);
void trigger_status(const struct status_cmd *cmd);

#endif
