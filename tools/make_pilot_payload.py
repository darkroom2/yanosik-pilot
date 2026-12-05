import argparse
import sys
import threading
import time


def build_payload(prio: int, rgb_mask: int, blinks: int, freq_hz: int, beep_ms: int) -> bytes:
    if not (0 <= prio <= 2):
        raise ValueError("prio musi być w zakresie 0..2 (0=LOW, 1=NORMAL, 2=HIGH)")
    if not (0 <= rgb_mask <= 7):
        raise ValueError("rgb_mask musi być w zakresie 0..7 (bit0=R, bit1=G, bit2=B)")
    if not (1 <= blinks <= 8):
        raise ValueError("blinks musi być w zakresie 1..8")
    if not (0 <= freq_hz <= 5000):
        raise ValueError("freq_hz musi być w zakresie 0..5000")
    if not (0 <= beep_ms <= 500):
        raise ValueError("beep_ms musi być w zakresie 0..500")

    header = b"\xff\xffPLT1"
    body = bytes([
        prio,
        rgb_mask,
        blinks,
        freq_hz & 0xFF,
        (freq_hz >> 8) & 0xFF,
        beep_ms & 0xFF,
        (beep_ms >> 8) & 0xFF,
    ])
    payload = header + body
    assert len(payload) == 13
    return payload


def advertise_windows_winrt(payload: bytes, duration_s: float) -> None:
    if not sys.platform.startswith("win"):
        raise RuntimeError("Opcja --adv-win jest przeznaczona dla Windowsa.")

    try:
        from winrt.windows.devices.bluetooth.advertisement import (
            BluetoothLEAdvertisement,
            BluetoothLEAdvertisementPublisher,
            BluetoothLEAdvertisementPublisherStatus,
            BluetoothLEManufacturerData,
        )
        from winrt.windows.storage.streams import DataWriter
    except ImportError as exc:
        raise RuntimeError(
            "Brak pakietów WinRT. Zainstaluj:\n"
            "  pip install winrt-Windows.Devices.Bluetooth.Advertisement winrt-Windows.Storage.Streams"
        ) from exc

    company_id = int.from_bytes(payload[0:2], byteorder="little")
    mfg_body = payload[2:]

    writer = DataWriter()
    writer.write_bytes(mfg_body)
    ibuffer = writer.detach_buffer()

    mfg_data = BluetoothLEManufacturerData()
    mfg_data.company_id = company_id
    mfg_data.data = ibuffer

    adv = BluetoothLEAdvertisement()
    adv.manufacturer_data.append(mfg_data)

    publisher = BluetoothLEAdvertisementPublisher(adv)
    publisher_error = [None]
    stopped_event = threading.Event()

    def on_status_changed(sender, args) -> None:
        if args.status == BluetoothLEAdvertisementPublisherStatus.STOPPED and args.error != 0:
            publisher_error[0] = args.error
            print(
                f"Publisher zatrzymany z błędem WinRT: {args.error}",
                file=sys.stderr,
            )
        if args.status == BluetoothLEAdvertisementPublisherStatus.STOPPED:
            stopped_event.set()

    publisher.add_status_changed(on_status_changed)

    print(f"Start rozgłosu BLE na Windowsie (company_id=0x{company_id:04X}) przez {duration_s:.1f} s...")
    publisher.start()
    try:
        time.sleep(duration_s)
    finally:
        publisher.stop()
        print("Zatrzymano rozgłos BLE.")
    stopped_event.wait(timeout=5.0)
    if publisher_error[0] is not None:
        raise RuntimeError(
            f"Publisher zatrzymany z błędem WinRT: {publisher_error[0]}"
        )


def main() -> None:
    parser = argparse.ArgumentParser(
        description="Generator 13-bajtowego payloadu Manufacturer Data dla pilota nRF52832 (PLT1) z rozgłosem na Windows (WinRT)."
    )
    parser.add_argument("--prio", type=int, default=1, help="Priorytet: 0=LOW, 1=NORMAL, 2=HIGH (domyślnie: 1)")
    parser.add_argument("--rgb", type=lambda x: int(x, 0), default=4, help="Maska RGB 0..7 (np. 1=R, 2=G, 4=B, 3=R+G) (domyślnie: 4)")
    parser.add_argument("--blinks", type=int, default=2, help="Liczba mignięć 1..8 (domyślnie: 2)")
    parser.add_argument("--freq", type=int, default=880, help="Częstotliwość tonu w Hz 0..5000 (domyślnie: 880)")
    parser.add_argument("--ms", type=int, default=60, help="Czas trwania dźwięku w ms 0..500 (domyślnie: 60)")
    parser.add_argument("--adv-win", action="store_true", help="Nadawaj ramkę przez Windows BLE Advertisement (WinRT)")
    parser.add_argument("--duration", type=float, default=1.5, help="Czas trwania rozgłosu w sekundach (domyślnie: 1.5)")

    args = parser.parse_args()
    payload = build_payload(args.prio, args.rgb, args.blinks, args.freq, args.ms)

    hex_spaced = " ".join(f"{b:02X}" for b in payload)
    hex_compact = payload.hex().upper()
    payload_without_company_id = " ".join(f"{b:02X}" for b in payload[2:])

    print(f"Pełny payload (13B): {hex_spaced}")
    print(f"Bez spacji:           {hex_compact}")
    print(f"Po Company ID 0xFFFF: {payload_without_company_id}")

    if args.adv_win:
        try:
            advertise_windows_winrt(payload, args.duration)
        except Exception as exc:
            print(f"Błąd rozgłosu WinRT: {exc}", file=sys.stderr)
            raise SystemExit(1)


if __name__ == "__main__":
    main()