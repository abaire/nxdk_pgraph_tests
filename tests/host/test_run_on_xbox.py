"""Host tests for utils/run_on_xbox.py.

Run via CTest (or `python3 -m unittest test_run_on_xbox` from this directory); pytest is not a dependency.
"""

# Tests exercise the script's private helpers and use unittest assertions; this is a standalone script, not a package.
# ruff: noqa: SLF001, PT027, INP001

from __future__ import annotations

import io
import logging
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "utils"))

import run_on_xbox as rox

logging.disable(logging.CRITICAL)


class PathTranslationTest(unittest.TestCase):
    def test_xbox_path_normalizes_separators(self):
        assert rox._xbox_path("e:/scratch/", "/sub/", "file.txt") == r"e:\scratch\sub\file.txt"
        assert rox._xbox_path("e:\\\\a\\", "") == r"e:\a"

    def test_is_drive_root(self):
        assert rox._is_drive_root("e:")
        assert rox._is_drive_root("E:\\")
        assert rox._is_drive_root("e:/")
        assert not rox._is_drive_root(r"e:\scratch")

    def test_xbdm_to_xbe_path(self):
        assert rox._xbdm_to_xbe_path(r"e:\run\out", "DEVKIT") == r"e:\DEVKIT\run\out"
        assert rox._xbdm_to_xbe_path(r"e:\run\out", "/DEVKIT/") == r"e:\DEVKIT\run\out"
        assert rox._xbdm_to_xbe_path(r"e:\run\out", "") == r"e:\run\out"
        assert rox._xbdm_to_xbe_path(r"f:\run\out", "DEVKIT") == r"f:\run\out"

    def test_xbe_to_xbdm_path(self):
        assert rox._xbe_to_xbdm_path("e:/DEVKIT/cfg/x.json", "DEVKIT") == r"e:\cfg\x.json"
        assert rox._xbe_to_xbdm_path("E:/devkit/cfg/x.json", "DEVKIT") == r"E:\cfg\x.json"
        assert rox._xbe_to_xbdm_path("e:/DEVKIT", "DEVKIT") == "e:"
        assert rox._xbe_to_xbdm_path("e:/nxdk_pgraph_tests/x.json", "DEVKIT") is None
        assert rox._xbe_to_xbdm_path("e:/nxdk_pgraph_tests/x.json", "") == r"e:\nxdk_pgraph_tests\x.json"
        assert rox._xbe_to_xbdm_path("f:/x.json", "DEVKIT") == r"f:\x.json"

    def test_round_trip(self):
        path = r"e:\scratch\output_1"
        assert rox._xbe_to_xbdm_path(rox._xbdm_to_xbe_path(path, "DEVKIT"), "DEVKIT") == path


class CMakeCacheTest(unittest.TestCase):
    def _read(self, content: str, key: str) -> str | None:
        with tempfile.TemporaryDirectory() as tmpdir:
            (Path(tmpdir) / "CMakeCache.txt").write_text(content, encoding="utf-8")
            return rox._read_cmake_cache_value(Path(tmpdir), key)

    def test_reads_value(self):
        assert self._read("FOO:STRING=bar=baz\n", "FOO") == "bar=baz"

    def test_empty_value_is_not_missing(self):
        assert self._read("RUNTIME_CONFIG_PATH:STRING=\n", "RUNTIME_CONFIG_PATH") == ""

    def test_missing_key_and_malformed_line(self):
        assert self._read("FOO:STRING\nBAR:BOOL=ON\n", "FOO") is None
        assert self._read("BAR:BOOL=ON\n", "FOO") is None

    def test_missing_cache(self):
        with tempfile.TemporaryDirectory() as tmpdir:
            assert rox._read_cmake_cache_value(Path(tmpdir), "FOO") is None


class TestSpecTest(unittest.TestCase):
    def test_parse(self):
        assert rox.TestSpec.parse("Suite") == rox.TestSpec("Suite", None)
        assert rox.TestSpec.parse("Suite::Test") == rox.TestSpec("Suite", "Test")

    def test_rejects_malformed(self):
        for spec in ("", "Suite::", "::Test", "::"):
            with self.subTest(spec=spec), self.assertRaises(ValueError):
                rox.TestSpec.parse(spec)


class BuildConfigTest(unittest.TestCase):
    def test_build_config(self):
        specs = [rox.TestSpec.parse(s) for s in ("Blend::A", "Blend::B", "Fog")]
        base = {
            "network": {"enable": True, "ftp": {"ftp_ip": "1.2.3.4"}},
            "disable_autorun": True,
            "sharding": {"count": 4, "index": 1},
            "delay_milliseconds_between_tests": 10,
        }
        config = rox.build_config(specs, r"e:\DEVKIT\run\out", base)

        settings = config["settings"]
        assert "sharding" not in settings
        assert not settings["disable_autorun"]
        assert settings["enable_autorun_immediately"]
        assert not settings["enable_shutdown_on_completion"]
        assert settings["skip_tests_by_default"]
        assert settings["delay_milliseconds_between_tests"] == 10
        assert settings["output_directory_path"] == "e:/DEVKIT/run/out"
        assert settings["network"] == {"enable": False, "ftp": {"ftp_ip": "1.2.3.4"}}
        assert config["test_suites"] == {
            "Blend": {"A": {"skipped": False}, "B": {"skipped": False}},
            "Fog": {"skipped": False},
        }
        assert base["network"]["enable"], "base settings must not be modified"


class FindUnexecutedSpecsTest(unittest.TestCase):
    LOG = (
        "Starting [1/3] Blend::A\n"
        "  Completed [1/3] 'A' in 5ms\n"
        "Starting Fog::NaN-FogExc::with colons\n"
        "Starting [3/3] Lighting spotlight::AtFixed_0.0\n"
        "Testing completed normally, closing log.\n"
    )

    def test_all_found(self):
        specs = [rox.TestSpec.parse(s) for s in ("Blend::A", "Fog", "Lighting spotlight::AtFixed_0.0")]
        assert rox.find_unexecuted_specs(specs, self.LOG) == []

    def test_missing(self):
        specs = [rox.TestSpec.parse(s) for s in ("Blend::B", "Blending", "Lighting Spotlight")]
        assert rox.find_unexecuted_specs(specs, self.LOG) == specs

    def test_empty_log(self):
        specs = [rox.TestSpec.parse("Fog")]
        assert rox.find_unexecuted_specs(specs, "") == specs


class ErrorDetectionTest(unittest.TestCase):
    def test_status_codes(self):
        assert rox._looks_like_error("dirlist: 402 file not found\n")
        assert rox._looks_like_error("dmversion: 503\n")
        assert not rox._looks_like_error("mkdir: 200 OK\n")

    def test_bridge_errors(self):
        connect_failed = (
            "src/rdcp/xbdm_transport.cpp:25             (02) \x1b[31merror   > \x1b[0mXBDM connect failed 61\n"
        )
        assert rox._looks_like_error(connect_failed)
        benign = (
            "src/net/select_thread.cpp:112              (01) \x1b[31merror   > \x1b[0m"
            "ST_XboxIface select failed 9 - Bad file descriptor\n"
        )
        assert not rox._looks_like_error(benign + "1.00.5558.1\n")

    def test_paths_containing_error_are_not_errors(self):
        listing = "           error_repro\\\n           terror\\\n       402 error.log\n"
        assert not rox._looks_like_error(listing)
        assert not rox._looks_like_error("Size: 402\n")


class CommandLineTest(unittest.TestCase):
    def test_quotes_arguments_with_whitespace(self):
        xbdm = rox.XBDM("xbdm", "localhost:1731")
        assert xbdm.command_line(["getfile", r"e:\out", "/tmp/run 7"]) == [
            "xbdm",
            "localhost:1731",
            "--",
            "getfile",
            r"e:\out",
            '"/tmp/run 7"',
        ]

    def test_rejects_double_quotes(self):
        with self.assertRaises(ValueError):
            rox.XBDM("xbdm", "localhost:1731").command_line(['/tmp/a"b'])


class RunningXbeTest(unittest.TestCase):
    def _running(self, output: str) -> str | None:
        xbdm = rox.XBDM("xbdm", "localhost:1731")
        with mock.patch.object(xbdm, "run", return_value=output):
            return xbdm.running_xbe()

    def test_title(self):
        output = "Name: E:\\scratch dir\\xbe\\default.xbe checksum 00000000\n"
        assert self._running(output) == r"E:\scratch dir\xbe\default.xbe"

    def test_dashboard(self):
        assert self._running("xbeinfo: 402 file not found\n") == ""

    def test_unresponsive(self):
        assert self._running("src/rdcp/xbdm_transport.cpp:25  (02) error   > XBDM connect failed 61\n") is None


class ExistsTest(unittest.TestCase):
    def _exists(self, output: str) -> bool:
        xbdm = rox.XBDM("xbdm", "localhost:1731")
        with mock.patch.object(xbdm, "run", return_value=output):
            return xbdm.exists(r"e:\path")

    def test_missing(self):
        assert not self._exists("dirlist: 402 file not found\n")

    def test_file(self):
        assert self._exists("dirlist: 414 access denied\n")

    def test_directory_listing_with_402_byte_file(self):
        assert self._exists("       402 pgraph_progress_log.txt\n           Lighting_spotlight\\\n")

    def test_connection_failure_raises(self):
        with self.assertRaises(rox.XBDMError):
            self._exists("src/rdcp/xbdm_transport.cpp:25  (02) error   > XBDM connect failed 61\n")


class _FakeProcess:
    def __init__(self, lines: list[str]) -> None:
        self.stdout = io.StringIO("".join(lines))


def _debugstr(text: str) -> str:
    return f"DebugStr: thread_id: 56 text: {text}\n"


class OutputMonitorTest(unittest.TestCase):
    XBE = r"e:\scratch\xbe\default.xbe"
    OUTPUT_DIR = r"e:\DEVKIT\scratch\output_1"
    LOADED = _debugstr(r"Xbox image loaded: \Device\Harddisk0\Partition1\Devkit\scratch\xbe\default.xbe")
    DASHBOARD = _debugstr(r"Xbox image loaded: \Device\Harddisk0\Partition2\xshell.xbe")
    LOG_OPENED = _debugstr(r"Opening log file at e:\DEVKIT\scratch\output_1\pgraph_progress_log.txt")

    def _monitor(self, lines: list[str], progress_logs: list[str | None] | None = None) -> rox.OutputMonitor:
        logs = iter(progress_logs or [])
        return rox.OutputMonitor(
            _FakeProcess(lines),
            io.StringIO(),
            self.OUTPUT_DIR,
            self.XBE,
            lambda: next(logs, None),
            poll_interval=0.05,
        )

    def test_success_waits_for_dashboard(self):
        lines = [self.LOADED, self.LOG_OPENED, _debugstr("Test loop completed normally"), self.DASHBOARD]
        monitor = self._monitor(lines)
        assert monitor.wait(idle_timeout=5, settle_seconds=5) == "success"
        assert monitor.xbe_exited

    def test_success_without_dashboard_settles(self):
        monitor = self._monitor([self.LOADED, _debugstr("Test loop completed normally")])
        assert monitor.wait(idle_timeout=5, settle_seconds=0.1) == "success"
        assert not monitor.xbe_exited

    def test_early_exit(self):
        monitor = self._monitor([self.LOADED, self.LOG_OPENED, self.DASHBOARD])
        assert monitor.wait(idle_timeout=5, settle_seconds=5) == "xbe_exited"

    def test_assert(self):
        monitor = self._monitor([self.LOADED, _debugstr("ASSERT FAILED: 'x' at foo.cpp:1")])
        assert monitor.wait(idle_timeout=5, settle_seconds=0.1) == "failure"

    def test_exception(self):
        monitor = self._monitor([self.LOADED, "src/x.cpp:1 (02) warning > Received exception: access violation\n"])
        assert monitor.wait(idle_timeout=5, settle_seconds=5) == "exception"

    def test_config_ignored(self):
        other_log = _debugstr(r"Opening log file at e:\nxdk_pgraph_tests\pgraph_progress_log.txt")
        monitor = self._monitor([self.LOADED, other_log])
        assert monitor.wait(idle_timeout=5, settle_seconds=5) == "config_ignored"

    def test_log_path_with_spaces(self):
        monitor = rox.OutputMonitor(
            _FakeProcess(
                [
                    self.LOADED,
                    _debugstr(r"Opening log file at e:\DEVKIT\my dir\out 1\pgraph_progress_log.txt"),
                    _debugstr("Test loop completed normally"),
                    self.DASHBOARD,
                ]
            ),
            io.StringIO(),
            r"e:/DEVKIT/my dir/out 1",
            self.XBE,
            lambda: None,
        )
        assert monitor.wait(idle_timeout=5, settle_seconds=5) == "success"

    def test_progress_log_fallback(self):
        # No notifications arrive, but the xbdm process stays alive.
        read_end, write_end = os.pipe()
        with open(read_end, encoding="utf-8") as stdout, open(write_end, "w", encoding="utf-8"):
            process = mock.Mock(stdout=stdout)
            logs = iter(["Starting Fog::A\n", "Starting Fog::A\nTesting completed normally, closing log.\n"])
            monitor = rox.OutputMonitor(
                process, io.StringIO(), self.OUTPUT_DIR, self.XBE, lambda: next(logs, None), poll_interval=0.05
            )
            assert monitor.wait(idle_timeout=5, settle_seconds=5) == "success"

    def test_xbdm_exit_without_progress(self):
        monitor = self._monitor([])
        assert monitor.wait(idle_timeout=5, settle_seconds=5) == "xbdm_exited"

    def test_timeout(self):
        read_end, write_end = os.pipe()
        with open(read_end, encoding="utf-8") as stdout, open(write_end, "w", encoding="utf-8"):
            monitor = rox.OutputMonitor(
                mock.Mock(stdout=stdout), io.StringIO(), self.OUTPUT_DIR, self.XBE, lambda: None, poll_interval=0.05
            )
            assert monitor.wait(idle_timeout=0.3, settle_seconds=5) == "timeout"

    def test_requires_stdout(self):
        with self.assertRaises(ValueError):
            rox.OutputMonitor(mock.Mock(stdout=None), io.StringIO(), self.OUTPUT_DIR, self.XBE, lambda: None)


if __name__ == "__main__":
    unittest.main()
