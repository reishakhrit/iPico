#!/usr/bin/env python3
"""Tests of the blelog.py log file names and of the second-client warning (IPICO-160).

Run: python3 tools/test_blelog_name.py     (exit 0 when all pass; no Bluetooth, no bleak needed)

bleak is stubbed, so blelog.py imports on any machine. The log directory and the lock file are
redirected to a temporary folder for the file tests.
"""
import contextlib
import datetime
import importlib.util
import io
import os
import sys
import tempfile
import types

HERE = os.path.dirname(os.path.abspath(__file__))
FAILURES = []


def check(cond, msg):
    if cond:
        print("OK    " + msg)
    else:
        print("FAIL  " + msg)
        FAILURES.append(msg)


# bleak is needed only for the Bluetooth part of blelog.py; stub it for the import
bleak_stub = types.ModuleType("bleak")
bleak_stub.BleakClient = type("BleakClient", (), {})
bleak_stub.BleakScanner = type("BleakScanner", (), {})
sys.modules.setdefault("bleak", bleak_stub)

spec = importlib.util.spec_from_file_location("blelog", os.path.join(HERE, "blelog.py"))
blelog = importlib.util.module_from_spec(spec)
spec.loader.exec_module(blelog)


def test_names():
    now = datetime.datetime(2026, 12, 7, 10, 11, 12)
    check(blelog.log_file_name(now, 4321) == "2026-12-07-ble-101112-p4321.log",
          "first attempt: time to the second, pid, .log")
    check(blelog.log_file_name(now, 4321, 2) == "2026-12-07-ble-101112-p4321-2.log",
          "attempt 2 adds -2 before .log")
    check(blelog.log_file_name(now, 4321, 3) == "2026-12-07-ble-101112-p4321-3.log",
          "attempt 3 adds -3 before .log")
    check(blelog.log_file_name(now, 4321, 1) == blelog.log_file_name(now, 4321),
          "attempt defaults to 1")
    check(blelog.log_file_name(now, 4321) != blelog.log_file_name(now, 4322),
          "two pids in the same second give different names (IPICO-160)")
    later = datetime.datetime(2026, 12, 7, 10, 11, 13)
    check(blelog.log_file_name(now, 4321) != blelog.log_file_name(later, 4321),
          "a later second gives a different name")


def test_open_log_exclusive():
    with tempfile.TemporaryDirectory() as tmp:
        blelog.LOG_DIR = tmp
        blelog.LOCK_PATH = os.path.join(tmp, ".blelog.lock")
        fixed = datetime.datetime(2026, 12, 7, 10, 11, 12)

        class FixedDatetime(datetime.datetime):
            @classmethod
            def now(cls, tz=None):
                return fixed

        real_dt = blelog.datetime.datetime
        blelog.datetime.datetime = FixedDatetime
        try:
            with contextlib.redirect_stdout(io.StringIO()):
                f1, p1 = blelog.open_log()
                f1.close()
                f2, p2 = blelog.open_log()   # same second, same pid: must not append to the first file
                f2.close()
        finally:
            blelog.datetime.datetime = real_dt
        check(os.path.basename(p1).endswith(".log") and "-2.log" not in os.path.basename(p1),
              "first open_log uses the plain name: %s" % os.path.basename(p1))
        check(os.path.basename(p2).endswith("-2.log"),
              "second open_log in the same second takes attempt 2: %s" % os.path.basename(p2))
        check(p1 != p2 and os.path.exists(p1) and os.path.exists(p2), "both files exist, nothing was appended")


def test_second_client_warning():
    with tempfile.TemporaryDirectory() as tmp:
        blelog.LOG_DIR = tmp
        blelog.LOCK_PATH = os.path.join(tmp, ".blelog.lock")
        blelog._lock_file = None
        first_out = io.StringIO()
        with contextlib.redirect_stdout(first_out):
            blelog.check_other_client()          # the first client takes the lock
        held = blelog._lock_file                 # keep the first client's lock open
        second_out = io.StringIO()
        with contextlib.redirect_stdout(second_out):
            blelog.check_other_client()          # the second client sees the lock held
        text = second_out.getvalue()
        check("WARNING: another blelog.py is running" in text,
              "second client prints the warning: %r" % text.strip()[:80])
        check("both write their own log file" in text, "warning says both write their own file")
        check(first_out.getvalue() == "", "first client prints no warning")
        held.close()


def main():
    test_names()
    test_open_log_exclusive()
    test_second_client_warning()
    if FAILURES:
        print("%d check(s) failed" % len(FAILURES))
        return 1
    print("OK: all blelog name tests passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
