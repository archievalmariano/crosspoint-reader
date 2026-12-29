"""The study core on the host. Fixtures contain no teaching content.

The host build also runs the saved-progress model. The firmware build cannot construct it.
"""

import os
from pathlib import Path
import shlex
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[2]
CORE = ROOT / "src/activities/bushuo/core"


class M3Test(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        work = tempfile.TemporaryDirectory()
        cls.addClassCleanup(work.cleanup)
        out = Path(work.name)
        cls.host = out / "review-tests"
        compiler = shlex.split(os.environ.get("CXX", "c++"))
        flags = shlex.split(os.environ.get("BUSHUO_HOST_CXXFLAGS", ""))
        cmd = compiler + ["-std=c++20", "-Wall", "-Wextra", "-Werror", "-pedantic",
                          "-I", str(CORE), "-I", str(ROOT / "lib/Memory")] + flags
        cmd += ["-fno-exceptions", "-fno-rtti"]
        sources = [CORE / "Progress.cpp", CORE / "Review.cpp", ROOT / "test/bushuo/M3Test.cpp"]
        subprocess.run([*cmd, *map(str, sources), "-o", str(cls.host)], check=True)

    def host_tests(self, *cases):
        for case in cases:
            with self.subTest(case=case):
                result = subprocess.run([self.host, case], capture_output=True, text=True)
                self.assertEqual(result.returncode, 0, result.stderr)

    def test_snapshot_wire_and_classifications(self):
        self.host_tests("wire", "inspection", "capacity-wire-semantics")

    def test_scheduler_calendar_and_removed_identity(self):
        self.host_tests("scheduler", "calendar", "revisions-bounds")

    def test_save_faults_and_reconciliation(self):
        self.host_tests("save-boundaries", "conflicts")

    def test_storage_durability_after_acknowledged_save(self):
        self.host_tests("storage-durability", "durable-peer-guard")

    def test_painted_input_and_complete_screen_matrix(self):
        self.host_tests("painted-input", "transition-matrix", "review-flow", "date-flow", "errors-exits")

    def test_session_only_review_with_borrowed_queues(self):
        self.host_tests("session-only")

    def test_date_repair(self):
        self.host_tests("date-repair")


if __name__ == "__main__":
    unittest.main()
