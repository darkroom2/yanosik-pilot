import argparse
import asyncio
import threading
import time
from collections import defaultdict
from dataclasses import dataclass
from typing import Iterable

try:
    from bleak import BleakScanner
except ImportError as exc:
    BleakScanner = None
    _BLEAK_IMPORT_ERROR = exc
else:
    _BLEAK_IMPORT_ERROR = None


BTHOME_UUID = "0000fcd2-0000-1000-8000-00805f9b34fb"
COMPANY_ID = 0xFFFF


@dataclass(frozen=True)
class PilotBleFrame:
    timestamp: float
    address: str
    name: str
    rssi: int
    event_type: str
    event_code: int
    packet_id: int | None
    source: str


@dataclass(frozen=True)
class PilotBleBurst:
    event_type: str
    packet_id: int | None
    packet_count: int
    first_seen: float
    last_seen: float


def _normalize_uuid(value) -> str:
    return str(value).lower()


def decode_advertisement(
    address: str,
    name: str,
    rssi: int,
    service_data: dict,
    manufacturer_data: dict,
    timestamp: float,
) -> list[PilotBleFrame]:
    frames: list[PilotBleFrame] = []

    for raw_uuid, raw_data in (service_data or {}).items():
        if _normalize_uuid(raw_uuid) != BTHOME_UUID:
            continue
        data = bytes(raw_data)
        if len(data) < 2:
            continue

        index = 1 if data[0] == 0x40 else 0
        packet_id = None
        button_events: dict[str, int] = {}
        button_object_count = 0
        motion_event = None
        i = index
        while i < len(data):
            object_id = data[i]
            i += 1
            if i >= len(data):
                break
            value = data[i]
            i += 1
            if object_id == 0x00:
                packet_id = value
            elif object_id == 0x21:
                motion_event = value
            elif object_id == 0x3A:
                button_object_count += 1
                if button_object_count == 1:
                    button_events["plus"] = value
                elif button_object_count == 2:
                    button_events["minus"] = value

        if motion_event == 0x01:
            frames.append(PilotBleFrame(
                timestamp, address, name, rssi,
                "motion", motion_event, packet_id, "bthome",
            ))

        plus_code = button_events.get("plus")
        if plus_code in (0x01, 0x02, 0x04):
            frames.append(PilotBleFrame(
                timestamp, address, name, rssi,
                "button_plus", plus_code, packet_id, "bthome",
            ))
        minus_code = button_events.get("minus")
        if minus_code in (0x01, 0x02, 0x04):
            frames.append(PilotBleFrame(
                timestamp, address, name, rssi,
                "button_minus", minus_code, packet_id, "bthome",
            ))

    for company_id, raw_data in (manufacturer_data or {}).items():
        if int(company_id) != COMPANY_ID:
            continue
        data = bytes(raw_data)
        if len(data) < 4 or data[:4] != b"PLT1":
            continue
        if len(data) >= 11:
            frames.append(PilotBleFrame(
                timestamp, address, name, rssi,
                "plt1_status", data[4], None, "plt1",
            ))
            continue
        if len(data) != 6:
            continue
        marker = chr(data[4]) if 32 <= data[4] <= 126 else "?"
        event_code = data[5]
        event_type = {
            "+": "button_plus",
            "-": "button_minus",
            "M": "motion",
        }.get(marker)
        if event_type is not None:
            frames.append(PilotBleFrame(
                timestamp, address, name, rssi,
                event_type, event_code, None, "plt1",
            ))

    return frames


class PilotBleListener:
    def __init__(self, address: str | None = None, name: str | None = None):
        self.address = address
        self.name = name
        self._frames: list[PilotBleFrame] = []
        self._lock = threading.Lock()
        self._stop_event = threading.Event()
        self._thread: threading.Thread | None = None

    def _record(self, frame: PilotBleFrame) -> None:
        with self._lock:
            self._frames.append(frame)

    def frames(self) -> list[PilotBleFrame]:
        with self._lock:
            return list(self._frames)

    def burst_summary(self, window_s: float = 0.300) -> list[PilotBleBurst]:
        frames = self.frames()
        if not frames:
            return []
        latest = max(frame.timestamp for frame in frames)
        grouped: dict[tuple[str, int | None], list[PilotBleFrame]] = defaultdict(list)
        for frame in frames:
            if latest - frame.timestamp <= window_s:
                grouped[(frame.event_type, frame.packet_id)].append(frame)
        return [
            PilotBleBurst(
                event_type=key[0],
                packet_id=key[1],
                packet_count=len(items),
                first_seen=min(item.timestamp for item in items),
                last_seen=max(item.timestamp for item in items),
            )
            for key, items in grouped.items()
        ]

    def _matches_filter(self, device, advertisement_data) -> bool:
        if self.address:
            if str(getattr(device, "address", "")).lower() != self.address.lower():
                return False
        if self.name:
            actual_name = getattr(advertisement_data, "local_name", None)
            actual_name = actual_name or getattr(device, "name", None)
            if not actual_name or self.name.lower() not in str(actual_name).lower():
                return False
        return True

    def _detection_callback(self, device, advertisement_data) -> None:
        if not self._matches_filter(device, advertisement_data):
            return
        address = str(getattr(device, "address", ""))
        name = str(
            getattr(advertisement_data, "local_name", None)
            or getattr(device, "name", "")
        )
        rssi = int(getattr(advertisement_data, "rssi", 0))
        for frame in decode_advertisement(
            address,
            name,
            rssi,
            getattr(advertisement_data, "service_data", {}),
            getattr(advertisement_data, "manufacturer_data", {}),
            time.monotonic(),
        ):
            self._record(frame)

    async def _listen(self) -> None:
        if BleakScanner is None:
            raise RuntimeError(
                f"Brak modułu bleak: {_BLEAK_IMPORT_ERROR}"
            )
        scanner = BleakScanner(detection_callback=self._detection_callback)
        await scanner.start()
        try:
            while not self._stop_event.is_set():
                await asyncio.sleep(0.1)
        finally:
            await scanner.stop()

    def start(self) -> None:
        if _BLEAK_IMPORT_ERROR is not None:
            raise RuntimeError(f"Brak modułu bleak: {_BLEAK_IMPORT_ERROR}")
        self._stop_event.clear()
        self._thread = threading.Thread(
            target=lambda: asyncio.run(self._listen()),
            name="pilot-ble-listener",
            daemon=True,
        )
        self._thread.start()

    def stop(self, join_timeout: float = 1.0) -> list[PilotBleFrame]:
        self._stop_event.set()
        if self._thread:
            self._thread.join(timeout=join_timeout)
        return self.frames()

    def __enter__(self):
        self.start()
        return self

    def __exit__(self, exc_type, exc, tb):
        self.stop()


def format_frame(frame: PilotBleFrame) -> str:
    event_code = (
        {1: "single", 2: "double", 4: "long"}.get(frame.event_code)
        if frame.event_type.startswith("button")
        else frame.event_code
    )
    packet = "-" if frame.packet_id is None else str(frame.packet_id)
    return (
        f"{frame.timestamp:.3f} {frame.address} RSSI={frame.rssi} "
        f"name={frame.name or '-'} type={frame.event_type} "
        f"code={event_code} packet_id={packet} source={frame.source}"
    )


def main() -> None:
    parser = argparse.ArgumentParser(
        description="Nasłuch reklam BLE pilota nRF52832 BTHome/PLT1"
    )
    parser.add_argument("--address", help="Filtr po adresie MAC")
    parser.add_argument("--name", default=None, help="Filtr po nazwie")
    parser.add_argument("--duration", type=float, help="Czas nasłuchu w sekundach")
    args = parser.parse_args()

    if BleakScanner is None:
        raise SystemExit(f"Błąd: brak modułu bleak: {_BLEAK_IMPORT_ERROR}")

    listener = PilotBleListener(address=args.address, name=args.name)

    printed_count = 0

    def printer():
        nonlocal printed_count
        while True:
            time.sleep(0.1)
            current = listener.frames()
            for frame in current[printed_count:]:
                print(format_frame(frame), flush=True)
            printed_count = len(current)

    printer_thread = threading.Thread(target=printer, daemon=True)
    printer_thread.start()
    listener.start()
    try:
        if args.duration:
            time.sleep(args.duration)
        else:
            while True:
                time.sleep(1)
    except KeyboardInterrupt:
        pass
    finally:
        listener.stop()


if __name__ == "__main__":
    main()
