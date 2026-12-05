# Bench Scenario Tooling Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Dodanie CLI do prowadzenia ręcznych scenariuszy button/motion/cooldown/PLT1 z osobnymi zrzutami RTT i jednoznacznym wynikiem PASS/FAIL.

**Architecture:** Skrypt-orchestrator wykorzystuje funkcje sprawdzania logów i zrzutu RTT jako osobne komendy subprocess; skrypty pomocnicze zachowują prosty standardowy interfejs CLI i zwracają kod niezerowy przy błędzie.

**Tech Stack:** Python, pytest/unittest, urllib, Windows WinRT BLE API, firmware Zephyr RTT logs.

**Spec:** Konkretny opis użytkownika z bieżącej rozmowy; zakres obejmuje wszystkie wymienione scenariusze i poprawki istniejących skryptów.

## Global Constraints

- Zachowaj działanie [tools/read_rtt_logs.py](/c:/Users/Admin/DEV/yanosik-pilot/tools/read_rtt_logs.py) jako narzędzia zrzutu RTT i zapis logu do `--log`.
- Zachowaj [tools/make_pilot_payload.py](/c:/Users/Admin/DEV/yanosik-pilot/tools/make_pilot_payload.py) jako generator 13-bajtowego payloadu PLT1.
- RTT 4 KiB i LOG 2 KiB są buforem cyklicznym, więc scenariusze muszą działać jako zrzuty przed/po akcji, a nie jako ciągły strumień.
- Regexy muszą odpowiadać komunikatom z aktualnego firmware [firmware/zephyr-template/src](/c:/Users/Admin/DEV/yanosik-pilot/firmware/zephyr-template/src).
- Wzorce i nazwy plików muszą być deterministyczne i nadają się do ponownego uruchomienia testów.

## Review Focus

- Błąd WinRT musi kończyć proces kodem 1, nie 0: testowany przez `main()` i mockowane wyjątki z `advertise_windows_winrt`.
- Podproces RTT może zwrócić tekst na stdout lub zapisać osobny plik: testowany przez `dump_rtt()` z prawdziwymi plikami tymczasowymi i mockowanym `subprocess.run`.
- Brak oczekiwanego wpisu i obecność `<err>` muszą dać FAIL: testowane przez `check_patterns()`.
- `Motion` i cooldown muszą rozróżniać zdarzenie od ponownego startu skanowania: testowane przez osobne wzorce required/forbidden.
- Ramka `PLT1` musi kończyć się niezerowo po błędzie nadawania i musi być możliwa do uruchomienia z dostępnymi flagami: testowane przez istniejący payload builder i subprocess `main`.

---

### Task 1: Testy i poprawka błędu WinRT

**Files:**
- Modify: `tools/make_pilot_payload.py`
- Modify: `tools/tests/test_read_rtt_logs.py` for RTT-related tests
- Create: `tools/tests/test_make_pilot_payload.py`

- [ ] **Step 1: Napisz test `test_make_pilot_payload_exits_nonzero_on_winrt_error`**

Mockuj `advertise_windows_winrt`, aby rzucił `RuntimeError("WinRT unavailable")`; uruchom `main()` z `--adv-win` i sprawdź, że podnosi `SystemExit(1)` oraz wypisuje błąd na stderr.

- [ ] **Step 2: Uruchom test i potwierdź czerwony wynik**

Run: `uv run pytest tools/tests/test_make_pilot_payload.py::test_make_pilot_payload_exits_nonzero_on_winrt_error -v`

Expected: FAIL because `main()` currently returns normally.

- [ ] **Step 3: Zmień `main()` w `tools/make_pilot_payload.py`**

Gdy `advertise_windows_winrt()` rzuci wyjątek, wypisz `Błąd rozgłosu WinRT: ...` na stderr i zakończ `raise SystemExit(1)`.

- [ ] **Step 4: Uruchom test i potwierdź zielony wynik**

Run: `uv run pytest tools/tests/test_make_pilot_payload.py::test_make_pilot_payload_exits_nonzero_on_winrt_error -v`

Expected: PASS.

### Task 2: Testy wspólnych funkcji orkiestratora

**Files:**
- Create: `tools/tests/test_run_bench_scenario.py`
- Create: `tools/run_bench_scenario.py`

- [ ] **Step 1: Napisz testy dla `check_patterns` i `dump_rtt`**

`check_patterns("Button '+' event=1\n", [required regex], forbidden) == True`; brak required daje False; forbidden `<err>` daje False. `dump_rtt("127.0.0.1", temp_path)` uruchamia `uv run tools/read_rtt_logs.py --host 127.0.0.1 --log temp_path --timeout 180`, zapisuje/odczytuje prawdziwy plik i zwraca jego tekst.

- [ ] **Step 2: Uruchom testy i potwierdź czerwony wynik**

Run: `uv run pytest tools/tests/test_run_bench_scenario.py -v`

Expected: FAIL because `tools/run_bench_scenario.py` does not exist.

- [ ] **Step 3: Zaimplementuj minimalny moduł**

Utwórz `tools/run_bench_scenario.py` z `dump_rtt(host, out_log, timeout=180)`, `countdown_and_act(prompt, prep_s, action_window_s)`, `check_patterns(log_text, required, forbidden)` oraz `main()`. `subprocess.run(..., check=True, capture_output=True, text=True)`.

- [ ] **Step 4: Uruchom testy i potwierdź zielony wynik**

Run: `uv run pytest tools/tests/test_run_bench_scenario.py -v`

Expected: PASS.

### Task 3: Scenariusze przycisku i ruchu

**Files:**
- Modify: `tools/run_bench_scenario.py`
- Modify: `tools/tests/test_run_bench_scenario.py`

- [ ] **Step 1: Dodaj testy regexów przycisku i ruchu**

Sprawdź, że `scenario_button("+", log_text)` akceptuje `Button '+' event=1` i odrzuca `"<err>"`/`"<wrn> ... failed"`. Sprawdź, że ruch akceptuje `LIS2DH INT1 source=0x20` i odrzuca `LIS2DH INT1 retry limit reached`.

- [ ] **Step 2: Uruchom testy i potwierdź czerwony wynik**

Run: `uv run pytest tools/tests/test_run_bench_scenario.py -v`

Expected: FAIL because scenario functions/pattern sets are missing.

- [ ] **Step 3: Dodaj scenariusze**

Zaimplementuj `scenario_button(host, log_dir, button)`, `scenario_motion(host, log_dir)` oraz osobne nazwy plików `button_<plus|minus>.log` i `motion.log`. Użyj 3 s przygotowania i 6 s okna akcji jako domyślnych wartości.

- [ ] **Step 4: Uruchom testy i potwierdź zielony wynik**

Run: `uv run pytest tools/tests/test_run_bench_scenario.py -v`

Expected: PASS.

### Task 4: Cooldown i scenariusz PLT1

**Files:**
- Modify: `tools/run_bench_scenario.py`
- Modify: `tools/tests/test_run_bench_scenario.py`

- [ ] **Step 1: Dodaj testy cooldown i nadawania**

Sprawdź wzorce:
- ruch 1: `LIS2DH INT1 source=` i no retry limit
- ruch 2: wymagane zdarzenie, ale forbidden `Passive status scan` start-related log.

Sprawdź, że `scenario_plt1_tx` buduje subprocess z `--prio`, `--rgb`, `--blinks`, `--freq`, `--ms`, `--adv-win`, `--duration`.

- [ ] **Step 2: Uruchom testy i potwierdź czerwony wynik**

Run: `uv run pytest tools/tests/test_run_bench_scenario.py -v`

Expected: FAIL because cooldown/PLT1 functions are missing.

- [ ] **Step 3: Zaimplementuj pozostałe scenariusze**

Dodaj `scenario_motion_cooldown(host, log_dir, cooldown_s)`, dwa zrzuty do `motion1.log` i `motion2.log`, oraz `scenario_plt1_tx(...)`. Dodaj choice CLI: `btn-plus`, `btn-minus`, `motion`, `motion-cooldown`, `plt1-adv`, plus opcje host/log-dir/duration/cooldown.

- [ ] **Step 4: Uruchom testy i potwierdź zielony wynik**

Run: `uv run pytest tools/tests/test_run_bench_scenario.py -v`

Expected: PASS.

### Task 5: RTT reference snapshots i walidacja logiki

**Files:**
- Modify: `tools/run_bench_scenario.py`
- Modify: `tools/tests/test_run_bench_scenario.py`

- [ ] **Step 1: Dodaj test zrzutu przed i po**

Funkcja `scenario_motion` pobiera dwa zrzuty: `before` i `after`; analizuje tylko nowe wiadomości po różnicy między snapshotami lub jasno raportuje, że ring buffer był nadpisany.

- [ ] **Step 2: Uruchom test i potwierdź czerwony wynik**

Run: `uv run pytest tools/tests/test_run_bench_scenario.py -v`

Expected: FAIL until before/after snapshot support is implemented.

- [ ] **Step 3: Zaimplementuj snapshot przed akcją i po akcji**

Zrzut startowy zapisuje `*_before.log`; zrzut końcowy `*_after.log`. Nie twórz nowego zrzutu tylko po akcji bez poprzednika dla each button/motion/cooldown. Testy mogą podmieniać `dump_rtt`, ale funkcje nie mogą usuwać ani nadpisywać wyników przed i po.

- [ ] **Step 4: Uruchom testy i potwierdź zielony wynik**

Run: `uv run pytest tools/tests/test_run_bench_scenario.py -v`

Expected: PASS.

### Task 6: Dokumentacja i końcowa weryfikacja

**Files:**
- Modify: `README.md`
- Modify: `TODO.md`
- Modify: `tools/read_rtt_logs.py` only if tests reveal needed robust behavior

- [ ] **Step 1: Dodaj sekcję CLI w README**

Udokumentuj komendy dla `btn-plus`, `btn-minus`, `motion`, `motion-cooldown`, `plt1-adv`, osobne pliki logów i zrzut jako snapshot cykliczny RTT.

- [ ] **Step 2: Uzupełnij TODO**

Usuń wykonane pozycje i dodaj tylko rzeczy wymagające fizycznego weryfikowania na płycie: button events, motion/cooldown, status LED/Buzzer/PLT1.

- [ ] **Step 3: Uruchom pełny zestaw testów**

Run: `uv run pytest`

Expected: PASS; zgłoś preexisting failures by name if present.

- [ ] **Step 4: Zbuduj firmware i ESP32**

Run: `uv run pio run --project-dir firmware/zephyr-template -e nrf52832dk_nrf52832`

Run: `uv run pio run --project-dir tools/ESP32_nRF52_SWD -e ESP32_nRF52_SWD`

Expected: both build successfully.
