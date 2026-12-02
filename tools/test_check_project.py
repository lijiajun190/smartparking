import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from check_project import Checks, executable


class CheckRunnerTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)

    def test_success_logs_and_group_count(self):
        checks = Checks(self.root / "run", "tests")
        checks.stage("sample", [sys.executable, "-c", "print('PASS example')"], c_test=True)
        self.assertEqual(checks.report["stages"][0]["c_groups"], 1)
        self.assertEqual(checks.report["stages"][0]["status"], "passed")
        self.assertTrue((checks.output / checks.report["stages"][0]["log"]).is_file())

    def test_failure_and_warnings_are_not_recorded_as_passed(self):
        checks = Checks(self.root / "run", "tests")
        with self.assertRaises(RuntimeError):
            checks.stage("failure", [sys.executable, "-c", "raise SystemExit(3)"])
        self.assertEqual(checks.report["stages"][0]["exit_code"], 3)
        with self.assertRaises(RuntimeError):
            checks.stage("warning", [sys.executable, "-c", "print('sample.c: warning: unsafe conversion')"], c_test=True)
        self.assertEqual(checks.report["stages"][1]["status"], "failed")

    def test_missing_tool_records_overall_failure_without_flashing(self):
        out = self.root / "result"
        result = subprocess.run([sys.executable, str(Path(__file__).with_name("check_project.py")),
                                 "--mode", "tests", "--compiler", str(self.root / "missing.exe"), "--output", str(out)], capture_output=True)
        self.assertNotEqual(result.returncode, 0)
        report = json.loads((out / "summary.json").read_text())
        self.assertEqual(report["status"], "failed")
        self.assertFalse(report["flashed_devices"])
        self.assertFalse(report["artifacts"])

    def test_existing_reports_and_explicit_tool_paths_are_preserved(self):
        out = self.root / "result"; out.mkdir(); (out / "keep").write_text("original")
        with self.assertRaises(FileExistsError): Checks(out, "tests")
        self.assertEqual((out / "keep").read_text(), "original")
        self.assertEqual(Path(executable("python", sys.executable)), Path(sys.executable).resolve())


if __name__ == "__main__":
    unittest.main(verbosity=2)
