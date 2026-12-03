# Zephyr Template Modularization Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Split `firmware/zephyr-template/src/main.c` into maintainable subsystem modules without changing firmware behavior.

**Architecture:** Extract shared types and four subsystem modules behind explicit headers, keep `main.c` as startup orchestration, and preserve all existing work queues and timing values.

**Tech Stack:** C, Zephyr, PlatformIO, Python unittest/pytest

**Spec:** `docs/superpowers/specs/2026-12-03-zephyr-template-modularization-design.md`

## Global Constraints

- Target `nrf52_dk` Zephyr firmware only.
- Preserve all existing pin aliases, timing constants, BTHome frames, status frame format, and LIS2DH register values.
- Keep `tools/ESP32_nRF52_SWD` unchanged.
- Build and test with repository-provided `uv` commands.

## Review Focus

- Invalid or missing DT devices must not cause null dereferences. Test source initialization guards and run the firmware build.
- Status priority and queue behavior must remain unchanged. Test queue constants and spinlock usage in `status_led.c`.
- Button ISR and FSM behavior must remain unchanged. Test shared-FSM symbols and debounce/double/long timings in `buttons.c`.
- BLE burst cancellation and status scanning must remain unchanged. Test burst restart cancellation and passive scan constants in `ble_bthome.c`.
- LIS2DH configuration and motion cooldown must remain unchanged. Test register values and cooldown constant in `motion.c`.

---

### Task 1: Add the modularization source tests

**Files:**
- Modify: `tools/tests/test_zephyr_template_project.py`

**Interfaces:**
- Consumes: existing project layout and current `main.c` behavior.
- Produces: failing assertions for missing module headers/source files and CMake registration.

- [ ] **Step 1: Add tests asserting the CMake build registers all five source files**

Update `test_cmake_has_generic_project_name_and_template_source` to assert:

```python
self.assertIn("../src/main.c", cmake)
self.assertIn("../src/pilot_events.h", cmake)
self.assertIn("../src/status_led.c", cmake)
self.assertIn("../src/buttons.c", cmake)
self.assertIn("../src/ble_bthome.c", cmake)
self.assertIn("../src/motion.c", cmake)
```

Register headers only if CMake needs the header in the IDE/build graph; if
not, assert them as project files without adding `pilot_events.h` to
`target_sources`.

- [ ] **Step 2: Add tests asserting module files exist and `main.c` is orchestration**

Assert that `src/pilot_events.h`, `src/status_led.c`, `src/status_led.h`,
`src/buttons.c`, `src/buttons.h`, `src/ble_bthome.c`, `src/ble_bthome.h`,
`src/motion.c`, and `src/motion.h` exist.

Assert `main.c` contains `buttons_init`, `status_led_init`, `ble_bthome_init`,
and `motion_init`, and does not contain `btn_debounce_handler`,
`led_step_handler`, `bthome_burst_handler`, or `init_lis2dh_interrupt`.

- [ ] **Step 3: Run the focused test and verify it fails before implementation**

Run: `uv run pytest tools/tests/test_zephyr_template_project.py`

Expected: FAIL because the module files or CMake registrations do not exist.

### Task 2: Extract shared types and status LED signaling

**Files:**
- Create: `firmware/zephyr-template/src/pilot_events.h`
- Create: `firmware/zephyr-template/src/status_led.h`
- Create: `firmware/zephyr-template/src/status_led.c`
- Modify: `firmware/zephyr-template/src/main.c`
- Test: `tools/tests/test_zephyr_template_project.py`

**Interfaces:**
- Consumes: DT alias `led_red`, `led_green`, `led_blue`, PWM alias `buzzer_pwm`,
  and the shared type definitions.
- Produces:
  - `int status_led_init(void)`
  - `void trigger_status(const struct status_cmd *cmd)`

- [ ] **Step 1: Add source tests for status LED module ownership**

Update tests to read `status_led.c` and assert `STATUS_QUEUE_SIZE`,
`STATUS_INPUT_QUEUE_SIZE`, `struct k_spinlock status_lock`, `status_enqueue`,
`status_dequeue`, `led_step_handler`, `play_beep`, and `trigger_status`.
Assert `main.c` no longer contains these symbols.
Also assert initialization guards return `-ENODEV`-style failures for unavailable
LED/PWM DT devices rather than dereferencing an unavailable device.

- [ ] **Step 2: Run the test and verify it fails**

Run: `uv run pytest tools/tests/test_zephyr_template_project.py`

Expected: FAIL because `status_led.c` is missing or `main.c` still owns the logic.

- [ ] **Step 3: Implement shared types and status LED module**

Move enums and `struct status_cmd` into `pilot_events.h`. Move status queue,
LED/PWM state, LED/PWM work handlers, initialization, and DT specs into
`status_led.c/.h`. Preserve `STATUS_QUEUE_SIZE=8`,
`STATUS_INPUT_QUEUE_SIZE=8`, `STATUS_ON_MS=70`, `STATUS_GAP_MS=90`,
spinlock protection, priority replacement, and PWM error logging.

- [ ] **Step 4: Run tests and verify status LED extraction passes**

Run: `uv run pytest tools/tests/test_zephyr_template_project.py`

Expected: PASS for module ownership and existing status behavior assertions.

### Task 3: Extract button FSM

**Files:**
- Create: `firmware/zephyr-template/src/buttons.h`
- Create: `firmware/zephyr-template/src/buttons.c`
- Modify: `firmware/zephyr-template/src/main.c`
- Test: `tools/tests/test_zephyr_template_project.py`

**Interfaces:**
- Consumes: DT aliases `sw0`, `sw1`, and `enum btn_event_type`.
- Produces:
  - `typedef void (*button_action_cb)(bool plus, enum btn_event_type event)`
  - `int buttons_init(button_action_cb action_cb)`

- [ ] **Step 1: Update tests for button module ownership**

Assert `buttons.c` contains `DEBOUNCE_MS=50`, `DOUBLE_CLICK_MS=280`,
`LONG_PRESS_MS=700`, shared `struct btn_fsm`, `btn_debounce_handler`,
`btn_double_handler`, `btn_long_handler`, and `GPIO_INT_EDGE_BOTH`.
Assert no `plus_debounce_handler` or `minus_debounce_handler` remains.

- [ ] **Step 2: Run tests and verify the new ownership expectations fail**

Run: `uv run pytest tools/tests/test_zephyr_template_project.py`

Expected: FAIL until `buttons.c/.h` exists and `main.c` stops owning callbacks.

- [ ] **Step 3: Implement button module**

Move the shared FSM and GPIO callbacks into `buttons.c/.h`. Store `action_cb`
inside the module and invoke it for single, double, and long events.
Preserve edge-both interrupts and no extra click after long press.

- [ ] **Step 4: Run tests and verify button extraction passes**

Run: `uv run pytest tools/tests/test_zephyr_template_project.py`

Expected: PASS.

### Task 4: Extract BTHome and status scanning

**Files:**
- Create: `firmware/zephyr-template/src/ble_bthome.h`
- Create: `firmware/zephyr-template/src/ble_bthome.c`
- Modify: `firmware/zephyr-template/src/main.c`
- Test: `tools/tests/test_zephyr_template_project.py`

**Interfaces:**
- Consumes: `status_led` via `trigger_status()` and shared button/status types.
- Produces:
  - `int ble_bthome_init(void)`
  - `void ble_bthome_burst_button_event(bool plus, enum btn_event_type event)`
  - `void ble_bthome_start_status_scan_from_motion(void)`

- [ ] **Step 1: Update tests for BLE module ownership**

Assert `ble_bthome.c` contains `BTHOME_BURST_COUNT=4`,
`BTHOME_BURST_MS=35`, `STATUS_SCAN_MS=200`, `STATUS_SCAN_INTERVAL`,
`BT_DATA_SVC_DATA16`, `BT_DATA_MANUFACTURER_DATA`, `bt_le_adv_start`,
`bt_le_adv_stop`, `bt_le_scan_start`, and the status input ring buffer.

Assert burst handler cancels or replaces the stop work and no
`pending_status_valid` variable exists.

- [ ] **Step 2: Run tests and verify the BLE ownership expectations fail**

Run: `uv run pytest tools/tests/test_zephyr_template_project.py`

Expected: FAIL until the BLE module exists.

- [ ] **Step 3: Implement BLE module**

Move advertisement packet arrays, burst workers, status frame parsing,
passive scan workers, and status input queue into `ble_bthome.c/.h`.
Preserve all frame bytes and input queue behavior.

- [ ] **Step 4: Run tests and verify BLE extraction passes**

Run: `uv run pytest tools/tests/test_zephyr_template_project.py`

Expected: PASS.

### Task 5: Extract LIS2DH motion handling

**Files:**
- Create: `firmware/zephyr-template/src/motion.h`
- Create: `firmware/zephyr-template/src/motion.c`
- Modify: `firmware/zephyr-template/src/main.c`
- Test: `tools/tests/test_zephyr_template_project.py`

**Interfaces:**
- Consumes: DT aliases `accel0` and `accel_int1`, `trigger_status()`,
  and `ble_bthome_start_status_scan_from_motion()`.
- Produces: `int motion_init(void)`

- [ ] **Step 1: Update tests for motion module ownership**

Assert `motion.c` contains `MOTION_SCAN_COOLDOWN_MS=60000LL`,
register values `0x21, 0x09`, `0x32, 0x18`, `0x33, 0x02`,
`init_lis2dh_interrupt`, `accel_int1_handler`, and `accel_int1_isr`.

- [ ] **Step 2: Run tests and verify motion ownership expectations fail**

Run: `uv run pytest tools/tests/test_zephyr_template_project.py`

Expected: FAIL until `motion.c/.h` exists.

- [ ] **Step 3: Implement motion module**

Move LIS2DH setup, INT1 callback, motion status indication, and motion scan
cooldown into `motion.c/.h`. Preserve 100 Hz/2 g/register settings and 60-second
cooldown.

- [ ] **Step 4: Run tests and verify motion extraction passes**

Run: `uv run pytest tools/tests/test_zephyr_template_project.py`

Expected: PASS.

### Task 6: Reduce `main.c` to startup orchestration

**Files:**
- Modify: `firmware/zephyr-template/src/main.c`
- Modify: `firmware/zephyr-template/zephyr/CMakeLists.txt`
- Test: `tools/tests/test_zephyr_template_project.py`

- [ ] **Step 1: Add startup orchestration tests**

Assert `main.c` contains `k_msleep(200)`, `bt_enable(NULL)`,
`k_sleep(K_FOREVER)`, and calls `status_led_init`, `buttons_init`,
`ble_bthome_init`, and `motion_init`.

- [ ] **Step 2: Wire CMake and main initialization**

Add `../src/status_led.c`, `../src/buttons.c`, `../src/ble_bthome.c`, and
`../src/motion.c` to `target_sources(app PRIVATE ...)`. In `main.c`, initialize
status LED handling, BLE, motion, and buttons in a stable order, preserve the
existing 200 ms startup delay, and log failures.

- [ ] **Step 3: Run focused tests**

Run: `uv run pytest tools/tests/test_zephyr_template_project.py`

Expected: PASS.

- [ ] **Step 4: Build firmware**

Run: `uv run pio run --project-dir firmware/zephyr-template -e nrf52_dk`

Expected: successful Zephyr build and generated
`firmware/zephyr-template/.pio/build/nrf52_dk/zephyr/zephyr.bin`.

### Task 7: Final review and documentation

**Files:**
- Modify: `README.md`
- Modify: `firmware/zephyr-template/docs/hardware.md` if module paths add useful
  contributor guidance

- [ ] **Step 1: Run the full repository Python suite**

Run: `uv run pytest`

Expected: PASS.

- [ ] **Step 2: Run final firmware build**

Run: `uv run pio run --project-dir firmware/zephyr-template -e nrf52_dk`

Expected: PASS.

- [ ] **Step 3: Update documentation if module layout is durable**

Document the source module layout and that hardware behavior remains as
described in `firmware/zephyr-template/docs/hardware.md`. Do not claim physical
verification without observation.

- [ ] **Step 4: Review the branch diff**

Check that only intended files changed, `main.c` is below the original line
count, module dependencies are explicit, and no behavior constants changed.
