"""Exercise the BBC copy assembly under soft65c02 (the screen flow is not run)."""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent


class BbcCopyTest(unittest.TestCase):
    def test_copy_6502(self):
        if not shutil.which("cl65") or not shutil.which("soft65c02_unit"):
            self.skipTest("cl65 and soft65c02_unit required (source scripts/env.sh)")
        with tempfile.TemporaryDirectory(prefix="nio-bbc-copy-") as tmp:
            result = subprocess.run(["soft65c02_unit", "-b", str(Path(tmp) / "build"),
                                     "-i", str(HERE / "copy_test.yaml")],
                                    timeout=120, capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


if __name__ == "__main__":
    unittest.main()
