#!/usr/bin/env python3
"""Periodically check the three ESP32-S3 boards through OpenOCD (built-in USB-JTAG).

Each check connects to one board via its USB-JTAG serial number, reads the target
table and shuts down. It does not halt the CPUs; the expected state is "running".
The classic ESP32 WROOM board has no built-in USB-JTAG and is checked via its UART
logs by run_roles.py.

Usage:
  <idf python> tests/roles/ocd_watch.py --minutes 30 --interval 30 --log ocd_watch.log
"""
import argparse
import datetime
import os
import re
import subprocess
import sys
import time

DEFAULT_OPENOCD = r"D:\Espressif\tools\openocd-esp32\v0.12.0-esp32-20260703\openocd-esp32\bin\openocd.exe"
TARGETS = (
    ("PLAIN1", "D8:85:AC:CB:22:04"),
    ("STA1", "D8:85:AC:CA:10:04"),
    ("PLAIN2", "D8:85:AC:CB:91:44"),
)
STATE_RE = re.compile(r"^\s*\d+\*?\s+(esp32s3\.cpu[01])\s+\S+\s+\S+\s+\S+\s+(\w+)\s*$", re.M)


def check_board(openocd, mac):
    cmd = [
        openocd,
        "-c", "adapter serial %s" % mac,
        "-f", "board/esp32s3-builtin.cfg",
        "-c", "init",
        "-c", "targets",
        "-c", "shutdown",
    ]
    try:
        proc = subprocess.run(cmd, capture_output=True, text=True, timeout=25)
    except Exception as exc:  # noqa: BLE001
        return False, "error: %r" % (exc,), ""
    output = (proc.stdout or "") + (proc.stderr or "")
    states = STATE_RE.findall(output)
    ok = bool(states) and all(state == "running" for _cpu, state in states)
    state_text = ", ".join("%s=%s" % (cpu, state) for cpu, state in states) or "no target state"
    return ok, state_text, output


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--openocd", default=DEFAULT_OPENOCD)
    parser.add_argument("--interval", type=float, default=30.0)
    parser.add_argument("--minutes", type=float, default=0.0, help="0 = one check only")
    parser.add_argument("--log", default="ocd_watch.log")
    args = parser.parse_args()

    if not os.path.isfile(args.openocd):
        print("openocd not found: %s" % args.openocd)
        return 2

    end = time.time() + args.minutes * 60.0 if args.minutes > 0 else 0.0
    alerts = 0
    rounds = 0
    first = True
    while first or time.time() < end:
        first = False
        rounds += 1
        with open(args.log, "a", encoding="utf-8") as log:
            for role, mac in TARGETS:
                ok, state_text, raw = check_board(args.openocd, mac)
                stamp = datetime.datetime.now().strftime("%H:%M:%S")
                line = "[%s] %s %s: %s (%s)" % (
                    stamp, role, mac, "RUNNING" if ok else "ALERT", state_text)
                print(line, flush=True)
                log.write(line + "\n")
                if not ok:
                    alerts += 1
                    tail = "\n".join(raw.strip().splitlines()[-12:])
                    log.write("    --- openocd output ---\n    " +
                              tail.replace("\n", "\n    ") + "\n")
                    log.flush()
            if args.minutes <= 0:
                break
            sleep_for = min(args.interval, max(0.0, end - time.time()))
            if sleep_for > 0:
                time.sleep(sleep_for)

    print("[OCD DONE] rounds=%d alerts=%d" % (rounds, alerts))
    return 1 if alerts else 0


if __name__ == "__main__":
    sys.exit(main())
