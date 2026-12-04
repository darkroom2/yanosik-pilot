#ifndef BLE_BTHOME_H
#define BLE_BTHOME_H

#include <stdbool.h>
#include <stdint.h>

#include "pilot_events.h"

int ble_bthome_init(void);
void ble_bthome_burst_button_event(bool plus, enum btn_event_type event);
void ble_bthome_burst_motion_event(enum motion_event_type event);
void ble_bthome_start_status_scan_from_motion(void);

#endif
