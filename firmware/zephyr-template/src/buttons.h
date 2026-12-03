#ifndef BUTTONS_H
#define BUTTONS_H

#include "pilot_events.h"

typedef void (*button_action_cb)(bool plus, enum btn_event_type event);

int buttons_init(button_action_cb action_cb);

#endif
