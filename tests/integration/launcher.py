"""Exercise launcher selection without starting an editor or a game."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import unittest


@unittest.skipUnless(os.name == "nt", "Windows launcher")
class EditorLauncher(unittest.TestCase):
    def test_selection(self):
        project = Path(__file__).resolve().parents[2]
        with tempfile.TemporaryDirectory(dir=project / "build_qa", prefix="launcher test ") as temp:
            root = Path(temp)
            launcher = root / "Start-GAMS.cmd"
            shutil.copyfile(project / launcher.name, launcher)
            qa = root / "build_qa"
            for rel in ["editor/Release", "current-test", "jack-workspace/Release"]:
                folder = qa / rel
                folder.mkdir(parents=True)
                (folder / "gams.exe").touch()

            def check(code, expected=None):
                result = subprocess.run(["cmd.exe", "/d", "/c", launcher.name, "--print-path"],
                                        cwd=root, capture_output=True, text=True)
                self.assertEqual(result.returncode, code, result.stderr)
                if expected:
                    self.assertEqual(result.stdout.strip().strip('"'), str(qa / expected / "gams.exe"))

            check(0, "editor/Release")
            # A directory named gams.exe cannot be started as the editor.
            (qa / "empty/gams.exe").mkdir(parents=True)
            pin = qa / "active-editor.txt"
            pin.write_text("current-test\n", encoding="ascii")
            check(0, "current-test")
            pin.write_text("missing", encoding="ascii")
            check(1)
            pin.write_text("empty", encoding="ascii")
            check(1)
            for invalid in ["../other", "two\nlines", "", "bad&name", "current-test\n../other"]:
                pin.write_text(invalid, encoding="ascii")
                check(2)


if __name__ == "__main__":
    unittest.main()
