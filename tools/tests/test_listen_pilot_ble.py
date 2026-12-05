import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import listen_pilot_ble


class ListenPilotBleTests(unittest.TestCase):
    def test_decode_bthome_button_plus_double(self):
        frames = listen_pilot_ble.decode_advertisement(
            address="AA:BB",
            name="nRF52_Pilot",
            rssi=-55,
            service_data={
                "0000fcd2-0000-1000-8000-00805f9b34fb":
                bytes([0x40, 0x00, 0x05, 0x3A, 0x02])
            },
            manufacturer_data={},
            timestamp=1.0,
        )
        self.assertEqual(len(frames), 1)
        self.assertEqual(frames[0].event_type, "button_plus")
        self.assertEqual(frames[0].event_code, 0x02)
        self.assertEqual(frames[0].packet_id, 5)

    def test_decode_bthome_button_plus_and_minus(self):
        frames = listen_pilot_ble.decode_advertisement(
            address="AA:BB",
            name="nRF52_Pilot",
            rssi=-55,
            service_data={
                "0000fcd2-0000-1000-8000-00805f9b34fb":
                bytes([0x40, 0x00, 0x05, 0x3A, 0x01, 0x3A, 0x04])
            },
            manufacturer_data={},
            timestamp=1.0,
        )
        by_type = {frame.event_type: frame.event_code for frame in frames}
        self.assertEqual(by_type["button_plus"], 0x01)
        self.assertEqual(by_type["button_minus"], 0x04)

    def test_decode_bthome_motion_and_plt1_manufacturer(self):
        bthome = listen_pilot_ble.decode_advertisement(
            address="AA:BB",
            name="nRF52_Pilot",
            rssi=-60,
            service_data={
                "0000fcd2-0000-1000-8000-00805f9b34fb":
                bytes([0x40, 0x21, 0x01, 0x00, 0x09])
            },
            manufacturer_data={},
            timestamp=2.0,
        )
        plt1 = listen_pilot_ble.decode_advertisement(
            address="AA:BB",
            name="nRF52_Pilot",
            rssi=-61,
            service_data={},
            manufacturer_data={0xFFFF: b"PLT1+M"},
            timestamp=3.0,
        )
        self.assertEqual(bthome[0].event_type, "motion")
        self.assertEqual(bthome[0].packet_id, 9)
        self.assertEqual(plt1[0].event_type, "button_plus")
        self.assertEqual(plt1[0].event_code, ord("M"))

    def test_burst_group_counts_packets_within_window(self):
        listener = listen_pilot_ble.PilotBleListener()
        for timestamp in (0.0, 0.035, 0.070, 0.105):
            listener._record(
                listen_pilot_ble.PilotBleFrame(
                    timestamp=timestamp,
                    address="AA:BB",
                    name="nRF52_Pilot",
                    rssi=-50,
                    event_type="button_plus",
                    event_code=1,
                    packet_id=7,
                    source="bthome",
                )
            )
        bursts = listener.burst_summary(window_s=0.300)
        self.assertEqual(len(bursts), 1)
        self.assertEqual(bursts[0].packet_count, 4)

    def test_decode_plt1_status_payload(self):
        frames = listen_pilot_ble.decode_advertisement(
            address="AA:BB",
            name="nRF52_Pilot",
            rssi=-45,
            service_data={},
            manufacturer_data={0xFFFF: b"PLT1\x01\x02\x02\x70\x03\x3c\x00"},
            timestamp=4.0,
        )
        self.assertEqual(frames[0].event_type, "plt1_status")
