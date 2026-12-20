import json
import subprocess
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BIN = ROOT / "log-inspector"


class InspectorTests(unittest.TestCase):
    def run_cli(self, *args, data=None):
        return subprocess.run([str(BIN), *args], input=data, capture_output=True, text=True, cwd=ROOT)

    def test_sample_counts(self):
        result = self.run_cli("--json", "examples/sample.log")
        self.assertEqual(result.returncode, 0, result.stderr)
        summary = json.loads(result.stdout)
        self.assertEqual(summary["lines"], 7)
        self.assertEqual(summary["levels"], {"DEBUG": 1, "INFO": 3, "WARN": 1, "ERROR": 1, "CRITICAL": 1})
        self.assertEqual(summary["services"], [{"name": "api", "count": 3}, {"name": "database", "count": 3}, {"name": "worker", "count": 1}])

    def test_combined_filters(self):
        result = self.run_cli("--json", "--min-level", "WARN", "--service", "database",
                              "--since", "2026-10-01T09:05:00Z", "examples/sample.log")
        summary = json.loads(result.stdout)
        self.assertEqual(summary["matched"], 1)
        self.assertEqual(summary["levels"]["CRITICAL"], 1)
        self.assertEqual(summary["levels"]["WARN"], 0)

    def test_stdin_and_invalid_lines(self):
        result = self.run_cli("--json", "--strict", data=(
            "2024-02-29T00:00:00Z INFO api valid\n"
            "2023-02-29T00:00:00Z INFO api invalid date\n"
            "2026-10-01T25:09:00Z WARN db invalid time\n"
            "2026-10-01T09:09:00Z NOTLEVEL api bad level\n"
            "2026-10-01T09:09:00Z INFO bad/service invalid\n"
            "2026-10-01T09:09:00Z INFO api\n"
            "2026-10-01T09:10:00Z ERROR api embedded\0nul\n"
            "2026-10-01T09:11:00Z INFO api " + "x" * 66000 + "\n"
        ))
        self.assertEqual(result.returncode, 2)
        self.assertEqual(json.loads(result.stdout)["invalid"], 7)

    def test_message_text_not_in_output(self):
        result = self.run_cli("--json", data="2026-01-01T00:00:00Z INFO example sensitive-sample-message\n")
        self.assertEqual(result.returncode, 0)
        self.assertNotIn("sensitive-sample-message", result.stdout)

    def test_invalid_arguments(self):
        for args in (("--since", "yesterday"), ("--min-level", "BOGUS"), ("--service", "bad/name"),
                     ("does-not-exist.log",), ("one", "two")):
            with self.subTest(args=args):
                self.assertEqual(self.run_cli(*args).returncode, 1)

    def test_empty_and_plain_text(self):
        empty = self.run_cli("--json", data="")
        self.assertEqual(json.loads(empty.stdout)["matched"], 0)
        text = self.run_cli("examples/sample.log")
        self.assertIn("LOG SUMMARY", text.stdout)
        self.assertIn("BY SERVICE", text.stdout)

    def test_crlf_and_no_trailing_newline(self):
        result = self.run_cli("--json", data=(
            "2026-01-01T00:00:00Z DEBUG first started\r\n"
            "2026-01-01T00:00:01Z INFO second finished"
        ))
        self.assertEqual(json.loads(result.stdout)["matched"], 2)


if __name__ == "__main__":
    unittest.main()
