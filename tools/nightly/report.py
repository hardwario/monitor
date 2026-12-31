#!/usr/bin/env python3
"""Reports the last nightly run in one GitHub issue (plan/features/0082, ADR-0532).

    last run | open issue | action
    red      | no         | open it
    red      | yes        | comment
    green    | yes        | comment and close
    green    | no         | nothing

Green means that every job in --needs ended with "success"; everything else (failure, cancelled,
a timeout, skipped, an unreadable file) is red. The issue is found by its label.

The repository is public: the text has the commit, the link to the run, the names of the failed
jobs and at most 50 test names, never log text. Names come from files other jobs wrote and are
treated as hostile (see code()).

--results is the directory of the downloaded artifacts, one subdirectory per job leg, each with
`status` (the job status) and JUnit files *.xml. Any of it may be missing: a job that ran into its
time limit may have uploaded nothing.

Nothing is written to GitHub without --write. Environment: GH_TOKEN and GH_REPO for gh.
Python standard library only.
"""

import argparse
import json
import re
import subprocess
import sys
import xml.etree.ElementTree
from pathlib import Path

MAX_TESTS = 50
MAX_NAME_LENGTH = 200
TITLE = "Nightly tests are failing"


class GitHub:
    """The few gh calls; without `write` the changing ones are only printed."""

    def __init__(self, command, write):
        self._command = command
        self._write = write

    def _run(self, arguments, text=None):
        return subprocess.run([*self._command, *arguments], input=text, check=True,
                              stdout=subprocess.PIPE, encoding="utf-8").stdout

    def _change(self, arguments, text=None):
        if self._write:
            self._run(arguments, text)
        else:
            print(f"dry run: gh {' '.join(arguments)}")
            if text is not None:
                print(text)

    def open_issue(self, label):
        """The number of the oldest open issue with the label, or None."""
        issues = json.loads(self._run(["issue", "list", "--state", "open", "--label", label,
                                       "--limit", "100", "--json", "number"]))
        return min((issue["number"] for issue in issues), default=None)

    def create(self, label, body):
        # `gh issue create` fails for a label that does not exist; --force makes creating it
        # idempotent.
        self._change(["label", "create", label, "--force", "--color", "B60205",
                      "--description", "Reported by the nightly tests"])
        self._change(["issue", "create", "--title", TITLE, "--label", label, "--body-file", "-"],
                     body)

    def comment(self, number, body):
        self._change(["issue", "comment", str(number), "--body-file", "-"], body)

    def close(self, number):
        self._change(["issue", "close", str(number)])


def code(name):
    """`name` as a Markdown code span: nothing in it can end the span, mention anybody or start a
    new line. Only printable ASCII without the backtick is kept."""
    text = re.sub(r"[^ -_a-~]", "?", name).strip()
    if len(text) > MAX_NAME_LENGTH:
        text = text[:MAX_NAME_LENGTH] + "..."
    return f"`{text or '(no name)'}`"


def failed_tests(junit_file):
    """The names of the failed tests, None when the file is not readable JUnit."""
    try:
        root = xml.etree.ElementTree.parse(junit_file).getroot()
    except (OSError, ValueError, LookupError, xml.etree.ElementTree.ParseError):
        return None
    return [case.get("name", "") for case in root.iter("testcase")
            if case.find("failure") is not None or case.find("error") is not None]


def collect(needs, results):
    """The failed jobs (sorted names) and failed tests (sorted (test, leg) pairs)."""
    jobs = {name: need.get("result", "unknown") for name, need in needs.items()}
    failed_jobs = {f"{name}: {result}" for name, result in jobs.items() if result != "success"}
    tests = set()
    for directory in sorted(path for path in results.glob("*") if path.is_dir()):
        leg = directory.name.removeprefix("result-")
        try:
            status = (directory / "status").read_text(encoding="utf-8", errors="replace").strip()
        except OSError:
            status = "no status"
        if status != "success":
            failed_jobs.add(f"{leg}: {status}")
        for junit_file in sorted(directory.rglob("*.xml")):
            for test in failed_tests(junit_file) or []:
                tests.add((test, leg))
    return sorted(failed_jobs), sorted(tests)


def red_body(commit, run_url, failed_jobs, tests):
    lines = [f"The nightly tests failed on commit {commit}.", "", f"Run: {run_url}", "",
             "Failed jobs:", ""]
    lines += [f"- {code(job)}" for job in failed_jobs[:MAX_TESTS]]
    if tests:
        lines += ["", "Failed tests:", ""]
        lines += [f"- {code(test)} on {code(leg)}" for test, leg in tests[:MAX_TESTS]]
        if len(tests) > MAX_TESTS:
            lines.append(f"- and {len(tests) - MAX_TESTS} more")
    else:
        lines += ["", "No failed test was recorded; see the run."]
    return "\n".join(lines) + "\n"


def report(github, label, needs, results, commit, run_url):
    """Does the action of the table and returns its name."""
    # The results of the jobs decide, not the artifacts: those may be missing.
    green = bool(needs) and all(need.get("result") == "success" for need in needs.values())
    number = github.open_issue(label)
    if green:
        if number is None:
            return "nothing"
        github.comment(number, f"Green again on commit {commit}.\n\nRun: {run_url}\n")
        github.close(number)
        return "close"
    body = red_body(commit, run_url, *collect(needs, results))
    if number is None:
        github.create(label, body)
        return "open"
    github.comment(number, body)
    return "comment"


def main():
    parser = argparse.ArgumentParser(description="Report a nightly run in one GitHub issue.")
    parser.add_argument("--needs", required=True, help="toJSON(needs) of the reporting job")
    parser.add_argument("--results", type=Path, required=True)
    parser.add_argument("--commit", required=True)
    parser.add_argument("--run-url", required=True)
    parser.add_argument("--label", default="nightly")
    parser.add_argument("--write", action="store_true",
                        help="change the issue (default: print what would be done)")
    options = parser.parse_args()
    action = report(GitHub(["gh"], options.write), options.label, json.loads(options.needs),
                    options.results, options.commit, options.run_url)
    print(f"report: {action}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
