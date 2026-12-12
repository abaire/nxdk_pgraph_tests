#!/usr/bin/env python3
"""Runs a subset of nxdk_pgraph_tests on an XBDM-enabled XBOX (or xemu) and fetches the results.

The staged XBE directory from a CMake build is pushed to the target via the `xbdm` (xbdm_gdb_bridge) binary along with a
generated runtime config that enables autorun for just the requested suites/tests. The XBE is then launched with the
debugger attached so that DbgPrint output can be monitored to detect completion, after which the output directory is
fetched and everything created on the target is removed.

Exit codes:
    0 - All requested tests ran to completion.
    1 - Setup or communication failure (e.g., XBDM unreachable, invalid arguments).
    2 - The run failed: assertion, exception, hang, early exit, or a requested test/suite did not run.
    130 - Interrupted.

Examples:
    utils/run_on_xbox.py "Lighting spotlight"
    utils/run_on_xbox.py "Lighting spotlight::AttenSpotEdge_C0" "Fog exceptional value" --xbox 192.168.1.10
"""

from __future__ import annotations

import argparse
import contextlib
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
from dataclasses import dataclass
from pathlib import Path
from typing import TYPE_CHECKING, Any

if TYPE_CHECKING:
    from collections.abc import Callable, Sequence
    from typing import TextIO

_REPO_ROOT = Path(__file__).resolve().parent.parent
_DEFAULT_XBOX = os.environ.get("XBDM_XBOX_ADDRESS", "localhost:1731")
_DEFAULT_RUNTIME_CONFIG_PATH = "e:/nxdk_pgraph_tests/nxdk_pgraph_tests_config.json"
_CONFIG_FILENAME = "nxdk_pgraph_tests_config.json"
# FATX filenames are limited to 42 characters.
_BACKUP_SUFFIX = ".rox_bak"
_TRUTHY_CMAKE_VALUES = {"1", "ON", "TRUE", "YES", "Y"}

_SUCCESS_SENTINEL = "Test loop completed normally"
_PROGRESS_LOG_COMPLETE = "Testing completed normally"
_PROGRESS_LOG_FILENAME = "pgraph_progress_log.txt"
_FAILURE_SENTINELS = ("ASSERT FAILED",)
_PROGRESS_LOG_PATTERN = re.compile(r"Opening log file at (.+)")
_DEBUGSTR_PATTERN = re.compile(r"DebugStr: thread_id: \d+ text: (.*)")
_STATE_PATTERN = re.compile(r"State changed: (.*)", re.IGNORECASE)
_IMAGE_LOADED_PATTERN = re.compile(r"Xbox image loaded: (.+)")
_EXCEPTION_PATTERN = re.compile(r"Received exception: (.*)")
_STARTING_TEST_PATTERN = re.compile(r"^Starting (?:\[\d+/\d+\] )?(.+?)::(.+?)\s*$", re.MULTILINE)

# XBDM responses are echoed as "<command>: <status code> <message>". Directory listing entries are indented.
_XBDM_ERROR_STATUS = re.compile(r"^[a-z%/][a-z0-9_%/]*: [45]\d\d\b", re.MULTILINE)
# Errors logged by xbdm_gdb_bridge itself, e.g. `src/rdcp/xbdm_transport.cpp:25  (02) error > XBDM connect failed 61`.
_BRIDGE_ERROR = re.compile(r"^\S+\.\w+:\d+ +\(\d+\) +(?:\x1b\[[0-9;]*m)?error\b", re.MULTILINE | re.IGNORECASE)
# Logged by xbdm_gdb_bridge on every disconnect; it is not an error.
_BENIGN_BRIDGE_ERROR = "ST_XboxIface select failed"

logger = logging.getLogger(__name__)


class XBDMError(RuntimeError):
    """Raised when an XBDM command fails."""


class XBDM:
    def __init__(self, binary: str, address: str) -> None:
        self.binary = binary
        self.address = address

    def command_line(self, argv: Sequence[str], *, interactive: bool = False) -> list[str]:
        cmd = [self.binary, self.address]
        if interactive:
            cmd.append("-s")
        cmd.append("--")
        cmd.extend(_quote_arg(arg) for arg in argv)
        return cmd

    def run(self, *argv: str, check: bool = True, timeout: float = 600) -> str:
        """Runs a single xbdm command and returns its combined output."""
        cmd = self.command_line(argv)
        logger.debug("$ %s", _format_command(cmd))
        result = subprocess.run(
            cmd, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=timeout, check=False
        )
        output = result.stdout + result.stderr
        if output:
            logger.debug("%s", output.rstrip())
        if check and (result.returncode or _looks_like_error(output)):
            msg = f"xbdm command failed ({result.returncode}): {_format_command(cmd)}\n{output}"
            raise XBDMError(msg)
        return output

    def exists(self, path: str) -> bool:
        # `getfileattr` reports success for missing paths; `ls` returns 402 for them and 414 for plain files.
        output = self.run("ls", path, check=False)
        if re.search(r"^dirlist: 402\b", output, re.MULTILINE):
            return False
        if re.search(r"^dirlist: 414\b", output, re.MULTILINE):
            return True
        if _looks_like_error(output):
            msg = f"Failed to check existence of {path}:\n{output}"
            raise XBDMError(msg)
        return True

    def mkdir(self, path: str) -> bool:
        """Creates a directory, returning True if it was created and False if it already existed."""
        output = self.run("mkdir", path, check=False)
        if re.search(r"^mkdir: 410\b", output, re.MULTILINE):
            return False
        if _looks_like_error(output):
            msg = f"Failed to create {path}:\n{output}"
            raise XBDMError(msg)
        return True

    def read_file(self, path: str, tmpdir: str) -> str | None:
        """Returns the contents of a file on the target, or None if it cannot be read."""
        local = Path(tmpdir) / "fetched_file"
        local.unlink(missing_ok=True)
        try:
            self.run("getfile", path, str(local), check=False, timeout=30)
        except subprocess.TimeoutExpired:
            return None
        if not local.is_file():
            return None
        return local.read_text(encoding="utf-8", errors="replace")

    def running_xbe(self) -> str | None:
        """Returns the path of the running XBE ("" for the dashboard), or None if XBDM is unresponsive."""
        try:
            output = self.run("xbeinfo", check=False, timeout=15)
        except subprocess.TimeoutExpired:
            return None
        # e.g. `Name: E:\scratch\xbe\default.xbe checksum 00000000`. The dashboard reports `xbeinfo: 402 file not found`.
        match = re.search(r"^Name: (.+?) checksum ", output, re.MULTILINE)
        if match:
            return match.group(1)
        if re.search(r"^xbeinfo: 402\b", output, re.MULTILINE):
            return ""
        return None

    def is_responsive(self) -> bool:
        try:
            output = self.run("dmversion", check=False, timeout=15)
        except subprocess.TimeoutExpired:
            return False
        return not _looks_like_error(output)

    def wait_until_responsive(self, timeout: float) -> bool:
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if self.is_responsive():
                return True
            time.sleep(2)
        return False

    def reboot(self) -> bool:
        """Warm reboots the target into the dashboard and waits for XBDM to return."""
        logger.info("Rebooting target")
        with contextlib.suppress(subprocess.TimeoutExpired):
            self.run("reboot", "warm", check=False)
        time.sleep(5)
        return self.wait_until_responsive(120)


def _quote_arg(arg: str) -> str:
    """Quotes an argument for xbdm, which joins its arguments and re-tokenizes them on whitespace."""
    if '"' in arg:
        msg = f"xbdm arguments may not contain double quotes: {arg!r}"
        raise ValueError(msg)
    if re.search(r"\s", arg):
        return f'"{arg}"'
    return arg


def _format_command(cmd: Sequence[str]) -> str:
    # Arguments are already quoted for xbdm by `XBDM.command_line`.
    return " ".join(cmd)


def _looks_like_error(output: str) -> bool:
    if _XBDM_ERROR_STATUS.search(output):
        return True
    return any(_BRIDGE_ERROR.search(line) and _BENIGN_BRIDGE_ERROR not in line for line in output.splitlines())


def _xbox_path(*parts: str) -> str:
    """Joins path components using backslashes, dropping redundant separators."""
    segments = [seg for part in parts for seg in part.replace("/", "\\").split("\\") if seg]
    return "\\".join(segments)


def _normalize_xbox_path(path: str) -> str:
    return _xbox_path(path).lower()


def _is_drive_root(path: str) -> bool:
    return re.fullmatch(r"[a-zA-Z]:", _xbox_path(path)) is not None


# The debug dashboard mounts `\Device\Harddisk0\Partition1\<devkit_dir>` as `E:`, while the nxdk mounts the partition root.
def _xbdm_to_xbe_path(xbdm_path: str, devkit_dir: str) -> str:
    drive, _, rest = _xbox_path(xbdm_path).partition("\\")
    if drive.lower() != "e:" or not _xbox_path(devkit_dir):
        return _xbox_path(xbdm_path)
    return _xbox_path(drive, devkit_dir, rest)


def _xbe_to_xbdm_path(xbe_path: str, devkit_dir: str) -> str | None:
    """Returns the XBDM path for a path as seen by the XBE, or None if XBDM cannot access it."""
    path = _xbox_path(xbe_path)
    devkit_dir = _xbox_path(devkit_dir)
    drive, _, rest = path.partition("\\")
    if drive.lower() != "e:" or not devkit_dir:
        return path
    if rest.lower() == devkit_dir.lower():
        return drive
    prefix = devkit_dir.lower() + "\\"
    if not rest.lower().startswith(prefix):
        return None
    return _xbox_path(drive, rest[len(prefix) :])


def _read_cmake_cache_value(build_dir: Path, key: str) -> str | None:
    cache = build_dir / "CMakeCache.txt"
    if not cache.is_file():
        return None
    prefix = f"{key}:"
    for line in cache.read_text(encoding="utf-8", errors="replace").splitlines():
        if line.startswith(prefix):
            _, sep, value = line.partition("=")
            if sep:
                return value
    return None


@dataclass(frozen=True)
class TestSpec:
    suite: str
    test: str | None

    @classmethod
    def parse(cls, spec: str) -> TestSpec:
        suite, sep, test = spec.partition("::")
        if not suite or (sep and not test):
            msg = f"Invalid test specification {spec!r}; expected 'Suite' or 'Suite::Test'"
            raise ValueError(msg)
        return cls(suite, test if sep else None)

    def __str__(self) -> str:
        return f"{self.suite}::{self.test}" if self.test else self.suite


def build_config(specs: Sequence[TestSpec], output_directory: str, base_settings: dict | None) -> dict:
    test_suites: dict[str, dict] = {}
    for spec in specs:
        entry = test_suites.setdefault(spec.suite, {})
        if spec.test:
            entry[spec.test] = {"skipped": False}
        else:
            entry["skipped"] = False

    settings = dict(base_settings or {})
    # Sharding filters the registered suites before the test filter is applied.
    settings.pop("sharding", None)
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


def find_unexecuted_specs(specs: Sequence[TestSpec], progress_log: str) -> list[TestSpec]:
    """Returns the specs that do not match any test started in the given progress log."""
    started = _STARTING_TEST_PATTERN.findall(progress_log)
    return [
        spec
        for spec in specs
        if not any(suite == spec.suite and (spec.test is None or test == spec.test) for suite, test in started)
    ]


class OutputMonitor:
    """Watches for test completion via the attached `xbdm` shell's debug output and the on-target progress log.

    Notification connections are made by the XBOX back to the host. Under xemu, the reconnect after the reboot into the
    XBE does not always arrive (possibly due to xemu's NAT), in which case no DbgPrint output is received at all. The
    progress log is polled as a fallback whenever no debug output has been received for `poll_interval` seconds.
    """

    def __init__(
        self,
        process: subprocess.Popen[str],
        log_file: TextIO,
        expected_output_dir: str,
        xbe_path: str,
        fetch_progress_log: Callable[[], str | None],
        poll_interval: float = 5,
    ) -> None:
        if process.stdout is None:
            msg = "OutputMonitor requires a process with a stdout pipe"
            raise ValueError(msg)
        self._stdout = process.stdout
        self._log_file = log_file
        self._expected_output_dir = _normalize_xbox_path(expected_output_dir)
        # Images are reported as device paths (e.g. \Device\Harddisk0\Partition1\Devkit\...\default.xbe), so match on
        # the drive-relative portion.
        self._xbe_suffix = _normalize_xbox_path(xbe_path).partition("\\")[2]
        self._fetch_progress_log = fetch_progress_log
        self._poll_interval = poll_interval
        self._lines: queue.Queue[str | None] = queue.Queue()
        self._thread = threading.Thread(target=self._pump, daemon=True)
        self._thread.start()

        self.xbe_started = False
        # Set when the target is known to have left the test XBE.
        self.xbe_exited = False

    def _pump(self) -> None:
        try:
            for line in self._stdout:
                self._lines.put(line)
        finally:
            self._lines.put(None)

    def wait(self, idle_timeout: float, settle_seconds: float) -> str:
        """Returns "success", "failure", "exception", "xbe_exited", "config_ignored", "xbdm_exited", or "timeout".

        The timeout is measured from the last sign of progress, so long runs are fine as long as tests advance.
        """
        now = time.monotonic()
        deadline = now + idle_timeout
        next_poll = now + self._poll_interval
        progress_log = ""
        result: str | None = None
        settle_deadline: float | None = None
        xbdm_exit_deadline: float | None = None

        while True:
            now = time.monotonic()
            if result is not None and settle_deadline is not None and now >= settle_deadline:
                return result
            if now >= deadline:
                return result or "timeout"

            if result is None and now >= next_poll:
                next_poll = now + self._poll_interval
                log = self._fetch_progress_log()
                if log is not None and log != progress_log:
                    progress_log = log
                    deadline = time.monotonic() + idle_timeout
                    if _PROGRESS_LOG_COMPLETE in log:
                        return "success"

            if xbdm_exit_deadline is not None:
                if not progress_log and now >= xbdm_exit_deadline:
                    return "xbdm_exited"
                time.sleep(max(0.0, min(next_poll, deadline) - time.monotonic()))
                continue

            limits = [deadline]
            if result is None:
                limits.append(next_poll)
            if settle_deadline is not None:
                limits.append(settle_deadline)
            try:
                line = self._lines.get(timeout=max(0.1, min(limits) - time.monotonic()))
            except queue.Empty:
                continue

            if line is None:
                if result is not None:
                    return result
                logger.warning("xbdm exited unexpectedly; falling back to polling the progress log")
                xbdm_exit_deadline = time.monotonic() + 3 * self._poll_interval
                continue

            event = self._process_line(line)
            if event == "progress":
                deadline = time.monotonic() + idle_timeout
                next_poll = time.monotonic() + self._poll_interval
            elif event == "dashboard":
                if result is not None:
                    return result
                logger.error("The XBE exited before completing the test loop")
                return "xbe_exited"
            elif event in {"success", "failure"} and result is None:
                result = event
                settle_deadline = time.monotonic() + settle_seconds
            elif event in {"exception", "config_ignored"}:
                return event

    def _process_line(self, line: str) -> str | None:
        self._log_file.write(line)
        self._log_file.flush()

        match = _DEBUGSTR_PATTERN.search(line)
        if match:
            return self._process_debugstr(match.group(1))

        match = _STATE_PATTERN.search(line)
        if match:
            logger.info("  [xbdm] %s", match.group(1))
            return None

        match = _EXCEPTION_PATTERN.search(line)
        if match and self.xbe_started:
            logger.error("The XBE raised an exception: %s", match.group(1))
            return "exception"

        logger.debug("  [xbdm] %s", line.rstrip())
        return None

    def _process_debugstr(self, text: str) -> str | None:
        if text.startswith("VX: ") or "was linked with" in text:
            logger.debug("  [xbox] %s", text)
            return None
        logger.info("  [xbox] %s", text)

        match = _IMAGE_LOADED_PATTERN.search(text)
        if match:
            image = _normalize_xbox_path(match.group(1).strip())
            if image.endswith(self._xbe_suffix):
                self.xbe_started = True
            elif self.xbe_started:
                self.xbe_exited = True
                return "dashboard"
            return None

        match = _PROGRESS_LOG_PATTERN.search(text)
        if match:
            actual_dir = _normalize_xbox_path(match.group(1).strip()).rpartition("\\")[0]
            if actual_dir != self._expected_output_dir:
                logger.error(
                    "The XBE is writing output to %s, expected %s. A config file at the XBE's RUNTIME_CONFIG_PATH "
                    "is likely overriding the generated one.",
                    actual_dir,
                    self._expected_output_dir,
                )
                return "config_ignored"

        if _SUCCESS_SENTINEL in text:
            return "success"
        if any(s in text for s in _FAILURE_SENTINELS):
            return "failure"
        return "progress"


def _wait_for_xbe_exit(xbdm: XBDM, xbe_path: str, timeout: float) -> bool:
    """Waits for the target to leave the given XBE (e.g., the automatic reboot into the dashboard on completion)."""
    xbe_suffix = _normalize_xbox_path(xbe_path).partition("\\")[2]
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        time.sleep(2)
        running = xbdm.running_xbe()
        if running is not None and xbe_suffix not in _normalize_xbox_path(running):
            return True
    return False


@dataclass
class RemotePaths:
    root: str
    xbe_dir: str
    xbe: str
    config: str
    output_dir: str

    @classmethod
    def create(cls, root: str, run_id: str) -> RemotePaths:
        xbe_dir = _xbox_path(root, "xbe")
        return cls(
            root=root,
            xbe_dir=xbe_dir,
            xbe=_xbox_path(xbe_dir, "default.xbe"),
            config=_xbox_path(xbe_dir, _CONFIG_FILENAME),
            output_dir=_xbox_path(root, f"output_{run_id}"),
        )


@dataclass
class _RunState:
    created_root: bool = False
    moved_runtime_config: bool = False
    launched: bool = False
    xbe_exited: bool = False
    fetched_output: bool = False


@dataclass
class _RunContext:
    xbdm: XBDM
    specs: Sequence[TestSpec]
    remote: RemotePaths
    runtime_config_path: str | None
    config_file: Path
    xbe_dir: Path
    xbe_output_dir: str
    results_dir: Path
    tmpdir: str
    idle_timeout: float


class _Formatter(logging.Formatter):
    """Prints informational messages bare and prefixes everything else with its level."""

    def format(self, record: logging.LogRecord) -> str:
        message = super().format(record)
        if record.levelno == logging.INFO:
            return message
        return f"{record.levelname}: {message}"


def _parse_args(argv: Sequence[str] | None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("tests", nargs="+", help='Test suites ("Suite") or individual tests ("Suite::Test") to run.')
    parser.add_argument("--xbox", default=_DEFAULT_XBOX, help="XBDM address (default: %(default)s).")
    parser.add_argument("--xbdm", default="xbdm", help="Path to the xbdm_gdb_bridge binary (default: %(default)s).")
    parser.add_argument(
        "--build-dir",
        type=Path,
        default=_REPO_ROOT / "cmake-build-release",
        help="CMake build directory containing src/xbe/xbe_file (default: %(default)s).",
    )
    parser.add_argument(
        "--remote-dir",
        default=r"e:\nxdk_pgraph_tests_run_on_xbox",
        help="XBDM path of a scratch directory used for the XBE and test output (default: %(default)s). It is only "
        "deleted if this script created it.",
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
        help="Seconds without any progress from the XBE before the run is considered hung (default: %(default)s).",
    )
    parser.add_argument(
        "--keep-xbe", action="store_true", help="Leave the XBE on the target to speed up subsequent runs."
    )
    parser.add_argument("-v", "--verbose", action="store_true", help="Log xbdm invocations and output.")
    return parser.parse_args(argv)


def main(argv: Sequence[str] | None = None) -> int:
    args = _parse_args(argv)

    handler = logging.StreamHandler(sys.stdout)
    handler.setFormatter(_Formatter())
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.INFO, handlers=[handler])

    try:
        return _run(args)
    except KeyboardInterrupt:
        logger.warning("Interrupted")
        return 130
    except (XBDMError, subprocess.TimeoutExpired, ValueError) as err:
        logger.error("%s", err)  # noqa: TRY400 A traceback is not useful for these errors.
        return 1


def _run(args: argparse.Namespace) -> int:
    specs = [TestSpec.parse(spec) for spec in args.tests]

    xbdm_binary = shutil.which(args.xbdm)
    if not xbdm_binary:
        logger.error(
            "Could not find the xbdm binary '%s'. Install xbdm_gdb_bridge (https://github.com/abaire/xbdm_gdb_bridge) "
            "or pass its path via --xbdm.",
            args.xbdm,
        )
        return 1

    xbe_dir = args.build_dir / "src" / "xbe" / "xbe_file"
    if not (xbe_dir / "default.xbe").is_file():
        logger.error("No staged XBE found at %s. Build the project first.", xbe_dir)
        return 1

    dump_config = _read_cmake_cache_value(args.build_dir, "DUMP_CONFIG_FILE")
    if dump_config and dump_config.upper() in _TRUTHY_CMAKE_VALUES:
        logger.error(
            "%s was configured with DUMP_CONFIG_FILE, which ignores runtime configs and powers off the target.",
            args.build_dir,
        )
        return 1

    remote_root = _xbox_path(args.remote_dir)
    if ":" not in remote_root or _is_drive_root(remote_root):
        logger.error("--remote-dir must be a directory below a drive root, e.g. e:\\scratch (got '%s')", remote_root)
        return 1

    run_id = datetime.datetime.now(tz=datetime.timezone.utc).astimezone().strftime("%Y%m%d_%H%M%S_%f")
    results_dir: Path = args.results_dir or (_REPO_ROOT / "results" / "run_on_xbox" / run_id)
    remote = RemotePaths.create(remote_root, run_id)

    # The XBE prefers its compiled-in RUNTIME_CONFIG_PATH over the config next to the XBE. If XBDM can reach that path,
    # any existing file there is moved aside for the run; otherwise the progress log path is used to detect it.
    cached_runtime_config_path = _read_cmake_cache_value(args.build_dir, "RUNTIME_CONFIG_PATH")
    if cached_runtime_config_path is None:
        cached_runtime_config_path = _DEFAULT_RUNTIME_CONFIG_PATH
    runtime_config_path = (
        _xbe_to_xbdm_path(cached_runtime_config_path, args.devkit_dir) if cached_runtime_config_path else None
    )

    base_settings = None
    local_config = xbe_dir / _CONFIG_FILENAME
    if local_config.is_file():
        with open(local_config, encoding="utf-8") as infile:
            base_settings = json.load(infile).get("settings")
    xbe_output_dir = _xbdm_to_xbe_path(remote.output_dir, args.devkit_dir)
    config = build_config(specs, xbe_output_dir, base_settings)

    xbdm = XBDM(xbdm_binary, args.xbox)
    if not xbdm.is_responsive():
        logger.error("XBDM at %s is not responding.", args.xbox)
        return 1

    results_dir.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmpdir:
        config_file = Path(tmpdir) / _CONFIG_FILENAME
        config_file.write_text(json.dumps(config, indent=2, sort_keys=True), encoding="utf-8")
        shutil.copy(config_file, results_dir / _CONFIG_FILENAME)

        context = _RunContext(
            xbdm=xbdm,
            specs=specs,
            remote=remote,
            runtime_config_path=runtime_config_path,
            config_file=config_file,
            xbe_dir=xbe_dir,
            xbe_output_dir=xbe_output_dir,
            results_dir=results_dir,
            tmpdir=tmpdir,
            idle_timeout=args.timeout,
        )
        state = _RunState()
        try:
            outcome = _deploy_and_run(context, state)
        finally:
            if state.launched and not state.xbe_exited:
                _best_effort(xbdm.reboot, "reboot the target")
            _cleanup(xbdm, remote, state, keep_xbe=args.keep_xbe)
            if state.moved_runtime_config and runtime_config_path:
                _restore_runtime_config(xbdm, runtime_config_path)

    logger.info("Results: %s", results_dir)
    return 0 if outcome == "success" else 2


def _deploy_and_run(ctx: _RunContext, state: _RunState) -> str:
    xbdm = ctx.xbdm
    remote = ctx.remote
    if ctx.runtime_config_path:
        backup = ctx.runtime_config_path + _BACKUP_SUFFIX
        if xbdm.exists(backup):
            msg = (
                f"{backup} already exists on the target, likely from an interrupted run. Restore or delete it before "
                "continuing."
            )
            raise XBDMError(msg)
        if xbdm.exists(ctx.runtime_config_path):
            logger.info("Temporarily moving %s aside", ctx.runtime_config_path)
            xbdm.run("mv", ctx.runtime_config_path, backup)
            state.moved_runtime_config = True

    logger.info("Deploying %s to %s", ctx.xbe_dir, remote.xbe_dir)
    state.created_root = xbdm.mkdir(remote.root)
    xbdm.mkdir(remote.xbe_dir)
    xbdm.run("%syncdir", str(ctx.xbe_dir), remote.xbe_dir)
    xbdm.run("putfile", str(ctx.config_file), remote.config, "-f")

    logger.info("Launching %s", remote.xbe)
    with open(ctx.results_dir / "xbdm_output.log", "w", encoding="utf-8") as log_file:
        cmd = xbdm.command_line(["/run", remote.xbe], interactive=True)
        logger.debug("$ %s", _format_command(cmd))
        process = subprocess.Popen(
            cmd,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding="utf-8",
            errors="replace",
            bufsize=1,
        )
        state.launched = True
        try:
            monitor = OutputMonitor(
                process,
                log_file,
                ctx.xbe_output_dir,
                remote.xbe,
                lambda: xbdm.read_file(_xbox_path(remote.output_dir, _PROGRESS_LOG_FILENAME), ctx.tmpdir),
            )
            outcome = monitor.wait(ctx.idle_timeout, settle_seconds=10)
        finally:
            _stop_process(process)

    logger.info("Run finished: %s", outcome)
    state.xbe_exited = monitor.xbe_exited
    if not xbdm.wait_until_responsive(120):
        msg = "XBDM did not come back after the test run."
        raise XBDMError(msg)

    if outcome == "success" and not state.xbe_exited:
        # The XBE reboots into the dashboard after completing; fetching while it is going down would be interrupted.
        state.xbe_exited = _wait_for_xbe_exit(xbdm, remote.xbe, timeout=60)
    if not state.xbe_exited:
        # The XBE hangs after an assert, exception, or timeout; reboot so that fetching and cleanup do not race it.
        if not xbdm.reboot():
            msg = "XBDM did not come back after reboot."
            raise XBDMError(msg)
        state.xbe_exited = True

    if xbdm.exists(remote.output_dir):
        logger.info("Fetching %s -> %s", remote.output_dir, ctx.results_dir)
        xbdm.run("getfile", remote.output_dir, str(ctx.results_dir))
        state.fetched_output = True
    elif outcome != "config_ignored":
        logger.error(
            "No output directory found at %s. If the XBE ran, a config file at its RUNTIME_CONFIG_PATH may have "
            "overridden the generated config.",
            remote.output_dir,
        )

    if outcome == "success":
        progress_log = ctx.results_dir / _PROGRESS_LOG_FILENAME
        log_text = progress_log.read_text(encoding="utf-8", errors="replace") if progress_log.is_file() else ""
        missing = find_unexecuted_specs(ctx.specs, log_text)
        if missing:
            logger.error("No tests ran for: %s", ", ".join(str(spec) for spec in missing))
            outcome = "tests_not_found"

    return outcome


def _best_effort(operation: Callable[[], Any], description: str) -> None:
    try:
        operation()
    except (XBDMError, subprocess.TimeoutExpired, OSError) as err:
        logger.warning("Failed to %s: %s", description, err)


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


def _cleanup(xbdm: XBDM, remote: RemotePaths, state: _RunState, *, keep_xbe: bool) -> None:
    try:
        if not xbdm.wait_until_responsive(60):
            logger.warning("XBDM unresponsive, skipping cleanup of %s", remote.root)
            return
        # The generated config would make a later manual launch of the XBE autorun this subset.
        xbdm.run("rm", remote.config, check=False)
        if state.fetched_output:
            xbdm.run("rm", remote.output_dir, "-r", check=False)
        elif state.launched:
            logger.warning("Leaving unfetched output on the target at %s", remote.output_dir)
        if keep_xbe:
            return
        xbdm.run("rm", remote.xbe_dir, "-r", check=False)
        # Only remove the root if this run created it and nothing was intentionally left inside it.
        if state.created_root and (state.fetched_output or not state.launched):
            xbdm.run("rm", remote.root, "-r", check=False)
    except (XBDMError, subprocess.TimeoutExpired) as err:
        logger.warning("Cleanup failed: %s", err)


def _restore_runtime_config(xbdm: XBDM, runtime_config_path: str) -> None:
    backup = runtime_config_path + _BACKUP_SUFFIX
    try:
        xbdm.run("mv", backup, runtime_config_path, check=False)
        if not xbdm.exists(backup):
            return
    except (XBDMError, subprocess.TimeoutExpired) as err:
        logger.warning("Error while restoring %s: %s", runtime_config_path, err)
    logger.warning(
        'Failed to restore %s; rename it manually, e.g. `xbdm <xbox> -- mv "%s" "%s"`.',
        runtime_config_path,
        backup,
        runtime_config_path,
    )


if __name__ == "__main__":
    sys.exit(main())
