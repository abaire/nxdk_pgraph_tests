#!/usr/bin/env python3
"""Runs a subset of nxdk_pgraph_tests on an XBDM-enabled XBOX (or xemu) and fetches the results.

The staged XBE directory from a CMake build is pushed to the target via the `xbdm` (xbdm_gdb_bridge) binary along with a
generated runtime config that enables autorun for just the requested suites/tests. The XBE is then launched with the
debugger attached so that DbgPrint output can be monitored to detect completion, after which the output directory is
fetched and everything created on the target is removed.

Examples:
    utils/run_on_xbox.py "Lighting spotlight"
    utils/run_on_xbox.py "Lighting spotlight::AttenSpotEdge_C0" "Fog exceptional value" --xbox 192.168.1.10
"""

from __future__ import annotations

import argparse
import datetime
import json
import logging
import os
import queue
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path
from typing import Callable

_REPO_ROOT = Path(__file__).resolve().parent.parent
_DEFAULT_XBOX = os.environ.get("XBDM_XBOX_ADDRESS", "localhost:1731")
_DEFAULT_RUNTIME_CONFIG_PATH = "e:/nxdk_pgraph_tests/nxdk_pgraph_tests_config.json"
_CONFIG_FILENAME = "nxdk_pgraph_tests_config.json"
# FATX filenames are limited to 42 characters.
_BACKUP_SUFFIX = ".rox_bak"

_SUCCESS_SENTINEL = "Test loop completed normally"
_PROGRESS_LOG_COMPLETE = "Testing completed normally"
_PROGRESS_LOG_FILENAME = "pgraph_progress_log.txt"
_FAILURE_SENTINELS = ("ASSERT FAILED",)
_REBOOT_PATTERN = re.compile(r"Execution state changed: rebooting")
_PROGRESS_LOG_PATTERN = re.compile(r"Opening log file at (\S+)")
_DEBUGSTR_PATTERN = re.compile(r"DebugStr: thread_id: \d+ text: (.*)")
_STATE_PATTERN = re.compile(r"State changed: (.*)")

logger = logging.getLogger(__name__)


class XBDM:
    def __init__(self, binary: str, address: str) -> None:
        self.binary = binary
        self.address = address

    def command_line(self, *commands: str, interactive: bool = False) -> list[str]:
        cmd = [self.binary, self.address]
        if interactive:
            cmd.append("-s")
        cmd.append("--")
        for i, command in enumerate(commands):
            if i:
                cmd.append("&&")
            cmd.extend(_split_command(command))
        return cmd

    def run(self, *commands: str, check: bool = True, timeout: float = 600) -> subprocess.CompletedProcess[str]:
        cmd = self.command_line(*commands)
        logger.debug("$ %s", _format_command(cmd))
        result = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout, check=False)
        if result.stdout or result.stderr:
            logger.debug("%s", (result.stdout + result.stderr).rstrip())
        if check and (result.returncode or _looks_like_error(result.stdout + result.stderr)):
            msg = f"xbdm command failed ({result.returncode}): {_format_command(cmd)}\n{result.stdout}{result.stderr}"
            raise RuntimeError(msg)
        return result

    def exists(self, path: str) -> bool:
        # `getfileattr` reports success for missing paths; `ls` returns 402 for them and 414 for plain files.
        result = self.run(f"ls {_quote(path)}", check=False)
        output = result.stdout + result.stderr
        if " 402 " in output:
            return False
        if _looks_like_error(output) and " 414 " not in output:
            msg = f"Failed to check existence of {path}:\n{output}"
            raise RuntimeError(msg)
        return True

    def read_file(self, path: str, tmpdir: str) -> str | None:
        """Returns the contents of a file on the target, or None if it cannot be read."""
        local = Path(tmpdir) / "fetched_file"
        local.unlink(missing_ok=True)
        try:
            self.run(f"getfile {_quote(path)} {_quote(str(local))}", check=False, timeout=30)
        except subprocess.TimeoutExpired:
            return None
        if not local.is_file():
            return None
        return local.read_text(encoding="utf-8", errors="replace")

    def is_responsive(self) -> bool:
        try:
            result = self.run("dmversion", check=False, timeout=15)
        except subprocess.TimeoutExpired:
            return False
        return result.returncode == 0 and not _looks_like_error(result.stdout + result.stderr)

    def wait_until_responsive(self, timeout: float) -> bool:
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if self.is_responsive():
                return True
            time.sleep(2)
        return False


def _split_command(command: str) -> list[str]:
    """Splits a command on spaces, honoring double quotes (Windows paths must not be shlex-escaped)."""
    return [m.group(1) if m.group(1) is not None else m.group(2) for m in re.finditer(r'"([^"]*)"|(\S+)', command)]


def _quote(path: str) -> str:
    return f'"{path}"'


def _format_command(cmd: list[str]) -> str:
    return " ".join(f'"{c}"' if " " in c else c for c in cmd)


_XBDM_STATUS_ERROR = re.compile(r"^\S[^:\n]*: [45]\d\d\b", re.MULTILINE)
# xbdm_gdb_bridge logs this on every disconnect; it is not an error.
_BENIGN_LOG = "ST_XboxIface select failed"


def _looks_like_error(output: str) -> bool:
    if _XBDM_STATUS_ERROR.search(output):
        return True
    return any("error" in line and _BENIGN_LOG not in line for line in output.splitlines())


def _xbox_path(*parts: str) -> str:
    return "\\".join(p.replace("/", "\\").rstrip("\\") for p in parts)


def _normalize_xbox_path(path: str) -> str:
    return path.replace("/", "\\").rstrip("\\").lower()


# The debug dashboard mounts `\Device\Harddisk0\Partition1\<devkit_dir>` as `E:`, while the nxdk mounts the partition root.
def _xbdm_to_xbe_path(xbdm_path: str, devkit_dir: str) -> str:
    drive, _, rest = _xbox_path(xbdm_path).partition("\\")
    if drive.lower() != "e:" or not devkit_dir:
        return _xbox_path(xbdm_path)
    return _xbox_path(drive, devkit_dir, rest)


def _xbe_to_xbdm_path(xbe_path: str, devkit_dir: str) -> str | None:
    """Returns the XBDM path for a path as seen by the XBE, or None if XBDM cannot access it."""
    path = _xbox_path(xbe_path)
    if not devkit_dir:
        return path
    prefix = _xbox_path("e:", devkit_dir) + "\\"
    if not path.lower().startswith(prefix.lower()):
        return None
    return _xbox_path("e:", path[len(prefix) :])


def _echo_interesting_line(line: str) -> None:
    match = _DEBUGSTR_PATTERN.search(line)
    if match:
        text = match.group(1)
        if not text.startswith("VX: ") and "was linked with" not in text:
            logger.info("  [xbox] %s", text)
        return
    match = _STATE_PATTERN.search(line)
    if match:
        logger.info("  [xbdm] %s", match.group(1))


def _read_cmake_cache_value(build_dir: Path, key: str) -> str | None:
    cache = build_dir / "CMakeCache.txt"
    if not cache.is_file():
        return None
    prefix = f"{key}:"
    for line in cache.read_text(encoding="utf-8", errors="replace").splitlines():
        if line.startswith(prefix):
            return line.split("=", 1)[1]
    return None


def build_config(tests: list[str], output_directory: str, base_settings: dict | None) -> dict:
    test_suites: dict[str, dict] = {}
    for name in tests:
        suite, sep, test = name.partition("::")
        entry = test_suites.setdefault(suite, {})
        if sep:
            entry[test] = {"skipped": False}
        else:
            entry["skipped"] = False

    settings = dict(base_settings or {})
    settings.update(
        {
            "disable_autorun": False,
            "enable_autorun_immediately": True,
            "enable_shutdown_on_completion": False,
            "skip_tests_by_default": True,
            "enable_progress_log": True,
            "enable_pgraph_region_diff": settings.get("enable_pgraph_region_diff", False),
            "delay_milliseconds_before_exit": 0,
            "delay_milliseconds_between_tests": settings.get("delay_milliseconds_between_tests", 0),
            "output_directory_path": output_directory.replace("\\", "/"),
        }
    )
    network = dict(settings.get("network") or {})
    network["enable"] = False
    settings["network"] = network

    return {"settings": settings, "test_suites": test_suites}


class OutputMonitor:
    """Watches for test completion via the attached `xbdm` shell's debug output and the on-target progress log.

    Notification connections are made by the XBOX back to the host. Under xemu, the reconnect after the reboot into the
    XBE does not always arrive (possibly due to xemu's NAT), in which case no DbgPrint output is received at all, so the
    progress log is also polled as a fallback.
    """

    def __init__(
        self,
        process: subprocess.Popen[str],
        log_file,
        expected_output_dir: str,
        fetch_progress_log: Callable[[], str | None],
        poll_interval: float = 5,
    ) -> None:
        self._process = process
        self._log_file = log_file
        self._expected_output_dir = _normalize_xbox_path(expected_output_dir)
        self._fetch_progress_log = fetch_progress_log
        self._poll_interval = poll_interval
        self._lines: queue.Queue[str | None] = queue.Queue()
        self._thread = threading.Thread(target=self._pump, daemon=True)
        self._thread.start()

    def _pump(self) -> None:
        if self._process.stdout is None:
            msg = "OutputMonitor requires a process with a stdout pipe"
            raise ValueError(msg)
        for line in self._process.stdout:
            self._lines.put(line)
        self._lines.put(None)

    def wait(self, idle_timeout: float, settle_seconds: float) -> str:
        """Returns "success", "failure", "config_ignored", "exited", or "timeout".

        The timeout is measured from the last sign of progress, so long runs are fine as long as tests advance.
        """
        deadline = time.monotonic() + idle_timeout
        next_poll = time.monotonic() + self._poll_interval
        progress_log = ""
        result = None
        settle_deadline = None
        process_exited = False
        while True:
            now = time.monotonic()
            if settle_deadline is not None and now >= settle_deadline:
                return result
            if now >= deadline:
                return result or "timeout"

            if now >= next_poll:
                next_poll = now + self._poll_interval
                log = self._fetch_progress_log()
                if log is not None and log != progress_log:
                    progress_log = log
                    deadline = time.monotonic() + idle_timeout
                    if result is None and _PROGRESS_LOG_COMPLETE in log:
                        return "success"

            if process_exited:
                time.sleep(max(0.0, min(next_poll, deadline) - time.monotonic()))
                continue

            limits = [deadline, next_poll] + ([settle_deadline] if settle_deadline else [])
            try:
                line = self._lines.get(timeout=max(0.1, min(limits) - time.monotonic()))
            except queue.Empty:
                continue
            if line is None:
                if result:
                    return result
                logger.warning("xbdm exited unexpectedly; falling back to polling the progress log")
                process_exited = True
                continue
            if _DEBUGSTR_PATTERN.search(line):
                deadline = time.monotonic() + idle_timeout

            self._log_file.write(line)
            self._log_file.flush()
            _echo_interesting_line(line)

            log_path = _PROGRESS_LOG_PATTERN.search(line)
            if log_path:
                actual_dir = _normalize_xbox_path(log_path.group(1).rsplit("\\", 1)[0])
                if actual_dir != self._expected_output_dir:
                    logger.error(
                        "The XBE is writing output to %s, expected %s. A config file at the XBE's RUNTIME_CONFIG_PATH "
                        "is likely overriding the generated one.",
                        actual_dir,
                        self._expected_output_dir,
                    )
                    return "config_ignored"

            if result is None:
                if _SUCCESS_SENTINEL in line:
                    result = "success"
                elif any(s in line for s in _FAILURE_SENTINELS):
                    result = "failure"
                if result:
                    settle_deadline = time.monotonic() + settle_seconds
            elif result == "success" and _REBOOT_PATTERN.search(line):
                return result


class _Formatter(logging.Formatter):
    """Prints informational messages bare and prefixes everything else with its level."""

    def format(self, record: logging.LogRecord) -> str:
        message = super().format(record)
        if record.levelno == logging.INFO:
            return message
        return f"{record.levelname}: {message}"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("tests", nargs="+", help='Test suites ("Suite") or individual tests ("Suite::Test") to run.')
    parser.add_argument("--xbox", default=_DEFAULT_XBOX, help="XBDM address (default: %(default)s).")
    parser.add_argument("--xbdm", default=shutil.which("xbdm") or "xbdm", help="Path to the xbdm_gdb_bridge binary.")
    parser.add_argument(
        "--build-dir",
        type=Path,
        default=_REPO_ROOT / "cmake-build-release",
        help="CMake build directory containing src/xbe/xbe_file (default: %(default)s).",
    )
    parser.add_argument(
        "--remote-dir",
        default=r"e:\nxdk_pgraph_tests_run_on_xbox",
        help="XBDM path of a scratch directory used for the XBE and test output (default: %(default)s).",
    )
    parser.add_argument(
        "--devkit-dir",
        default="DEVKIT",
        help="Directory on Partition1 that the debug dashboard mounts as E: (default: %(default)s). Pass an empty "
        "string if XBDM's E: is the partition root.",
    )
    parser.add_argument(
        "--results-dir",
        type=Path,
        help="Local directory into which results are fetched (default: results/run_on_xbox/<timestamp>).",
    )
    parser.add_argument(
        "--timeout",
        type=float,
        default=120,
        help="Seconds without any debug output from the XBE before the run is considered hung (default: %(default)s).",
    )
    parser.add_argument(
        "--keep-xbe", action="store_true", help="Leave the XBE on the target to speed up subsequent runs."
    )
    parser.add_argument("-v", "--verbose", action="store_true", help="Log xbdm invocations.")
    args = parser.parse_args()

    handler = logging.StreamHandler(sys.stdout)
    handler.setFormatter(_Formatter())
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.INFO, handlers=[handler])

    xbe_dir = args.build_dir / "src" / "xbe" / "xbe_file"
    if not (xbe_dir / "default.xbe").is_file():
        logger.error("No staged XBE found at %s. Build the project first.", xbe_dir)
        return 1

    timestamp = datetime.datetime.now(tz=datetime.timezone.utc).astimezone().strftime("%Y%m%d_%H%M%S")
    results_dir = args.results_dir or (_REPO_ROOT / "results" / "run_on_xbox" / timestamp)

    remote_root = args.remote_dir.rstrip("\\")
    remote_xbe_dir = _xbox_path(remote_root, "xbe")
    remote_xbe = _xbox_path(remote_xbe_dir, "default.xbe")
    remote_output_dir = _xbox_path(remote_root, f"output_{timestamp}")
    xbe_output_dir = _xbdm_to_xbe_path(remote_output_dir, args.devkit_dir)
    # The XBE prefers its compiled-in RUNTIME_CONFIG_PATH over the config next to the XBE. If XBDM can reach that path,
    # any existing file there is moved aside for the run; otherwise the progress log path is used to detect it.
    runtime_config_path = _xbe_to_xbdm_path(
        _read_cmake_cache_value(args.build_dir, "RUNTIME_CONFIG_PATH") or _DEFAULT_RUNTIME_CONFIG_PATH,
        args.devkit_dir,
    )
    runtime_config_backup = runtime_config_path + _BACKUP_SUFFIX if runtime_config_path else None

    base_settings = None
    local_config = xbe_dir / _CONFIG_FILENAME
    if local_config.is_file():
        with open(local_config, encoding="utf-8") as infile:
            base_settings = json.load(infile).get("settings")
    config = build_config(args.tests, xbe_output_dir, base_settings)

    xbdm = XBDM(args.xbdm, args.xbox)
    if not xbdm.is_responsive():
        logger.error("XBDM at %s is not responding.", args.xbox)
        return 1

    moved_runtime_config = False
    outcome = "error"
    results_dir.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmpdir:
        config_file = Path(tmpdir) / _CONFIG_FILENAME
        config_file.write_text(json.dumps(config, indent=2, sort_keys=True), encoding="utf-8")
        shutil.copy(config_file, results_dir / _CONFIG_FILENAME)

        try:
            if runtime_config_path and runtime_config_backup:
                if xbdm.exists(runtime_config_backup):
                    msg = (
                        f"{runtime_config_backup} already exists on the target, likely from an interrupted run. "
                        f"Restore or delete it before continuing."
                    )
                    raise RuntimeError(msg)
                if xbdm.exists(runtime_config_path):
                    logger.info("Temporarily moving %s aside", runtime_config_path)
                    xbdm.run(f"mv {_quote(runtime_config_path)} {_quote(runtime_config_backup)}")
                    moved_runtime_config = True

            logger.info("Deploying %s to %s", xbe_dir, remote_xbe_dir)
            xbdm.run(f"mkdir {_quote(remote_root)}", check=False)
            xbdm.run(f"mkdir {_quote(remote_xbe_dir)}", check=False)
            xbdm.run(f"%syncdir {_quote(str(xbe_dir))} {_quote(remote_xbe_dir)}")
            xbdm.run(f"putfile {_quote(str(config_file))} {_quote(_xbox_path(remote_xbe_dir, _CONFIG_FILENAME))} -f")

            logger.info("Launching %s", remote_xbe)
            with open(results_dir / "xbdm_output.log", "w", encoding="utf-8") as log_file:
                process = subprocess.Popen(
                    xbdm.command_line(f"/run {_quote(remote_xbe)}", interactive=True),
                    stdin=subprocess.PIPE,
                    stdout=subprocess.PIPE,
                    stderr=subprocess.STDOUT,
                    text=True,
                    bufsize=1,
                )
                try:
                    monitor = OutputMonitor(
                        process,
                        log_file,
                        xbe_output_dir,
                        lambda: xbdm.read_file(_xbox_path(remote_output_dir, _PROGRESS_LOG_FILENAME), tmpdir),
                    )
                    outcome = monitor.wait(args.timeout, settle_seconds=5)
                finally:
                    _stop_process(process)

            logger.info("Run finished: %s", outcome)
            if not xbdm.wait_until_responsive(120):
                msg = "XBDM did not come back after the test run."
                raise RuntimeError(msg)
            if outcome != "success":
                # The XBE hangs after an assert or timeout; reboot so that cleanup is not racing it.
                logger.info("Rebooting target")
                xbdm.run("reboot warm", check=False)
                time.sleep(5)
                if not xbdm.wait_until_responsive(120):
                    msg = "XBDM did not come back after reboot."
                    raise RuntimeError(msg)

            if xbdm.exists(remote_output_dir):
                logger.info("Fetching %s -> %s", remote_output_dir, results_dir)
                xbdm.run(f"getfile {_quote(remote_output_dir)} {_quote(str(results_dir))}")
            else:
                logger.error(
                    "No output directory found at %s. If the XBE ran, a config file at its RUNTIME_CONFIG_PATH may "
                    "have overridden the generated config.",
                    remote_output_dir,
                )
        finally:
            _cleanup(xbdm, remote_output_dir, remote_root, remote_xbe_dir, keep_xbe=args.keep_xbe)
            if moved_runtime_config and runtime_config_path and runtime_config_backup:
                xbdm.run(f"mv {_quote(runtime_config_backup)} {_quote(runtime_config_path)}", check=False)
                if xbdm.exists(runtime_config_backup):
                    logger.warning("Failed to restore %s from %s", runtime_config_path, runtime_config_backup)

    logger.info("Results: %s", results_dir)
    return 0 if outcome == "success" else 2


def _stop_process(process: subprocess.Popen[str]) -> None:
    if process.poll() is not None:
        return
    if process.stdin is None:
        process.kill()
        process.wait()
        return
    try:
        process.stdin.write("quit\n")
        process.stdin.flush()
        process.wait(timeout=10)
    except (OSError, subprocess.TimeoutExpired):
        process.kill()
        process.wait()


def _cleanup(xbdm: XBDM, remote_output_dir: str, remote_root: str, remote_xbe_dir: str, *, keep_xbe: bool) -> None:
    try:
        if not xbdm.wait_until_responsive(60):
            logger.warning("XBDM unresponsive, skipping cleanup")
            return
        xbdm.run(f"rm {_quote(remote_output_dir)} -r", check=False)
        if not keep_xbe:
            xbdm.run(f"rm {_quote(remote_xbe_dir)} -r", check=False)
            xbdm.run(f"rm {_quote(remote_root)} -r", check=False)
    except (RuntimeError, subprocess.TimeoutExpired) as err:
        logger.warning("Cleanup failed: %s", err)


if __name__ == "__main__":
    sys.exit(main())
