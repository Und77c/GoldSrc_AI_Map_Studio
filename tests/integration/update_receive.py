"""Synthetic checks for the forced SSH command used to receive app releases."""
import io
import os
from pathlib import Path
import runpy
import sys
import tempfile
import unittest
from unittest.mock import patch

gate = Path(__file__).resolve().parents[2] / 'services/updates/receive_app.py'
release = 'gams-release 0.1.0-beta.5 5 ' + 'a' * 64


class ReleaseGateTest(unittest.TestCase):
    def receive(self, command, body=b''):
        with tempfile.TemporaryDirectory() as directory:
            create_file = tempfile.NamedTemporaryFile
            def stage(**options):
                return create_file(**dict(options, dir=directory, delete=False))

            def run(argv, check):
                if 'app' in argv:
                    self.assertTrue(check)
                    self.assertEqual(Path(argv[-1]).read_bytes(), body)

            with patch.dict(os.environ, SSH_ORIGINAL_COMMAND=command), \
                    patch.object(sys, 'stdin', io.TextIOWrapper(io.BytesIO(body))), \
                    patch('tempfile.NamedTemporaryFile', side_effect=stage), \
                    patch('subprocess.run', side_effect=run) as publish:
                runpy.run_path(str(gate))
                return publish.call_args_list

    def test_release_access_check(self):
        with self.assertRaises(SystemExit) as result:
            self.receive('gams-release-check')
        self.assertEqual(result.exception.code, 0)

    def test_command_and_size_limits(self):
        for command in ['id', release + ' 2147483649', release + ' 0', release + ' 1 extra']:
            with self.subTest(command=command), self.assertRaises(SystemExit):
                self.receive(command)

    def test_short_or_trailing_stream(self):
        for body in [b'x', b'xyz']:
            with self.subTest(body=body), self.assertRaises(SystemExit):
                self.receive(release + ' 2', body)

    def test_complete_archive_passed_to_publisher(self):
        calls = self.receive(release + ' 2', b'xy')
        self.assertIn('app', calls[0].args[0])


if __name__ == '__main__':
    unittest.main()
