# Zephyr Template Button and Sensor Interaction Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add working button, differential buzzer, and LIS2DH interaction to `firmware/zephyr-template`.

**Architecture:** Keep hardware initialization in `src/main.c`, using GPIO callbacks plus delayable work for debouncing and short LED/PWM pulses. Preserve the existing 5-second idle loop and startup diagnostics, and add focused source-level pytest guards for the new behavior.

**Tech Stack:** C, Zephyr kernel/drivers, PlatformIO Nordic nRF52 target, pytest/unittest.

**Spec:** The approved design in this conversation and the implementation requirements supplied by the user for `firmware/zephyr-template`.

## Global Constraints

- Zephyr GPIO configuration must include `btn->dt_flags` where button input configuration is changed.
- The debounce delay is 50 ms.
- The buzzer beep duration is 80 ms and PWM pulse is stopped after that duration.
- The tone frequency list is fixed to `440, 587, 659, 784, 880, 1046, 1318, 1568 Hz`, with 659 Hz as the default.
- `+` increases tone index and reads/logs LIS2DH X/Y/Z.
- `-` decreases tone index and plays confirmation tone.
- Keep RTT logging, disable UART console, and do not enable `CONFIG_PM_DEVICE_RUNTIME=y` in this change.

## Review Focus

- Both button directions at frequency boundaries must remain in the table; test by asserting the table and index-clamping code in the source.
- A GPIO callback may fire twice or repeatedly; test by requiring delayable-work rescheduling and a 50 ms debounce.
- An active or just-released button must not be accepted; test by requiring `gpio_pin_get_dt(...) <= 0` guard in each work handler.
- PWM or LIS2DH becoming unavailable must not prevent startup or crash; test by requiring `device_is_ready` guards and PWM pulse-zero stop path.
- Button actions must remain non-blocking; test by asserting delayable work and non-blocking LED/PWM stop handlers instead of long blocking sleeps.

---

### Task 1: Add regression tests for interactive behavior

**Files:**
- Modify: `tools/tests/test_zephyr_template_project.py`

**Interfaces:**
- Produces: source-level pytest assertions that fail until `src/main.c` contains the required button, PWM, debounce, and documentation behavior.

- [ ] **Step 1: Add tests for button callbacks, debounce work, and index bounds**

Add assertions for `gpio_pin_interrupt_configure_dt`, `K_MSEC(DEBOUNCE_MS)`, both `GPIO_INT_EDGE_TO_ACTIVE` callbacks, and checks that `tone_idx + 1U < ARRAY_SIZE(tone_freqs_hz)` and `tone_idx > 0U`.

- [ ] **Step 2: Add tests for PWM and RGB pulse helpers**

Add assertions for `pwm_set`, `PWM_POLARITY_NORMAL`, `BEEP_DURATION_MS`, `pulse = 0` represented by two zero arguments to `pwm_set`, and separate LED/PWM stop work handlers.

- [ ] **Step 3: Add tests for repeat accel reads and documented behavior**

Require `log_accel_sample(accel_dev)` in the `+` work handler and verify `README.md` documents `+`, `-`, buzzer, 50 ms debounce, and 80 ms tone.

- [ ] **Step 4: Run the focused test to verify it fails**

Run: `uv run pytest tools/tests/test_zephyr_template_project.py`

Expected: FAIL on at least one newly added interactive-behavior assertion.

### Task 2: Implement button, PWM, and LED interaction

**Files:**
- Modify: `firmware/zephyr-template/src/main.c`

**Interfaces:**
- Consumes: `led_red`, `led_green`, `led_blue`, `sw0`, `sw1`, `accel0`, `buzzer_pwm`, and `zephyr_user.accel_cs_gpios`.
- Produces: `play_tone_ms`, `log_accel_sample`, `pulse_rgb_nonblocking`, `init_buttons`, delayable button/LED/PWM work handlers.

- [ ] **Step 1: Add constants and delayable-work state**

Define `DEBOUNCE_MS = 50`, `BEEP_DURATION_MS = 80`, `PWM_CHANNEL = 0`, and `ACCEL_POLL_INTERVAL = K_SECONDS(5)`. Initialize the 659 Hz index and states for PWM and accelerometer readiness.

- [ ] **Step 2: Add RGB, beep-stop, and LED-stop helpers**

Implement `set_rgb`, `pulse_rgb_nonblocking`, `led_pulse_stop_handler`, `beep_stop_handler`, and `play_tone_ms`. `play_tone_ms` must compute period/pulse from the requested frequency, call `pwm_set` with 50% duty, and schedule the stop work; the stop work must call `pwm_set(..., 0U, 0U, ...)`.

- [ ] **Step 3: Implement debounce and button work handlers**

Configure buttons with `GPIO_INPUT | btn_plus.dt_flags` and `GPIO_INPUT | btn_minus.dt_flags`. Initialize callbacks and delayable work. On active-pin validation, `+` increments with upper-bound protection and reads acceleration; `-` decrements with lower-bound protection and plays the selected tone.

- [ ] **Step 4: Initialize callbacks and peripherals**

Add callbacks for both pins with `GPIO_INT_EDGE_TO_ACTIVE`, initialize delayable work before use, configure LEDs, initialize PWM readiness and accelerometer readiness, retain startup green/red diagnostics, and play an optional 60 ms startup tone.

- [ ] **Step 5: Run the focused tests**

Run: `uv run pytest tools/tests/test_zephyr_template_project.py`

Expected: PASS.

### Task 3: Build and review the firmware

**Files:**
- Modify: `firmware/zephyr-template/README.md` or `README.md` if project documentation is rooted there
- Build: `firmware/zephyr-template/`

**Interfaces:**
- Produces: confirmed build artifact and documented runtime behavior.

- [ ] **Step 1: Update project documentation**

Document `+` behavior, `-` behavior, 50 ms debounce, 659 Hz default, PWM 80 ms pulses, RGB feedback, and acceleration refresh behavior in the `firmware/zephyr-template` project section.

- [ ] **Step 2: Run Python tests**

Run: `uv run pytest tools/tests/test_zephyr_template_project.py`

Expected: PASS.

- [ ] **Step 3: Build the Nordic nRF52 Zephyr firmware**

Run: `uv run pio run --project-dir firmware/zephyr-template -e nrf52_dk`

Expected: successful build and `.pio/build/nrf52_dk/zephyr/zephyr.bin`.

- [ ] **Step 4: Review remaining diff**

Check that only intended project source, tests, and documentation changed. Do not enable runtime PM or alter P0.08/SA0 handling.
