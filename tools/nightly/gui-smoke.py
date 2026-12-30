#!/usr/bin/env python3
"""Starts the built hwio-monitor for a minute and ends it (plan/features/0082, job `ui`).

    tools/nightly/gui-smoke.py --build-dir build/linux-debug [--seconds 60]

The application gets new, empty settings and data directories, the fake J-Link library and the fake
Bluetooth scenario (a test-overrides build, i.e. a debug preset). The check fails when it ends
early, writes a QML error or a critical message, does not end within --quit-timeout seconds after
it was asked to (SIGTERM, on Windows WM_CLOSE), or ends with an exit code other than 0.

It never touches the application the user has running: the single-instance lock and its socket are
in the data directory, which is a temporary one, and only the started process is ever ended.
Linux does that with the XDG variables and macOS with CFFIXED_USER_HOME; before the real start a
`--self-test` run proves it by its log file. Windows has no such variable (its known folders
come from the system), so there the script refuses to run without --allow-real-profile, which is
for CI machines only.

QT_QPA_PLATFORM is passed on: `offscreen` needs no display, CI on Linux uses xvfb-run.
Python standard library only.
"""

import argparse
import os
import re
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
# On Windows qt_standard_project_setup() puts every executable and DLL into the build directory.
APPLICATIONS = ("app/gui/hwio-monitor", "hwio-monitor.exe",
                "app/gui/hwio-monitor.app/Contents/MacOS/hwio-monitor")
FAKE_LIBRARIES = ("tests/fake_jlink/libhwio_fake_jlink.so", "hwio_fake_jlink.dll",
                  "tests/fake_jlink/libhwio_fake_jlink.dylib")
# "<time> [<level>] <category> (<thread>) <message>" (libs/core/src/log.cpp)
LOG_LINE = re.compile(r"^\S+ \[(dbg|inf|wrn|err|crt)\] (\S+) \(\S+\) (.*)$")


def problems(output):
    """The lines of the application's log and stderr that make the check fail: critical and fatal
    messages, and QML warnings (Qt reports QML errors as warnings that name the .qml file)."""
    found = []
    for line in output.splitlines():
        match = LOG_LINE.match(line)
        if match is None:
            # Not from the application's log: Qt before the log exists, a sanitizer, the C library.
            if re.search(r"\.qml:\d+|ERROR: \w*Sanitizer|runtime error:", line):
                found.append(line)
            continue
        level, category, message = match.groups()
        if level in ("err", "crt") or (level == "wrn" and (
                re.search(r"\.qml:\d+", message) or category.startswith(("qml", "js", "qt.qml")))):
            found.append(line)
    return found


def existing(build_dir, candidates):
    for candidate in candidates:
        if (build_dir / candidate).is_file():
            return build_dir / candidate
    sys.exit(f"gui-smoke: none of {', '.join(candidates)} is in {build_dir}; build it first")


def isolated_environment(home, build_dir):
    environment = dict(os.environ)
    environment.update({
        "HOME": str(home),
        "CFFIXED_USER_HOME": str(home),
        "XDG_CONFIG_HOME": str(home / "config"),
        "XDG_DATA_HOME": str(home / "data"),
        "XDG_CACHE_HOME": str(home / "cache"),
        "XDG_STATE_HOME": str(home / "state"),
        "XDG_RUNTIME_DIR": str(home / "run"),
        # The name of the single-instance pipe on Windows contains the user name.
        "USERNAME": home.name,
        # Nothing of the user's desktop session (key ring, portals), nothing from the network.
        "DBUS_SESSION_BUS_ADDRESS": f"unix:path={home / 'no-bus'}",
        "HWIO_UPDATE_URL": "http://127.0.0.1:9/",
        "HWIO_CATALOG_URL": "http://127.0.0.1:9/",
        "HWIO_JLINK_LIBRARY": str(existing(build_dir, FAKE_LIBRARIES)),
        "HWIO_FAKE_JLINK_SCENARIO": str(
            ROOT / "tests/fake_jlink/scenarios/boot_output_after_reset.json"),
        "HWIO_FAKE_BLE_SCENARIO": str(ROOT / "tests/ble_scenarios/chester.json"),
    })
    # Its socket was in the replaced XDG_RUNTIME_DIR.
    environment.pop("WAYLAND_DISPLAY", None)
    return environment


def log_files(home, pid, real_profile):
    """The log files the process wrote. They matter: only fatal messages go to stderr."""
    directories = [home]
    if real_profile and sys.platform == "win32":
        directories.append(Path(os.environ["LOCALAPPDATA"], "HARDWARIO", "Monitor", "logs"))
    elif real_profile:
        directories.append(Path.home() / "Library/Application Support/HARDWARIO/Monitor/logs")
    return sorted(log for directory in directories if directory.is_dir()
                  for log in directory.rglob(f"gui-*-{pid}*.log")
                  if re.search(rf"-{pid}(\.part\d+)?\.log$", log.name))


def close_windows(pid):
    """Windows: WM_CLOSE to the visible top-level windows of the process, like a click on X."""
    import ctypes  # pylint: disable=import-outside-toplevel
    from ctypes import wintypes  # pylint: disable=import-outside-toplevel
    user32 = ctypes.WinDLL("user32", use_last_error=True)
    callback_type = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    user32.EnumWindows.argtypes = (callback_type, wintypes.LPARAM)
    user32.GetWindowThreadProcessId.argtypes = (wintypes.HWND, ctypes.POINTER(wintypes.DWORD))
    user32.IsWindowVisible.argtypes = (wintypes.HWND,)
    user32.PostMessageW.argtypes = (wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM)
    wm_close = 0x0010
    closed = []

    @callback_type
    def visit(window, _):
        owner = wintypes.DWORD()
        user32.GetWindowThreadProcessId(window, ctypes.byref(owner))
        if owner.value == pid and user32.IsWindowVisible(window):
            user32.PostMessageW(window, wm_close, 0, 0)
            closed.append(window)
        return True

    user32.EnumWindows(visit, 0)
    return len(closed)


def ask_to_quit(process):
    if sys.platform == "win32":
        if close_windows(process.pid) == 0:
            print("gui-smoke: the application has no visible window")
    else:
        process.terminate()


def run(app, environment, output_file, seconds, quit_timeout):
    """Starts, waits, ends. Returns the process id and the failures (without those of the output)."""
    with open(output_file, "wb") as output:
        process = subprocess.Popen([str(app)], env=environment, stdin=subprocess.DEVNULL,
                                   stdout=output, stderr=output)
        try:
            try:
                code = process.wait(timeout=seconds)
                return process.pid, [f"it ended by itself within {seconds} s, exit code {code}"]
            except subprocess.TimeoutExpired:
                pass
            ask_to_quit(process)
            asked = time.monotonic()
            try:
                code = process.wait(timeout=quit_timeout)
            except subprocess.TimeoutExpired:
                return process.pid, [f"it did not end within {quit_timeout} s after it was asked to"]
            print(f"gui-smoke: ended {time.monotonic() - asked:.1f} s after it was asked to")
            return process.pid, (
                [] if code == 0 else [f"exit code {code} after it was asked to end"])
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()


def main():
    parser = argparse.ArgumentParser(description="Start the built hwio-monitor and end it.")
    parser.add_argument("--build-dir", type=Path, required=True)
    parser.add_argument("--seconds", type=float, default=60)
    parser.add_argument("--quit-timeout", type=float, default=15)
    parser.add_argument("--allow-real-profile", action="store_true",
                        help="CI only: run also when the user's directories cannot be replaced")
    options = parser.parse_args()
    if sys.platform == "win32" and not options.allow_real_profile:
        sys.exit("gui-smoke: on Windows the application would use your own settings and data; "
                 "--allow-real-profile is for CI machines")

    build_dir = options.build_dir.resolve()
    app = existing(build_dir, APPLICATIONS)
    # A short path: the single-instance socket is in it (about 100 bytes at most). Windows keeps
    # log files open for a moment, hence ignore_cleanup_errors.
    with tempfile.TemporaryDirectory(prefix="hwio-smoke-", dir=None if os.name == "nt" else "/tmp",
                                     ignore_cleanup_errors=True) as directory:
        home = Path(directory).resolve()
        (home / "run").mkdir(mode=0o700)
        environment = isolated_environment(home, build_dir)

        self_test = subprocess.run([str(app), "--self-test"], env=environment, check=False,
                                   stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                   stderr=subprocess.STDOUT, timeout=120)
        if self_test.returncode != 0:
            print(self_test.stdout.decode("utf-8", errors="replace"))
            sys.exit(f"gui-smoke: FAILED: --self-test ended with {self_test.returncode}")
        if not any(home.rglob("gui-*.log")):
            if not options.allow_real_profile:
                sys.exit("gui-smoke: FAILED: the application does not use the temporary "
                         "directories; not started, it would use your own")
            print("gui-smoke: the application uses the real user directories")

        output_file = home / "output.txt"
        pid, failures = run(app, environment, output_file, options.seconds, options.quit_timeout)
        logs = log_files(home, pid, options.allow_real_profile)
        if not logs:
            failures.append("its log file was not found, so its messages could not be checked")
        text = "\n".join(file.read_text(encoding="utf-8", errors="replace")
                         for file in [output_file, *logs])
        failures += [f"message: {line}" for line in problems(text)]
        if failures:
            print("---- output and log of hwio-monitor (last 200 lines) ----")
            print("\n".join(text.splitlines()[-200:]))
            print("----")
            for failure in failures:
                print(f"gui-smoke: FAILED: {failure}")
            return 1
    print(f"gui-smoke: OK ({options.seconds:.0f} s)")
    return 0


if __name__ == "__main__":
    # The runner's console on Windows is not UTF-8.
    sys.stdout.reconfigure(errors="replace")
    sys.exit(main())
