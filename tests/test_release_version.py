"""Verify release numbering on merge commits and retries."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest


class ReleaseVersionTests(unittest.TestCase):
    def test_mainline_versions(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)

            def git(*args):
                subprocess.run(["git", "-c", "user.name=Test", "-c", "user.email=test@example.org",
                                "-c", "commit.gpgsign=false", *args], cwd=root, check=True,
                               stdout=subprocess.DEVNULL)

            def version():
                return subprocess.check_output([sys.executable, "eng/release_version.py"],
                                               cwd=root, text=True).strip()

            git("init", "-b", "main")
            git("commit", "--allow-empty", "-m", "Last preview")
            git("switch", "-c", "release")
            (root / "eng").mkdir()
            shutil.copy(Path(__file__).resolve().parents[1] / "eng/release_version.py", root / "eng")
            git("add", "eng")
            git("commit", "-m", "Introduce stable numbering")
            git("commit", "--allow-empty", "-m", "Branch work")
            git("switch", "main")
            git("merge", "--no-ff", "release", "-m", "Release")
            self.assertEqual(version(), "0.2.0")
            self.assertEqual(version(), "0.2.0")
            git("commit", "--allow-empty", "-m", "Next release")
            self.assertEqual(version(), "0.3.0")
            git("switch", "-c", "feature")
            for _ in range(2):
                git("commit", "--allow-empty", "-m", "Work")
            git("switch", "main")
            git("merge", "--no-ff", "feature", "-m", "Merge feature")
            self.assertEqual(version(), "0.4.0")
