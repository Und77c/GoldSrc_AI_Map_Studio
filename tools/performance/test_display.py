"""Synthetic checks for the desktop sampler's response analysis."""
import csv
import tempfile
import unittest
from pathlib import Path

from compare_display import analyse, bursts
from compare_starts import starts, grid_windows, grid_stats
from motion_steps import match
from pool_display import pool
from present_timing import split_delay
from first_draw import first_draw


class ResponseSamples(unittest.TestCase):
    def replay(self, steps, sweep):
        intervals = []
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "complete").touch()
            (root / "resources.json").write_text("{}")
            if sweep:
                (root / "phase-sweep").touch()
            events = [(i, 750 + i * 1000 / 120) for i in range(5)]
            events += [("single", 1300 + i * 250) for i in range(steps)]
            with (root / "events.csv").open("w", newline="") as file:
                writer = csv.writer(file)
                writer.writerow(("i", "time_ms"))
                writer.writerows(events)
            stamps = [700, 754, 762, 770, 778]
            stamps.extend(1300 + i * 250 + i + 1 for i in range(steps))
            with (root / "display.csv").open("w", newline="") as file:
                writer = csv.writer(file)
                writer.writerow(("present_ms", "accumulated"))
                writer.writerows((t, 1) for t in stamps)
            (root / "display.csv.bgra").write_bytes(b"".join(bytes([255 * (i % 2)]) * 9600 for i in range(len(stamps))))
            samples = []
            result = analyse(root, samples, intervals)
            self.assertEqual([x[2] for x in intervals], [8, 8, 8])
            self.assertEqual(len(samples), steps)
            self.assertEqual(result["n"], 3)
            self.assertEqual(result["first_change_ms"], 4)
            self.assertEqual(result["first_second_changes"], 4)
            self.assertEqual(result["first_second_slow"], 0)
            self.assertEqual(result["first_second_max_ms"], 8)
            return result

    def test_first_draw_skips_the_placeholder_and_later_reuploads(self):
        log = ("upload frame_us=200 record_us=90 finish_us=11 geometry=123 textures=12\n"
               "open_ms=95.11\nmaterials catalog_us=9000 images_us=5000\n"
               "pane kind=2 paint_us=3000\npane kind=3 paint_us=3200\n"
               "upload frame_us=60000 record_us=30000 finish_us=7200 geometry=256 textures=800\n"
               "pane kind=0 paint_us=60100\nGPU target 1920x1080\n"
               "draws 432 models 10 overlays 9 triangles 1100 uploads 0 8 0 0 read 0 chunks 400 0\n"
               "upload frame_us=99 record_us=22 finish_us=7 geometry=256 textures=0\n")
        row = first_draw(log)
        self.assertEqual(row["texture_bytes"], 800)
        self.assertEqual(row["first_ms"], 60)
        self.assertEqual(row["grids_ms"], 6.2)
        self.assertEqual(row["pane_ms"], 60.1)
        self.assertEqual(row["sample_model_draws"], 10)
        self.assertIsNone(row["pass_ms"])
        rec = ("record textures=262 prepare_us=6000 images_us=5000 buffers_us=1200 "
               "pass_us=1700 draws_us=6100 staged=1\n")
        self.assertIsNone(first_draw(rec + log)["textures"])
        self.assertIsNone(first_draw(log + rec)["staged"])
        parsed = first_draw(log.replace("upload frame_us=60000", rec + "upload frame_us=60000"))
        self.assertEqual([parsed[k] for k in ("textures", "prepare_ms", "images_ms", "buffers_ms",
                                              "pass_ms", "draws_ms", "staged")],
                         [262, 6, 5, 1.2, 1.7, 6.1, 1])
        for bad in ("open_ms=", "pane kind=0", "record_us=", "GPU target", "draws 432"):
            with self.assertRaises(ValueError):
                first_draw(log.replace(bad, "missing"))

    def test_restarts_exclude_rest_and_use_actual_send_time(self):
        events = [dict(i=j*240+i, time_ms=751+j*2000+i*1000/120,
                       planned_ms=750+j*2000+i*1000/120, step=10 if i%80 < 40 else -10)
                  for j in range(2) for i in range(160)]
        changes = [750,755,772,789,797,1751,2758,2766]
        a, b = starts(events, changes)
        self.assertEqual(a["first_change_ms"], 4)
        self.assertEqual(a["first_second_changes"], 4)
        self.assertEqual(a["first_second_streak"], 2)
        self.assertEqual(b["first_second_max_ms"], 8)
        with self.assertRaises(ValueError):
            list(starts(events[:-1], changes))
        with self.assertRaises(ValueError):
            list(starts(events, changes + [2300]))

    def test_grid_costs_are_bracketed_by_app_presents(self):
        lines = ["pane kind=3 paint_us=4000", "present qpc=20.755",
                 "pane kind=0 paint_us=4000", "pane kind=2 paint_us=3000",
                 "pane kind=1 paint_us=8100", "present qpc=20.772",
                 "present qpc=20.841", "pane kind=3 paint_us=2300", "present qpc=20.854"]
        windows = grid_windows(lines, 20.)
        data = grid_stats(windows, 751.)
        self.assertEqual(data["prior_present_offset_ms"], 4.)
        self.assertEqual(data["next_present_offset_ms"], 21.)
        self.assertEqual(data["grid_paints_ge_2ms"], 2)
        self.assertEqual(data["grid_trace_ms"], 11.1)
        self.assertIsNone(grid_stats(windows, 2751.)["prior_present_offset_ms"])
        with self.assertRaises(ValueError):
            grid_windows(lines[:1], 20.)

    def test_reversal_with_two_possible_inputs_is_excluded(self):
        sent = [i*8. for i in range(80)]
        self.assertEqual(match(list(range(41)), sent, [(6,1),(318,40),(326,39),(701,0)]), [6,6])

    def test_unrelated_pose_is_rejected(self):
        with self.assertRaisesRegex(ValueError, "outside"):
            match(list(range(41)), [0], [(5,50)])

    def test_burst_resets_and_half_open_window(self):
        self.assertEqual(bursts([17,17,8,17,8,8]), (3,2,3))
        self.assertEqual(bursts([16,984,16]), (3,3,2))
        self.assertEqual(bursts([8,12.5]), (0,0,0))

    def test_pool_uses_each_gap_instead_of_averaging_lows(self):
        common = dict(n=2, single_n=1, cpu=5, rss=1, private=2, fps=100)
        runs = [dict(common, run="a", low1=125), dict(common, run="b", low1=50)]
        intervals = [dict(run=k, interval_ms=i) for k, i in [("a",8), ("a",8), ("b",9), ("b",20)]]
        singles = [dict(run="a", response_ms=4), dict(run="b", response_ms=8)]
        result = pool("test", ["a","b"], runs, intervals, singles)
        self.assertEqual(result["n"], 4)
        self.assertEqual(result["low1"], 50)
        self.assertEqual(result["long16"], 1)
        self.assertEqual(result["single_p50"], 6)
        with self.assertRaises(ValueError):
            pool("test", ["a","b"], runs, intervals[:-1], singles)
        with self.assertRaises(ValueError):
            pool("test", ["a","a"], runs, intervals, singles)

    def test_submit_trace_requires_one_matching_frame(self):
        self.assertEqual(split_delay(20, 6, [8, 21.5, 40]), (1.5, 4.5))
        self.assertEqual(split_delay(20, 6, [19.9, 26.1]), (None, None))
        self.assertEqual(split_delay(20, 6, [21, 22]), (None, None))

    def test_default_keeps_twelve_steps(self):
        self.assertEqual(self.replay(12, False)["single_p95"], 12)

    def test_sweep_uses_nearest_rank(self):
        result = self.replay(36, True)
        self.assertEqual(result["single_p50"], 18.5)
        self.assertEqual(result["single_p95"], 35)

    def test_incomplete_sweep_is_rejected(self):
        with self.assertRaisesRegex(ValueError, "incomplete motion or response"):
            self.replay(12, True)


class WindowProbe(unittest.TestCase):
    def test_only_largest_visible_window_of_qa_process_receives_probe(self):
        from unittest.mock import Mock, patch
        from lifecycle import measure_ui
        gui, process, constants = Mock(), Mock(), Mock()
        gui.EnumWindows.side_effect = lambda visit, arg: [visit(i, arg) for i in (1, 2, 3, 4)]
        gui.IsWindowVisible.side_effect = lambda i: i != 4
        gui.GetClientRect.side_effect = lambda i: (0, 0, 100 * i, 100)
        process.GetWindowThreadProcessId.side_effect = lambda i: (9, 101 if i == 3 else 100)
        stop = Mock()
        stop.wait.side_effect = [False, True]
        samples = []
        with patch.dict("sys.modules", win32gui=gui, win32process=process, win32con=constants):
            measure_ui(100, stop, samples)
        gui.SendMessageTimeout.assert_called_once_with(2, constants.WM_NULL, 0, 0, constants.SMTO_BLOCK, 2000)
        self.assertEqual(len(samples), 1)
        self.assertGreaterEqual(samples[0][1], 0)

    def test_reused_window_handle_aborts_before_sending(self):
        from unittest.mock import Mock, patch
        from lifecycle import measure_ui
        gui, process = Mock(), Mock()
        gui.EnumWindows.side_effect = lambda visit, arg: visit(1, arg)
        gui.GetClientRect.return_value = (0, 0, 100, 100)
        process.GetWindowThreadProcessId.side_effect = [(9, 100), (9, 101)]
        stop = Mock()
        stop.wait.return_value = False
        with patch.dict("sys.modules", win32gui=gui, win32process=process, win32con=Mock()):
            with self.assertRaisesRegex(RuntimeError, "Lost QA window"):
                measure_ui(100, stop, [])
        gui.SendMessageTimeout.assert_not_called()


if __name__ == "__main__":
    unittest.main()
