import sys
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import run_bench_scenario


class FakeBleListener:
    def __init__(self, event_type, packet_id=1):
        self._frame = SimpleNamespace(
            event_type=event_type,
            packet_id=packet_id,
            rssi=-55,
        )

    def start(self):
        pass

    def stop(self):
        return [self._frame]

    def frames(self):
        return [self._frame]


class RunBenchScenarioTests(unittest.TestCase):
    def test_check_no_rtt_errors_rejects_errors_and_warnings(self):
        self.assertTrue(
            run_bench_scenario.check_no_rtt_errors("Accepted Home Assistant status frame")
        )
        self.assertFalse(
            run_bench_scenario.check_no_rtt_errors("<err> failed\n")
        )
        self.assertFalse(
            run_bench_scenario.check_no_rtt_errors("<wrn> something failed\n")
        )

    def test_plt1_queue_launches_normal_green_then_blue_frames(self):
        processes = [
            SimpleNamespace(wait=lambda timeout=None: None, poll=lambda: 0),
            SimpleNamespace(wait=lambda timeout=None: None, poll=lambda: 0),
        ]
        with TemporaryDirectory() as temp_dir:
            with patch.object(run_bench_scenario, "dump_rtt", side_effect=[
                "old queue",
                "Accepted Home Assistant status frame\nAccepted Home Assistant status frame",
            ]), patch.object(run_bench_scenario.time, "sleep"), patch.object(
                run_bench_scenario.subprocess,
                "Popen",
                side_effect=processes,
            ) as popen:
                result = run_bench_scenario.scenario_plt1_queue(
                    "127.0.0.1",
                    Path(temp_dir),
                    duration=2.0,
                    gap=0.5,
                )

        self.assertTrue(result)
        commands = [call.args[0] for call in popen.call_args_list]
        self.assertEqual(commands[0][commands[0].index("--prio") + 1], "1")
        self.assertEqual(commands[0][commands[0].index("--rgb") + 1], "2")
        self.assertEqual(commands[0][commands[0].index("--blinks") + 1], "3")
        self.assertEqual(commands[0][commands[0].index("--freq") + 1], "660")
        self.assertEqual(commands[0][commands[0].index("--ms") + 1], "120")
        self.assertEqual(commands[1][commands[1].index("--prio") + 1], "1")
        self.assertEqual(commands[1][commands[1].index("--rgb") + 1], "4")
        self.assertEqual(commands[1][commands[1].index("--blinks") + 1], "2")
        self.assertEqual(commands[1][commands[1].index("--freq") + 1], "1046")
        self.assertEqual(commands[1][commands[1].index("--ms") + 1], "120")

    def test_plt1_preempt_launches_low_red_then_high_yellow_frames(self):
        processes = [
            SimpleNamespace(wait=lambda timeout=None: None, poll=lambda: 0),
            SimpleNamespace(wait=lambda timeout=None: None, poll=lambda: 0),
        ]
        with TemporaryDirectory() as temp_dir:
            with patch.object(run_bench_scenario, "dump_rtt", side_effect=[
                "old preempt",
                "Accepted Home Assistant status frame\nAccepted Home Assistant status frame",
            ]), patch.object(run_bench_scenario.time, "sleep"), patch.object(
                run_bench_scenario.subprocess,
                "Popen",
                side_effect=processes,
            ) as popen:
                result = run_bench_scenario.scenario_plt1_preempt(
                    "127.0.0.1",
                    Path(temp_dir),
                    duration=3.0,
                    gap=0.7,
                )

        self.assertTrue(result)
        commands = [call.args[0] for call in popen.call_args_list]
        self.assertEqual(commands[0][commands[0].index("--prio") + 1], "0")
        self.assertEqual(commands[0][commands[0].index("--rgb") + 1], "1")
        self.assertEqual(commands[0][commands[0].index("--blinks") + 1], "8")
        self.assertEqual(commands[0][commands[0].index("--freq") + 1], "440")
        self.assertEqual(commands[0][commands[0].index("--ms") + 1], "200")
        self.assertEqual(commands[1][commands[1].index("--prio") + 1], "2")
        self.assertEqual(commands[1][commands[1].index("--rgb") + 1], "3")
        self.assertEqual(commands[1][commands[1].index("--blinks") + 1], "3")
        self.assertEqual(commands[1][commands[1].index("--freq") + 1], "1320")
        self.assertEqual(commands[1][commands[1].index("--ms") + 1], "100")

    def test_latest_packet_id_and_uint8_wrap(self):
        listener = SimpleNamespace(
            frames=lambda: [
                SimpleNamespace(event_type="motion", packet_id=254, rssi=-55),
                SimpleNamespace(event_type="motion", packet_id=255, rssi=-55),
            ]
        )
        first_packet_id = run_bench_scenario.latest_packet_id_for_event(
            listener, "motion"
        )
        second_packet_id = 0
        packet_ok = (
            first_packet_id is not None
            and second_packet_id == ((first_packet_id + 1) & 0xFF)
        )
        self.assertEqual(first_packet_id, 255)
        self.assertTrue(packet_ok)

    def test_snapshot_delta_excludes_matching_line_present_before(self):
        before = "Button '+' event=1\nstartup\n"
        after = "Button '+' event=1\nstartup\n"
        self.assertEqual(
            run_bench_scenario.snapshot_delta(before, after),
            "",
        )
    def test_check_patterns_accepts_required_and_rejects_missing_or_forbidden(self):
        text = "Button '+' event=1\n"
        self.assertTrue(
            run_bench_scenario.check_patterns(
                text,
                [r"Button '\+' event="],
                [r"<err>", r"<wrn>.*failed"],
            )
        )
        self.assertFalse(
            run_bench_scenario.check_patterns(
                "no button event",
                [r"Button '\+' event="],
                [],
            )
        )
        self.assertFalse(
            run_bench_scenario.check_patterns(
                "<err> failed",
                [],
                [r"<err>"],
            )
        )

    def test_dump_rtt_runs_reader_and_reads_written_log(self):
        with TemporaryDirectory() as temp_dir:
            out_log = Path(temp_dir) / "step.log"

            def create_log(command, **kwargs):
                out_log.write_text("RTT log", encoding="utf-8")
                return unittest.mock.Mock(stdout="", stderr="")

            with patch.object(run_bench_scenario.subprocess, "run", side_effect=create_log) as run:
                text = run_bench_scenario.dump_rtt("127.0.0.1", out_log)

            self.assertEqual(text, "RTT log")
            command = run.call_args.args[0]
            self.assertEqual(
                command,
                [
                    "uv",
                    "run",
                    "tools/read_rtt_logs.py",
                    "--host",
                    "127.0.0.1",
                    "--log",
                    str(out_log),
                    "--timeout",
                    "180",
                ],
            )

    def test_button_and_motion_scenarios_use_expected_and_forbidden_patterns(self):
        with TemporaryDirectory() as temp_dir:
            log_dir = Path(temp_dir)
            with patch.object(
                run_bench_scenario,
                "countdown_and_act",
            ), patch.object(
                run_bench_scenario,
                "dump_rtt",
                side_effect=["old log", "Button '+' event=1"],
            ), patch.object(
                run_bench_scenario,
                "create_ble_listener",
                side_effect=[
                    FakeBleListener("button_plus"),
                    FakeBleListener("motion"),
                ],
            ):
                self.assertTrue(
                    run_bench_scenario.scenario_button("127.0.0.1", log_dir, "+")
                )

            with patch.object(
                run_bench_scenario,
                "countdown_and_act",
            ), patch.object(
                run_bench_scenario,
                "dump_rtt",
                side_effect=["old log", "LIS2DH ready\nLIS2DH INT1 source=0x20"],
            ), patch.object(
                run_bench_scenario,
                "create_ble_listener",
                return_value=FakeBleListener("motion"),
            ):
                self.assertTrue(
                    run_bench_scenario.scenario_motion("127.0.0.1", log_dir)
                )

    def test_motion_cooldown_and_plt1_subprocesses(self):
        with TemporaryDirectory() as temp_dir:
            log_dir = Path(temp_dir)
            with patch.object(run_bench_scenario, "countdown_and_act"), patch.object(
                run_bench_scenario,
                "dump_rtt",
                side_effect=[
                    "old motion 1",
                    "LIS2DH INT1 source=0x20",
                    "old motion 2",
                    "LIS2DH INT1 source=0x20",
                ],
            ), patch.object(run_bench_scenario.time, "sleep"), patch.object(
                run_bench_scenario,
                "create_ble_listener",
                side_effect=[
                    FakeBleListener("motion", 4),
                    FakeBleListener("motion", 5),
                ],
            ):
                self.assertTrue(
                    run_bench_scenario.scenario_motion_cooldown(
                        "127.0.0.1", log_dir, cooldown_s=30.0
                    )
                )

        with patch.object(run_bench_scenario.subprocess, "run") as run:
            run_bench_scenario.scenario_plt1_tx(
                duration=5.0,
                prio=1,
                rgb=2,
                blinks=2,
                freq=880,
                ms=60,
            )

        command = run.call_args.args[0]
        self.assertEqual(
            command,
            [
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
                "5.0",
            ],
        )

    def test_plt1_adv_dump_and_pattern_check(self):
        with TemporaryDirectory() as temp_dir:
            log_dir = Path(temp_dir)
            with patch.object(
                run_bench_scenario,
                "dump_rtt",
                side_effect=[
                    "old log",
                    "Accepted Home Assistant status frame",
                ],
            ), patch.object(
                run_bench_scenario,
                "countdown_and_act",
            ), patch.object(
                run_bench_scenario.subprocess,
                "Popen",
                return_value=SimpleNamespace(wait=lambda timeout: None),
            ), patch.object(
                run_bench_scenario,
                "create_ble_listener",
                return_value=FakeBleListener("plt1_status"),
            ):
                self.assertTrue(
                    run_bench_scenario.scenario_plt1_adv(
                        "127.0.0.1",
                        log_dir,
                        duration=5.0,
                        skip_confirm=True,
                    )
                )
