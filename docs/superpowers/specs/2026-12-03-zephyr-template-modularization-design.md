# Zephyr Template Modularization Design

## Intent

Split `firmware/zephyr-template/src/main.c` into focused modules while preserving
the pilot's existing button behavior, BTHome advertising, status scanning,
status LED/PWM signaling, and LIS2DH motion handling.

## Goals

- Keep `main.c` limited to device startup and subsystem initialization.
- Give each subsystem a small public header and implementation file.
- Preserve existing public behavior and timing constants.
- Make each module independently testable by Python source checks and a real
  PlatformIO/Zephyr build.

## Non-goals

- Change the BTHome packet format or status frame format.
- Change button timing, status priority behavior, scan intervals, or LIS2DH
  register configuration.
- Add new hardware features or dependencies.

## Approaches

1. Keep the monolith and add comments: lowest risk but does not solve the
   maintainability problem.
2. Move code into modules with shared global state: faster initially but hides
   dependencies and keeps subsystems coupled.
3. Extract modules behind explicit interfaces and callbacks: selected approach.
   It requires more header and initialization work but gives clear ownership.

## Module boundaries

### `pilot_events.h`

Defines `enum btn_event_type`, `enum alert_prio`, and `struct status_cmd`.
These types are shared across buttons, status signaling, BLE, and motion.

### `status_led.c/.h`

Owns LED/RGB and buzzer PWM state, status queues, priority replacement, and
LED/PWM work handlers. Public API:

- `int status_led_init(void)`
- `void trigger_status(const struct status_cmd *cmd)`

### `buttons.c/.h`

Owns the shared button FSM, GPIO callbacks, debounce/double/long work handlers,
and button DT specs. Public API:

- `int buttons_init(void)`

Buttons receive a callback supplied during initialization:

- `typedef void (*button_action_cb)(bool plus, enum btn_event_type event)`
- `int buttons_init(button_action_cb action_cb)`

The callback is responsible for status feedback and BTHome transmission.

### `ble_bthome.c/.h`

Owns button-advertisement bursts and passive status scan work. Public API:

- `int ble_bthome_init(void)`
- `void ble_bthome_burst_button_event(bool plus, enum btn_event_type event)`
- `void ble_bthome_start_status_scan_from_motion(void)`

Status frames call `trigger_status()` for existing status LED/PWM behavior.

### `motion.c/.h`

Owns LIS2DH readiness, register setup, INT1 callback state, motion indication,
and motion-triggered status scanning. Public API:

- `int motion_init(void)`

Motion initialization receives no callback: it calls `trigger_status()` and
requests a status scan through `ble_bthome_start_status_scan_from_motion()`.

### `main.c`

Retains startup logging, DT availability checks, subsystem initialization,
Bluetooth enablement, and `k_sleep(K_FOREVER)`. It does not contain subsystem
state machines or Zephyr work handlers.

Each subsystem module performs readiness checks for its own DT aliases and
devices in its `*_init()` function. `main.c` logs the returned failure and
continues initializing independent subsystems; it does not become a global
preflight owner.

## Build integration

`zephyr/CMakeLists.txt` explicitly adds all `.c` files to `target_sources(app
PRIVATE ...)`.

## Validation

- Update the existing Python project tests to verify module boundaries and
  CMake source registration.
- Add source checks for public interfaces and preserved constants/behavior.
- Run `uv run pytest tools/tests/test_zephyr_template_project.py`.
- Build with `uv run pio run --project-dir firmware/zephyr-template -e nrf52_dk`.
- Do not claim hardware verification unless the board behavior is observed.
