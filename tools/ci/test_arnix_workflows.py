# SPDX-License-Identifier: GPL-3.0-or-later
"""Arnix: a job output that a merge of Lichii's workflows renames or drops reads as empty, so the
job behind it is skipped without a word. That is how a release once went on without its APK."""

import re
import unittest
from pathlib import Path

try:
    import yaml
except ImportError:
    raise unittest.SkipTest("PyYAML is not installed") from None

WORKFLOWS = Path(__file__).resolve().parents[2] / ".github/workflows"


class WorkflowTest(unittest.TestCase):
    def test_every_output_that_is_read_exists(self):
        for file in sorted(WORKFLOWS.glob("*.yml")):
            jobs = yaml.safe_load(file.read_text(encoding="utf-8"))["jobs"]
            for name, job in jobs.items():
                needs = job.get("needs", [])
                needs = [needs] if isinstance(needs, str) else needs
                read = set(re.findall(r"needs\.([\w-]+)\.outputs\.([\w-]+)", yaml.safe_dump(job)))
                for needed, output in read:
                    with self.subTest(workflow=file.name, job=name, output=output):
                        self.assertIn(needed, needs)
                        if "uses" not in jobs[needed]:
                            self.assertIn(output, jobs[needed].get("outputs", {}))

    def test_a_release_builds_the_apk(self):
        jobs = yaml.safe_load((WORKFLOWS / "release-binaries.yml").read_text(encoding="utf-8"))["jobs"]
        self.assertIn("arnix-android.yml", jobs["android"]["uses"])
        self.assertIn("android", jobs["release"]["needs"])


if __name__ == "__main__":
    unittest.main()
