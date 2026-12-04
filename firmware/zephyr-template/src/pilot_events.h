#ifndef PILOT_EVENTS_H
#define PILOT_EVENTS_H

#include <stdint.h>

enum btn_event_type {
    BTN_EVT_SINGLE = 1,
    BTN_EVT_DOUBLE = 2,
    BTN_EVT_LONG = 3,
};

enum motion_event_type {
    MOTION_EVT_MOVE = 1,
};

enum alert_prio {
    PRIO_LOW = 0,
    PRIO_NORMAL = 1,
    PRIO_HIGH = 2,
};

struct status_cmd {
    uint8_t prio;
    uint8_t rgb_mask;
    uint8_t blinks;
    uint16_t beep_freq_hz;
    uint16_t beep_ms;
};

#endif
