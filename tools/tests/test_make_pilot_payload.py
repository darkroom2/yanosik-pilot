import io
import sys
import threading
import types
import unittest
from contextlib import redirect_stderr
from unittest.mock import patch

sys.path.insert(0, str(__import__("pathlib").Path(__file__).resolve().parents[1]))

import make_pilot_payload


class MakePilotPayloadTests(unittest.TestCase):
    def test_make_pilot_payload_exits_nonzero_on_winrt_error(self):
        stderr = io.StringIO()
        argv = ["make_pilot_payload.py", "--adv-win"]

        with patch.object(sys, "argv", argv):
            with patch.object(
                make_pilot_payload,
                "advertise_windows_winrt",
                side_effect=RuntimeError("WinRT unavailable"),
            ):
                with redirect_stderr(stderr):
                    with self.assertRaises(SystemExit) as exit_context:
                        make_pilot_payload.main()

        self.assertEqual(exit_context.exception.code, 1)
        self.assertIn("Błąd rozgłosu WinRT: WinRT unavailable", stderr.getvalue())

    def test_advertise_windows_winrt_raises_when_publisher_reports_error(self):
        advertisement = types.ModuleType(
            "winrt.windows.devices.bluetooth.advertisement"
        )
        streams = types.ModuleType("winrt.windows.storage.streams")

        class PublisherStatus:
            STOPPED = 3

        class DataWriter:
            def write_bytes(self, data):
                pass

            def detach_buffer(self):
                return object()

        class ManufacturerData:
            company_id = 0
            data = None

        class Advertisement:
            def __init__(self):
                self.manufacturer_data = []

        class Publisher:
            def __init__(self, adv):
                self.callback = None

            def add_status_changed(self, callback):
                self.callback = callback

            def start(self):
                pass

            def stop(self):
                class Args:
                    status = PublisherStatus.STOPPED
                    error = 7

                timer = threading.Timer(
                    0.02,
                    lambda: self.callback(None, Args()),
                )
                timer.start()

        advertisement.BluetoothLEAdvertisement = Advertisement
        advertisement.BluetoothLEAdvertisementPublisher = Publisher
        advertisement.BluetoothLEAdvertisementPublisherStatus = PublisherStatus
        advertisement.BluetoothLEManufacturerData = ManufacturerData
        streams.DataWriter = DataWriter

        modules = {
            "winrt.windows.devices.bluetooth.advertisement": advertisement,
            "winrt.windows.storage.streams": streams,
        }
        with patch.object(sys, "platform", "win32"):
            with patch.dict(sys.modules, modules):
                with self.assertRaisesRegex(
                    RuntimeError,
                    "Publisher zatrzymany z błędem WinRT",
                ):
                    make_pilot_payload.advertise_windows_winrt(
                        b"\xff\xffPLT1",
                        0.0,
                    )
