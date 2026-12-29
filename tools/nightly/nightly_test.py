#!/usr/bin/env python3
"""Tests of tools/nightly (plan/features/0082 A1), run by CTest as `nightly_tools`:

    python3 -I tools/nightly/nightly_test.py

The decision tables of gate.sh and report.py with a fake `gh` (GitHub is never contacted), the
messages gui-smoke.py looks for, and that nightly.yml uses the versions and actions of ci.yml.
gate.sh runs only on Linux in CI; its tests are skipped on Windows, where `bash` may be anything.
"""

import importlib.util
import json
import os
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


def load(name):
    spec = importlib.util.spec_from_file_location(name.replace("-", "_"), HERE / f"{name}.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


sys.dont_write_bytecode = True
report = load("report")
gui_smoke = load("gui-smoke")


@unittest.skipIf(sys.platform == "win32", "gate.sh runs on Linux")
class Gate(unittest.TestCase):
    def gate(self, runs, force="false", commit="c2", gh_exit=0):
        """`runs`: what `gh run list` prints (a list of (conclusion, commit), or raw text)."""
        if not isinstance(runs, str):
            runs = json.dumps([{"conclusion": c, "headSha": sha} for c, sha in runs])
        with tempfile.TemporaryDirectory() as directory:
            answer = Path(directory, "answer")
            answer.write_text(runs, encoding="utf-8")
            calls = Path(directory, "calls")
            gh = Path(directory, "gh")
            gh.write_text(f"#!/bin/sh\necho \"$@\" > '{calls}'\ncat '{answer}'\nexit {gh_exit}\n",
                          encoding="utf-8")
            gh.chmod(0o755)
            done = subprocess.run(["bash", str(HERE / "gate.sh"), "nightly.yml", commit, force],
                                  env={**os.environ, "HWIO_NIGHTLY_GH": str(gh)}, check=True,
                                  capture_output=True, encoding="utf-8")
            self.calls = calls.read_text(encoding="utf-8") if calls.exists() else ""
        return done.stdout

    def test_no_earlier_run(self):
        self.assertEqual(self.gate([]), "run=true\n")
        for part in ("--workflow nightly.yml", "--branch main", "--event schedule",
                     "--status completed"):
            self.assertIn(part, self.calls)

    def test_same_commit(self):
        self.assertEqual(self.gate([("success", "c2"), ("success", "c1")]), "run=false\n")
        self.assertEqual(self.gate([("failure", "c2")]), "run=false\n")

    def test_new_commit(self):
        self.assertEqual(self.gate([("success", "c1"), ("success", "c2")]), "run=true\n")

    def test_cancelled_runs_do_not_count(self):
        self.assertEqual(self.gate([("cancelled", "c2"), ("success", "c1")]), "run=true\n")
        self.assertEqual(self.gate([("cancelled", "c2")]), "run=true\n")
        self.assertEqual(self.gate([("cancelled", "c1"), ("failure", "c2")]), "run=false\n")

    def test_skipped_night_is_a_successful_run_of_the_same_commit(self):
        # c1 tested and red, then a skipped night (success, c1): c1 stays skipped, c2 runs.
        nights = [("success", "c1"), ("failure", "c1")]
        self.assertEqual(self.gate(nights, commit="c1"), "run=false\n")
        self.assertEqual(self.gate(nights, commit="c2"), "run=true\n")

    def test_in_doubt_it_runs(self):
        same = [("success", "c2")]
        self.assertEqual(self.gate(same, gh_exit=1), "run=true\n")
        self.assertEqual(self.gate("not JSON"), "run=true\n")
        self.assertEqual(self.gate(""), "run=true\n")
        self.assertEqual(self.gate("[{}]"), "run=true\n")

    def test_force(self):
        self.assertEqual(self.gate([("success", "c2")], force="true"), "run=true\n")
        self.assertEqual(self.calls, "")


class FakeGitHub(report.GitHub):
    """Records the changing calls as (arguments, text)."""

    def __init__(self, open_issues=(), write=True):
        super().__init__(["false"], write)
        self.open_issues = open_issues
        self.calls = []

    def _run(self, arguments, text=None):
        if arguments[:2] == ["issue", "list"]:
            return json.dumps([{"number": number} for number in self.open_issues])
        self.calls.append((arguments, text))
        return ""

    def commands(self):
        return [" ".join(arguments[:2]) for arguments, _ in self.calls]


GREEN = {name: {"result": "success", "outputs": {}} for name in ("gate", "stress", "ui")}
RED = {**GREEN, "stress": {"result": "failure", "outputs": {}}}


class Report(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.results = Path(directory.name)

    def leg(self, name, status="failure", junit=None):
        directory = self.results / f"result-{name}"
        directory.mkdir()
        (directory / "status").write_text(status + "\n", encoding="utf-8")
        if junit is not None:
            (directory / "nightly.xml").write_text(junit, encoding="utf-8")

    def junit(self, failed):
        from xml.sax.saxutils import quoteattr  # pylint: disable=import-outside-toplevel
        cases = "".join(f'<testcase name={quoteattr(name)} status="fail"><failure message="Failed"/>'
                        "<system-out>SECRET LOG</system-out></testcase>" for name in failed)
        return ('<?xml version="1.0" encoding="UTF-8"?><testsuite><testcase name="Good.One" '
                f'status="run"/><testcase name="Skipped.One"><skipped/></testcase>{cases}'
                "</testsuite>")

    def run_report(self, github, needs, results=None):
        return report.report(github, "nightly", needs, results or self.results, "c0ffee",
                             "https://example.com/run/1")

    # ---- the table ----

    def test_red_without_an_issue_opens_it(self):
        self.leg("stress-linux-asan", junit=self.junit(["Suite.Bad"]))
        self.leg("stress-linux-tsan", "success", self.junit([]))
        github = FakeGitHub()
        self.assertEqual(self.run_report(github, RED), "open")
        # The label may be missing in the repository: it is created first.
        self.assertEqual(github.commands(), ["label create", "issue create"])
        arguments, body = github.calls[1]
        self.assertIn(report.TITLE, arguments)
        self.assertEqual(arguments[arguments.index("--label") + 1], "nightly")
        for text in ("c0ffee", "https://example.com/run/1", "`stress: failure`",
                     "`stress-linux-asan: failure`", "`Suite.Bad` on `stress-linux-asan`"):
            self.assertIn(text, body)
        for text in ("Good.One", "Skipped.One", "SECRET", "tsan"):
            self.assertNotIn(text, body)

    def test_red_with_an_issue_comments(self):
        self.leg("stress-linux-asan", junit=self.junit(["Suite.Bad"]))
        github = FakeGitHub([12, 7])
        self.assertEqual(self.run_report(github, RED), "comment")
        self.assertEqual(github.commands(), ["issue comment"])
        self.assertEqual(github.calls[0][0][2], "7")
        self.assertIn("`Suite.Bad`", github.calls[0][1])

    def test_green_with_an_issue_closes_it(self):
        github = FakeGitHub([7])
        self.assertEqual(self.run_report(github, GREEN), "close")
        self.assertEqual(github.commands(), ["issue comment", "issue close"])
        self.assertIn("Green again", github.calls[0][1])

    def test_green_without_an_issue_does_nothing(self):
        github = FakeGitHub()
        self.assertEqual(self.run_report(github, GREEN), "nothing")
        self.assertEqual(github.calls, [])

    # ---- what is red ----

    def test_everything_but_success_is_red(self):
        for result in ("failure", "cancelled", "skipped", "timed_out", ""):
            with self.subTest(result):
                self.assertEqual(
                    self.run_report(FakeGitHub(), {**GREEN, "ui": {"result": result}}), "open")
        self.assertEqual(self.run_report(FakeGitHub(), {}), "open")

    def test_missing_results(self):
        # A job that ran into its limit: no artifact, or one without a JUnit file.
        github = FakeGitHub()
        missing = self.results / "nothing"
        self.assertEqual(
            self.run_report(github, {**GREEN, "soak": {"result": "cancelled"}}, missing), "open")
        self.assertIn("`soak: cancelled`", github.calls[1][1])
        self.assertIn("No failed test was recorded", github.calls[1][1])

        self.leg("soak", "cancelled")
        (self.results / "result-empty").mkdir()
        github = FakeGitHub()
        self.assertEqual(self.run_report(github, RED), "open")
        self.assertIn("`empty: no status`", github.calls[1][1])

    def test_unreadable_junit(self):
        self.leg("a", junit="<testsuite><testcase name='x'>")
        self.leg("b", junit="")
        self.leg("c", junit='<?xml version="1.0" encoding="no-such"?><a/>')
        self.assertEqual(self.run_report(FakeGitHub(), RED), "open")

    # ---- the text ----

    def test_hostile_name(self):
        name = "`@everyone`\n\n# Title <img src=x> [a](http://b) \u202e $(id) ${{ github }}"
        self.leg("a", junit=self.junit([name]))
        github = FakeGitHub()
        self.run_report(github, RED)
        lines = [line for line in github.calls[1][1].splitlines() if "everyone" in line]
        self.assertEqual(lines, ["- `?@everyone???# Title <img src=x> [a](http://b) ? $(id) "
                                 "${{ github }}` on `a`"])
        self.assertNotIn("\n# Title", github.calls[1][1])

    def test_code(self):
        self.assertEqual(report.code(""), "`(no name)`")
        self.assertEqual(report.code("a\r\nb`c"), "`a??b?c`")
        self.assertEqual(len(report.code("x" * 5000)), report.MAX_NAME_LENGTH + 5)

    def test_more_than_50_names(self):
        self.leg("a", junit=self.junit([f"Suite.Test{i:03}" for i in range(120)]))
        github = FakeGitHub()
        self.run_report(github, RED)
        body = github.calls[1][1]
        self.assertEqual(body.count("`Suite.Test"), 50)
        self.assertIn("- and 70 more", body)

    def test_dry_run_changes_nothing(self):
        for issues, needs in (([], RED), ([7], RED), ([7], GREEN)):
            github = FakeGitHub(issues, write=False)
            with open(os.devnull, "w", encoding="utf-8") as sink:
                stdout, sys.stdout = sys.stdout, sink
                try:
                    self.run_report(github, needs)
                finally:
                    sys.stdout = stdout
            self.assertEqual(github.calls, [])


class GuiSmoke(unittest.TestCase):
    def test_problems(self):
        prefix = "2026-12-28T19:23:00.000Z"
        good = [f"{prefix} [wrn] hwio.gui (0x1) No proxy", f"{prefix} [inf] qml (0x1) hello", ""]
        bad = [f"{prefix} [err] hwio.gui (0x1) The main window could not be created",
               f"{prefix} [crt] default (0x1) fatal",
               f"{prefix} [wrn] default (0x1) qrc:/qt/qml/HardwarioMonitor/qml/Main.qml:12:5: "
               "TypeError: Cannot read property 'x' of null",
               f"{prefix} [wrn] qml (0x1) console.warn",
               "==1==ERROR: AddressSanitizer: heap-use-after-free"]
        self.assertEqual(gui_smoke.problems("\n".join(good + bad)), bad)


class Workflow(unittest.TestCase):
    """nightly.yml repeats the versions and actions of ci.yml: they must stay the same."""

    @staticmethod
    def text(name):
        return (ROOT / ".github" / name).read_text(encoding="utf-8")

    def test_versions(self):
        ci = self.text("workflows/ci.yml")
        nightly = self.text("workflows/nightly.yml")
        for name in ("QT_VERSION", "AQT_VERSION", "LLVM_MAJOR", "LLVM_WINDOWS_VERSION",
                     "LLVM_WINDOWS_SHA256"):
            pattern = rf"^  {name}: .*$"
            self.assertEqual(re.findall(pattern, nightly, re.M), re.findall(pattern, ci, re.M))

    def test_actions(self):
        pattern = r"uses: ([\w-]+/[\w-]+)[\w/-]*@(\S+ # \S+)"
        known = set(re.findall(pattern, self.text("workflows/ci.yml") +
                               self.text("workflows/release.yml")))
        text = (self.text("workflows/nightly.yml") +
                self.text("actions/nightly-setup/action.yml"))
        used = re.findall(pattern, text)
        self.assertEqual(len(used), len(re.findall(r"uses: (?!\./)", text)))
        self.assertEqual(set(used) - known, set())


if __name__ == "__main__":
    unittest.main()
