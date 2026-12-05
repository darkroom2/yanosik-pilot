import argparse
import difflib
import re
import subprocess
import sys
import time
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

try:
    from listen_pilot_ble import PilotBleListener
except ImportError:
    PilotBleListener = None


def dump_rtt(host: str, out_log: Path, timeout: int = 180) -> str:
    command = [
        "uv",
        "run",
        "tools/read_rtt_logs.py",
        "--host",
        host,
        "--log",
        str(out_log),
        "--timeout",
        str(timeout),
    ]
    result = subprocess.run(command, capture_output=True, text=True, check=True)
    if out_log.exists():
        return out_log.read_text(encoding="utf-8", errors="replace")
    return result.stdout


def countdown_and_act(prompt: str, prep_s: int, action_window_s: int) -> None:
    print(f"\n=== {prompt} ===")
    for remaining in range(prep_s, 0, -1):
        print(
            f"Przygotuj się... start okna akcji za {remaining} s",
            end="\r",
            flush=True,
        )
        time.sleep(1)
    print("\n>>> WYKONAJ AKCJĘ TERAZ <<<")
    for remaining in range(action_window_s, 0, -1):
        print(f"Okno akcji otwarte: {remaining} s...", end="\r", flush=True)
        time.sleep(1)
    print("\nCzas okna minął. Pobieram logi RTT...")


def check_patterns(
    log_text: str,
    required: list[str],
    forbidden: list[str],
) -> bool:
    ok = True
    for pattern in required:
        if not re.search(pattern, log_text, flags=re.MULTILINE):
            print(f"[BRAK] Nie znaleziono oczekiwanego wpisu: /{pattern}/")
            ok = False
        else:
            print(f"[OK]   Znaleziono: /{pattern}/")
    for pattern in forbidden:
        if re.search(pattern, log_text, flags=re.MULTILINE):
            print(f"[BŁĄD] Wykryto niepożądany wpis: /{pattern}/")
            ok = False
    return ok


def snapshot_delta(before: str, after: str) -> str:
    before_lines = before.splitlines()
    after_lines = after.splitlines()
    matcher = difflib.SequenceMatcher(
        a=before_lines,
        b=after_lines,
        autojunk=False,
    )
    changed = []
    for tag, _i1, _i2, j1, j2 in matcher.get_opcodes():
        if tag in ("insert", "replace"):
            changed.extend(after_lines[j1:j2])
    return "\n".join(changed)


def create_ble_listener(address: str | None = None, name: str | None = None):
    if PilotBleListener is None:
        raise RuntimeError("Brak modułu listen_pilot_ble lub pakietu bleak")
    return PilotBleListener(address=address, name=name)


def check_ble_event(
    listener,
    event_type: str,
    packet_id: int | None = None,
) -> bool:
    frames = [
        frame
        for frame in listener.frames()
        if frame.event_type == event_type
        and (packet_id is None or frame.packet_id == packet_id)
    ]
    if not frames:
        print(f"[BŁĄD] Nie odebrano ramki BLE dla typu: {event_type}")
        return False
    print(
        f"[OK]   Odebrano {len(frames)} ramek BLE {event_type}; "
        f"ostatni RSSI={frames[-1].rssi}"
    )
    return True


def packet_ids_for_event(listener, event_type: str) -> list[int]:
    return sorted({
        frame.packet_id
        for frame in listener.frames()
        if frame.event_type == event_type and frame.packet_id is not None
    })


def scenario_button(
    host: str,
    log_dir: Path,
    button: str,
    address: str | None = None,
    ble_name: str | None = None,
) -> bool:
    suffix = "plus" if button == "+" else "minus"
    before_path = log_dir / f"button_{suffix}_before.log"
    after_path = log_dir / f"button_{suffix}_after.log"
    before_text = dump_rtt(host, before_path)
    listener = create_ble_listener(address=address, name=ble_name)
    listener.start()
    try:
        countdown_and_act(f"Test przycisku '{button}'", prep_s=3, action_window_s=6)
        ble_frames = listener.stop()
    except BaseException:
        listener.stop()
        raise
    print(f"BLE: odebrano {len(ble_frames)} pasujących ramek reklamowych.")
    after_text = dump_rtt(host, after_path)
    text = snapshot_delta(before_text, after_text)
    rtt_ok = check_patterns(
        text,
        required=[rf"Button '{re.escape(button)}' event="],
        forbidden=[r"<err>", r"<wrn>.*failed"],
    )
    ble_type = "button_plus" if button == "+" else "button_minus"
    ble_ok = check_ble_event(listener, ble_type)
    return rtt_ok and ble_ok


def scenario_motion(
    host: str,
    log_dir: Path,
    address: str | None = None,
    ble_name: str | None = None,
) -> bool:
    before_path = log_dir / "motion_before.log"
    after_path = log_dir / "motion_after.log"
    before_text = dump_rtt(host, before_path)
    listener = create_ble_listener(address=address, name=ble_name)
    listener.start()
    try:
        countdown_and_act(
            "Test ruchu (LIS2DH INT1)",
            prep_s=3,
            action_window_s=6,
        )
        ble_frames = listener.stop()
    except BaseException:
        listener.stop()
        raise
    print(f"BLE: odebrano {len(ble_frames)} pasujących ramek reklamowych.")
    after_text = dump_rtt(host, after_path)
    text = snapshot_delta(before_text, after_text)
    rtt_ok = check_patterns(
        text,
        forbidden=[
            r"LIS2DH INT1 retry limit reached",
            r"<err>",
            r"<wrn>.*failed",
        ],
        required=[],
    )
    ble_ok = check_ble_event(listener, "motion")
    return rtt_ok and ble_ok


def scenario_motion_cooldown(
    host: str,
    log_dir: Path,
    cooldown_s: float,
    address: str | None = None,
    ble_name: str | None = None,
) -> bool:
    motion1_before = log_dir / "motion1_before.log"
    motion1_after = log_dir / "motion1_after.log"
    motion1_before_text = dump_rtt(host, motion1_before)
    listener1 = create_ble_listener(address=address, name=ble_name)
    listener1.start()
    try:
        countdown_and_act("Ruch #1 (uruchom skanowanie)", 3, 6)
    finally:
        listener1.stop()
    motion1_after_text = dump_rtt(host, motion1_after)
    motion1 = snapshot_delta(motion1_before_text, motion1_after_text)
    first_ok = check_patterns(
        motion1,
        forbidden=[r"LIS2DH INT1 retry limit reached", r"<err>"],
        required=[],
    )
    first_ok = first_ok and check_ble_event(listener1, "motion")
    ids1 = packet_ids_for_event(listener1, "motion")

    print(f"\nCooldown ruchu: {cooldown_s:.0f} s")
    for remaining in range(int(cooldown_s), 0, -1):
        print(f"Pozostało {remaining} s...", end="\r", flush=True)
        time.sleep(1)

    motion2_before = log_dir / "motion2_before.log"
    motion2_after = log_dir / "motion2_after.log"
    motion2_before_text = dump_rtt(host, motion2_before)
    listener2 = create_ble_listener(address=address, name=ble_name)
    listener2.start()
    try:
        countdown_and_act("Ruch #2 (w cooldownie)", 3, 6)
    finally:
        listener2.stop()
    motion2_after_text = dump_rtt(host, motion2_after)
    motion2 = snapshot_delta(motion2_before_text, motion2_after_text)
    second_ok = check_patterns(
        motion2,
        forbidden=[
            r"LIS2DH INT1 retry limit reached",
            r"<err>",
        ],
        required=[],
    )
    second_ok = second_ok and check_ble_event(listener2, "motion")
    ids2 = packet_ids_for_event(listener2, "motion")
    if ids1 and ids2:
        packet_ok = ids1 != ids2
        print(
            "[OK] packet_id zwiększony między ruchami"
            if packet_ok
            else "[BŁĄD] packet_id nie zmienił się między ruchami"
        )
    else:
        packet_ok = False
        print("[BŁĄD] Nie udało się odczytać packet_id obu ruchów.")
    return first_ok and second_ok and packet_ok


def scenario_plt1_tx(
    duration: float,
    prio: int,
    rgb: int,
    blinks: int,
    freq: int,
    ms: int,
) -> None:
    command = [
        "uv",
        "run",
        "tools/make_pilot_payload.py",
        "--prio",
        str(prio),
        "--rgb",
        str(rgb),
        "--blinks",
        str(blinks),
        "--freq",
        str(freq),
        "--ms",
        str(ms),
        "--adv-win",
        "--duration",
        str(duration),
    ]
    subprocess.run(command, check=True)


def scenario_plt1_adv(
    host: str,
    log_dir: Path,
    duration: float,
    address: str | None = None,
    ble_name: str | None = None,
    skip_confirm: bool = False,
) -> bool:
    before_path = log_dir / "plt1_before.log"
    after_path = log_dir / "plt1_after.log"
    before_text = dump_rtt(host, before_path)
    listener = create_ble_listener(address=address, name=ble_name)
    listener.start()

    tx_command = [
        "uv",
        "run",
        "tools/make_pilot_payload.py",
        "--prio",
        "1",
        "--rgb",
        "2",
        "--blinks",
        "2",
        "--freq",
        "880",
        "--ms",
        "60",
        "--adv-win",
        "--duration",
        str(duration),
    ]
    tx_process = subprocess.Popen(tx_command)
    try:
        countdown_and_act(
            "PLT1: równocześnie trwa rozgłos; wywołaj ruch/reset przed oknem",
            prep_s=2,
            action_window_s=max(6, int(duration)),
        )
        tx_process.wait(timeout=duration + 15)
    except BaseException:
        if tx_process.poll() is None:
            tx_process.terminate()
        tx_process.wait(timeout=5)
        raise
    finally:
        ble_frames = listener.stop()
    print(f"BLE: odebrano {len(ble_frames)} pasujących ramek reklamowych.")
    after_text = dump_rtt(host, after_path)
    text = snapshot_delta(before_text, after_text)
    rtt_ok = check_patterns(
        text,
        required=[r"Accepted Home Assistant status frame"],
        forbidden=[
            r"Rejected invalid Home Assistant status frame",
            r"Status input queue full",
            r"<err>",
        ],
    )
    ble_ok = check_ble_event(listener, "plt1_status")
    visual_ok = skip_confirm or input(
        "Potwierdź 2 zielone błyski i ton 880 Hz [t/N]: "
    ).strip().lower() in ("t", "tak", "y", "yes")
    if not visual_ok:
        print("[BŁĄD] Brak potwierdzenia wizualnego/akustycznego.")
    return rtt_ok and ble_ok and visual_ok


def main() -> None:
    parser = argparse.ArgumentParser(
        description="Uruchamianie pojedynczych scenariuszy testowych z RTT"
    )
    parser.add_argument("--host", default="192.168.34.14")
    parser.add_argument("--log-dir", default="bench_logs")
    parser.add_argument(
        "scenario",
        choices=["btn-plus", "btn-minus", "motion", "motion-cooldown", "plt1-adv"],
    )
    parser.add_argument("--duration", type=float, default=5.0)
    parser.add_argument("--cooldown", type=float, default=30.0)
    parser.add_argument("--address", help="Filtr adresu MAC pilota")
    parser.add_argument("--ble-name", default=None, help="Filtr nazwy pilota")
    parser.add_argument(
        "--skip-confirm",
        action="store_true",
        help="Pomiń ręczne potwierdzenie LED i buzzera dla scenariusza PLT1",
    )
    args = parser.parse_args()

    log_dir = Path(args.log_dir)
    log_dir.mkdir(parents=True, exist_ok=True)

    if args.scenario == "btn-plus":
        passed = scenario_button(
            args.host, log_dir, "+",
            address=args.address, ble_name=args.ble_name,
        )
    elif args.scenario == "btn-minus":
        passed = scenario_button(
            args.host, log_dir, "-",
            address=args.address, ble_name=args.ble_name,
        )
    elif args.scenario == "motion":
        passed = scenario_motion(
            args.host, log_dir,
            address=args.address, ble_name=args.ble_name,
        )
    elif args.scenario == "motion-cooldown":
        passed = scenario_motion_cooldown(
            args.host,
            log_dir,
            cooldown_s=args.cooldown,
            address=args.address,
            ble_name=args.ble_name,
        )
    elif args.scenario == "plt1-adv":
        print("\n=== Nadawanie ramki PLT1 (podczas aktywnego/nadchodzącego okna skanowania) ===")
        passed = scenario_plt1_adv(
            args.host,
            log_dir,
            duration=args.duration,
            address=args.address,
            ble_name=args.ble_name,
            skip_confirm=args.skip_confirm,
        )
    else:
        passed = False
        print(f"[BŁĄD] Scenariusz '{args.scenario}' nie został jeszcze obsłużony.")
    sys.exit(0 if passed else 1)


if __name__ == "__main__":
    main()
