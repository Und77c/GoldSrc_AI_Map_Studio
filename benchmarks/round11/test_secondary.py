"""Small synthetic checks for the unattended desktop trial filter."""
import unittest

from secondary import label, plan, timing


class SecondaryTrials(unittest.TestCase):
    def setUp(self):
        self.events = [dict(i=i, time_ms=750+i*1000/120, step=4 if i%80 < 40 else -4)
                       for i in range(3600)]
        self.frames = [dict(present_ms=t, accumulated=1) for t in (15, 760, 31977)]

    def test_unique_trials_and_existing_controls(self):
        tags = {label(*entry) for entry in plan(('vk', 'gl', 'ja'))}
        self.assertEqual(288, len(tags))
        self.assertEqual(8, sum('control' in tag for tag in tags))

    def test_active_queue_only_compares_vulkan_with_jack(self):
        trials = list(plan())
        self.assertEqual(192, len(set(trials)))
        self.assertEqual(192, len(trials))
        self.assertEqual({'vk', 'ja'}, {group[:2] for _, group, _ in trials})
        self.assertEqual(96, sum(group.startswith('vk') for _, group, _ in trials))
        self.assertEqual(8, sum('control' in label(*entry) for entry in trials))

    def test_valid(self):
        self.assertEqual('', timing(self.events, self.frames, 4))

    def test_truncated_or_delayed_input(self):
        self.assertEqual('incomplete capture', timing(self.events[:3551], self.frames, 4))
        self.events[-1]['time_ms'] = 37876.91
        self.assertEqual('input timing', timing(self.events, self.frames, 4))

    def test_wrong_path(self):
        self.assertEqual('wrong input path', timing(self.events, self.frames, 10))
        self.events[157]['i'] = 156
        self.assertEqual('wrong input path', timing(self.events, self.frames, 4))

    def test_short_or_merged_capture(self):
        self.assertEqual('capture window', timing(self.events, self.frames[:-1], 4))
        self.frames[1]['accumulated'] = 2
        self.assertEqual('missed frames', timing(self.events, self.frames, 4))


if __name__ == '__main__':
    unittest.main()
