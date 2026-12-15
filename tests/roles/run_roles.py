#!/usr/bin/env python3
"""Run the ESP-NOW channel-tracking scenario on 3 or 4 boards and verify the logs.

Roles (fixed by MAC):
  PLAIN1 COM11 d8:85:ac:cb:22:04  S3, no router connection, ESP-NOW node A
  PLAIN1 COM8  d8:85:ac:cb:24:00  S3, second PLAIN1 board (same role), node A
  STA1   COM12 d8:85:ac:ca:10:04  S3, connected to router "Asterix"/"09090909", node B
  PLAIN2 COM13 d8:85:ac:cb:91:44  S3, no router connection, node C
  STA2   COM3  4c:c3:82:c3:21:00  optional classic ESP32 WROOM, connected to router, node D

The STA boards reconnect automatically when the router link is lost (channel change).
The PLAIN boards cannot follow the router directly: ManagerChannelScan starts a scan
when the timer expires without peer replies, and they learn the new channel from
whitelisted STA peers' discovery responses (source = AccessPoint). The analyzer checks
that both PLAIN boards catch up with every router channel change observed in the run.

Whitelist sync is broadcast in both directions: the request is one broadcast frame;
every whitelisted receiver answers with 600-MAC test fixture frames (150 MACs /
1205 bytes each). Every frame is merged immediately and duplicates are ignored.

Role timing: one 75 s registration window per 5-minute slot at a random offset;
the full whitelist is cleared once per hour (plus the initial clear at boot).

An optional extra on-air board (old firmware, no serial capture) can be passed with
--extra-peers; it participates in registration/whitelist, so the expected whitelist
size becomes (captured boards - 1 + extra peers).

Usage:
  <idf python> tests/roles/run_roles.py --minutes 60 --windows
"""
import argparse
import os
import re
import subprocess
import sys
import threading
import time

import serial
from serial.tools import list_ports

ALL_ROLES = (
    ("PLAIN1", "COM11", "D8:85:AC:CB:22:04"),
    ("STA1", "COM12", "D8:85:AC:CA:10:04"),
    ("PLAIN2", "COM13", "D8:85:AC:CB:91:44"),
    ("STA2", "COM3", "4C:C3:82:C3:21:00"),
)
ROLES = ALL_ROLES
ROLE_MACS = {
    "PLAIN1": ("D8:85:AC:CB:22:04", "D8:85:AC:CB:24:00"),
    "STA1": ("D8:85:AC:CA:10:04",),
    "PLAIN2": ("D8:85:AC:CB:91:44",),
    "STA2": ("4C:C3:82:C3:21:00",),
}
EXTRA_PEERS = ()
PLAIN_ROLES = ("PLAIN1", "PLAIN2")
STA_ROLES = ("STA1", "STA2")

CRASH_RE = re.compile(
    r"Guru Meditation|Backtrace:|abort\(\)|assert failed|Stack smashing|"
    r"LoadProhibited|StoreProhibited|IllegalInstruction"
)
ROLE_TS_RE = re.compile(r"^\[(PLAIN1|PLAIN2|STA1|STA2)\s+(\d+)\.(\d{3})\]", re.M)


class Reader(threading.Thread):
    def __init__(self, role, port, path):
        super().__init__(daemon=True)
        self.role = role
        self.port = port
        self.path = path
        self.stop_event = threading.Event()
        self.ready = threading.Event()
        self.error = None
        self.ser = None
        self.ch343 = False
        try:
            for p in list_ports.comports():
                if (p.device == port) and ("1A86" in (p.hwid or "").upper()):
                    self.ch343 = True
        except Exception:  # noqa: BLE001
            pass

    def run(self):
        try:
            self.ser = serial.Serial(self.port, 115200, timeout=0.1)
            self.ser.dtr = False
            self.ser.rts = False
        except Exception as exc:  # noqa: BLE001
            self.error = repr(exc)
            self.ready.set()
            return
        self.ready.set()
        with open(self.path, "wb") as out:
            while not self.stop_event.is_set():
                try:
                    data = self.ser.read(4096)
                except Exception:  # noqa: BLE001
                    break
                if data:
                    out.write(data)
                    out.flush()
                else:
                    time.sleep(0.005)

    def close(self):
        if self.ser is not None:
            try:
                self.ser.close()
            except Exception:  # noqa: BLE001
                pass


def reset_all(readers):
    # CH343 boards reset when the port is opened; an extra RTS pulse causes a
    # second boot in the log. Native-USB and CP210x boards need the manual reset.
    serials = [r.ser for r in readers if (r.ser is not None) and not r.ch343]
    time.sleep(0.4)
    for s in serials:
        s.rts = True
    time.sleep(0.25)
    for s in serials:
        s.rts = False
    time.sleep(0.3)
    for s in serials:
        s.reset_input_buffer()


def open_console_windows(readers):
    """Open visible console windows tailing the captured log files (one per role)."""
    if os.name != "nt":
        print("console windows are only supported on Windows; skipping")
        return
    for r in readers:
        title = "%s %s - live log" % (r.role, r.port)
        cmd = "$Host.UI.RawUI.WindowTitle='%s'; Get-Content -Path '%s' -Wait -Tail 40" % (
            title, r.path)
        try:
            subprocess.Popen(
                ["powershell.exe", "-NoExit", "-Command", cmd],
                creationflags=getattr(subprocess, "CREATE_NEW_CONSOLE", 0),
            )
        except Exception as exc:  # noqa: BLE001
            print("cannot open console window for %s: %r" % (r.role, exc))


def run_capture(minutes, log_dir, ports, windows):
    os.makedirs(log_dir, exist_ok=True)
    readers = []
    for role, default_port, _mac in ROLES:
        port = ports.get(role, default_port)
        path = os.path.join(log_dir, "roles_%s_%s.log" % (role, port))
        with open(path, "wb"):
            pass
        readers.append(Reader(role, port, path))
    for r in readers:
        r.start()
    for r in readers:
        r.ready.wait(3.0)
    errors = [r for r in readers if r.error]
    if errors:
        for r in errors:
            print("cannot open %s: %r" % (r.port, r.error))
        for r in readers:
            r.close()
        return None

    if windows:
        open_console_windows(readers)

    print("resetting boards: " + ", ".join("%s=%s" % (r.role, r.port) for r in readers))
    reset_all(readers)
    started = time.time()
    unlimited = minutes <= 0
    end = None if unlimited else started + minutes * 60.0
    while unlimited or (time.time() < end):
        if unlimited:
            time.sleep(5.0)
        else:
            time.sleep(min(5.0, max(0.0, end - time.time())))
        elapsed = int(time.time() - started)
        if unlimited:
            print("  ... %d s (unlimited)" % elapsed, flush=True)
        else:
            print("  ... %d/%d s" % (elapsed, int(minutes * 60)), flush=True)

    for r in readers:
        r.stop_event.set()
    for r in readers:
        r.join(timeout=2.0)
    for r in readers:
        r.close()

    logs = {}
    for r in readers:
        with open(r.path, "rb") as f:
            logs[r.role] = f.read().decode("utf-8", "replace")
        print("log: (%s) %s (%d bytes)" % (r.role, r.path, os.path.getsize(r.path)))
    return logs


def role_time_ms(text, uptime_seconds):
    return int(round(uptime_seconds * 1000.0))


def parse_channels(logs):
    """Return per-role channel-event lists (time_ms, channel) and max time."""
    events = {role: [] for role, _port, _mac in ROLES}
    end_ms = 0
    for role, _port, _mac in ROLES:
        text = logs.get(role, "")
        for m in ROLE_TS_RE.finditer(text):
            t = int(m.group(2)) * 1000 + int(m.group(3))
            if t > end_ms:
                end_ms = t
        for line in text.splitlines():
            m = re.match(r"^\[(PLAIN1|PLAIN2|STA1|STA2)\s+(\d+)\.(\d{3})\]\s+(.*)$", line)
            if not m:
                continue
            t = int(m.group(2)) * 1000 + int(m.group(3))
            body = m.group(4)
            if role in PLAIN_ROLES:
                mc = re.match(r"channel: (\d+)$", body)
                if mc:
                    events[role].append((t, int(mc.group(1))))
                mc = re.match(r"channel changed: (\d+) -> (\d+)$", body)
                if mc:
                    events[role].append((t, int(mc.group(2))))
                mc = re.match(r"scan done: channel=(\d+)$", body)
                if mc:
                    events[role].append((t, int(mc.group(1))))
            else:
                mc = re.match(r"router channel: (\d+)$", body)
                if mc:
                    events[role].append((t, int(mc.group(1))))
                mc = re.match(r"router channel changed: (\d+) -> (\d+)$", body)
                if mc:
                    events[role].append((t, int(mc.group(2))))
                mc = re.match(r"router reconnected: channel=(\d+)$", body)
                if mc:
                    events[role].append((t, int(mc.group(1))))
    return events, end_ms


def analyze_channel_tracking(logs):
    """Check that PLAIN boards catch every router channel change."""
    events, end_ms = parse_channels(logs)
    details = []
    failed = []

    def observed_within(role, channel, start_ms, window_ms):
        for t, ch in events.get(role, []):
            if ch == channel and start_ms - 5000 <= t <= start_ms + window_ms:
                return t
        return None

    # STA router timeline: only transitions to a new channel are "changes".
    sta_timeline = {}
    for role in STA_ROLES:
        last = None
        timeline = []
        for t, ch in events.get(role, []):
            if ch != last:
                timeline.append((t, ch))
                last = ch
        sta_timeline[role] = timeline

    # Merge STA observations into router-change transitions (time, new channel).
    initial_channels = []
    for role in STA_ROLES:
        if events.get(role):
            initial_channels.append(events[role][0][1])
    merged = []
    for role in STA_ROLES:
        for t, ch in events.get(role, []):
            merged.append((t, ch))
    merged.sort()
    router_changes = []
    last_channel = None
    for t, ch in merged:
        if ch != last_channel:
            router_changes.append((t, ch))
            last_channel = ch

    details.append("STA router timelines: " + "; ".join(
        "%s=%s" % (r, [(t, c) for t, c in sta_timeline[r]]) for r in STA_ROLES))
    details.append("PLAIN channel timelines: " + "; ".join(
        "%s=%s" % (r, [(t, c) for t, c in events.get(r, [])][-12:]) for r in PLAIN_ROLES))

    if len(set(initial_channels)) > 1:
        failed.append("STA boards are on different initial router channels: %s" % initial_channels)
    if not router_changes:
        details.append("router channel changes observed: 0 (manual router change not captured)")
    else:
        details.append("router channel changes observed: %s" % router_changes)

    # Initial channel: both PLAIN boards should catch it (after the first registration).
    for ict, ich in router_changes[:1]:
        for role in PLAIN_ROLES:
            if observed_within(role, ich, 0, max(end_ms, 1)) is None:
                if end_ms < 120000:
                    details.append("%s: initial channel %u catch pending (run too short)" % (role, ich))
                else:
                    failed.append("%s did not catch initial router channel %u" % (role, ich))
            else:
                details.append("%s caught initial router channel %u" % (role, ich))

    # Every subsequent router channel change must be caught by both PLAIN boards
    # (within 90 s; if the run ended earlier, report it as pending).
    for t, ch in router_changes[1:]:
        for role in STA_ROLES:
            if observed_within(role, ch, t, 60000) is None:
                failed.append("%s did not reconnect to router channel %u after change at %.1fs"
                              % (role, ch, t / 1000.0))
        for role in PLAIN_ROLES:
            if observed_within(role, ch, t, 90000) is not None:
                details.append("%s caught router channel %u after change at %.1fs"
                               % (role, ch, t / 1000.0))
            elif end_ms - t < 90000:
                details.append("%s catch of channel %u pending (run ended %.0fs after change)"
                               % (role, ch, (end_ms - t) / 1000.0))
            else:
                failed.append("%s did not catch router channel %u within 90 s (change at %.1fs)"
                              % (role, ch, t / 1000.0))

    return details, failed


def analyze(logs):
    results = []

    def check(cond, label):
        results.append((bool(cond), label))

    def has(role, pattern):
        return re.search(pattern, logs.get(role, "")) is not None

    def count(role, pattern):
        return len(re.findall(pattern, logs.get(role, "")))

    for role, _port, mac in ROLES:
        text = logs.get(role, "")
        expected_macs = ROLE_MACS.get(role, (mac,))
        check(any(("MAC %s" % m) in text for m in expected_macs),
              "%s: role selected for MAC %s" % (role, " or ".join(expected_macs)))
        check(len(re.findall(r"===== ESP-NOW role test start =====", text)) == 1,
              "%s: started exactly once (no unexpected reboot)" % role)
        check(not CRASH_RE.search(text), "%s: no panic/crash" % role)
        check(has(role, r"espnowAPI::init: Ok"), "%s: espnow init succeeds" % role)
        check(has(role, r"initial whitelist cleared"), "%s: initial whitelist cleared" % role)
        check(has(role, r"register: window 75 s once per 300 s slot"),
              "%s: random 75 s registration schedule is active" % role)
        check(has(role, r"cycle: register \(75 s\) -> Ok"), "%s: 75 s registration starts" % role)
        check(has(role, r"state: Registering"), "%s: registration window opened" % role)
        expected_wl = 600 + len(ROLES) - 1 + len(EXTRA_PEERS)
        check(has(role, r'SPIFFS partition "spiffs" is not mounted'),
              "%s: development mode works in RAM (SPIFFS not mounted)" % role)
        check(has(role, r"not saving \(RAM only\)"),
              "%s: whitelist save is skipped without SPIFFS" % role)
        check(has(role, r"RX registration: request from [0-9A-F:]+, signature OK, whitelist: %d addresses" % expected_wl),
              "%s: RAM whitelist has %d addresses" % (role, expected_wl))
        check(not has(role, r"whitelist saved to SPIFFS"),
              "%s: nothing is written to SPIFFS in development mode" % role)
        check(has(role, r"whitelist sync: start round"), "%s: whitelist sync rounds run" % role)
        check(has(role, r"whitelist sync: TX list broadcast"),
              "%s: responds with a broadcast whitelist to sync requests" % role)
        check(has(role, r"whitelist sync: from \S+: received \d+, added \d+, total \d+"),
              "%s: merges a received whitelist frame" % role)

    # STA boards: router connection and automatic reconnection after channel changes.
    for role in STA_ROLES:
        check(has(role, r"connected to router: yes"), "%s: connected to router Asterix" % role)
        check(has(role, r"router reconnected: channel=\d+"),
              "%s: automatically reconnected to the router" % role)
        check(has(role, r"router link lost, reconnecting"), "%s: detected router link loss" % role)
        check(has(role, r"cycle: register \(75 s\) -> Ok"), "%s: registration cycle runs" % role)
        check(not has(role, r"channel is set by the AP"),
              "%s: does not try to change the channel while connected to the router" % role)
    for role in PLAIN_ROLES:
        check(has(role, r"channel: \d+"), "%s: started on a channel" % role)
        check(has(role, r"ManagerChannelScan: timer expired, starting channel scan"),
              "%s: ManagerChannelScan decides to start the scan automatically" % role)
        check(has(role, r"state: Scanning"), "%s: automatic scan puts the manager in Scanning" % role)
        check(has(role, r"scan done: channel=\d+"), "%s: scans finish on a channel" % role)
        check(has(role, r"nearby-peer response from (D8:85:AC:CA:10:04|4C:C3:82:C3:21:00), .*from router"),
              "%s: heard a whitelisted STA peer on its router channel (from router)" % role)

    details, channel_failures = analyze_channel_tracking(logs)
    for f in channel_failures:
        check(False, f)

    failed = [label for ok, label in results if not ok]
    print("\n===== channel tracking =====")
    for line in details:
        print("  " + line)
    print("\n===== role test assertions =====")
    for ok, label in results:
        print("  [%s] %s" % ("PASS" if ok else "FAIL", label))
    print("\n===== role tests: %d passed, %d failed =====" % (len(results) - len(failed), len(failed)))
    print("[ROLES DONE] failures=%d" % len(failed))
    return len(failed)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--minutes", type=float, default=60.0,
                        help="capture duration in minutes; 0 = unlimited until stopped")
    parser.add_argument("--log-dir", default=os.path.join(os.path.expanduser("~"), "roles_logs"))
    parser.add_argument("--ports", default="COM11,COM12,COM13",
                        help="comma-separated PLAIN1,STA1,PLAIN2[,STA2] ports")
    parser.add_argument("--extra-peers", default="",
                        help="comma-separated MACs of extra on-air boards without serial capture (old firmware)")
    parser.add_argument("--windows", action="store_true",
                        help="open four console windows tailing the live logs")
    args = parser.parse_args()

    global ROLES, PLAIN_ROLES, STA_ROLES, EXTRA_PEERS
    p = [x.strip() for x in args.ports.split(",")]
    if len(p) not in (3, 4):
        parser.error("--ports needs 3 or 4 entries: PLAIN1,STA1,PLAIN2[,STA2]")
    ROLES = ALL_ROLES[:len(p)]
    PLAIN_ROLES = tuple(r[0] for r in ROLES if r[0].startswith("PLAIN"))
    STA_ROLES = tuple(r[0] for r in ROLES if r[0].startswith("STA"))
    EXTRA_PEERS = tuple(x.strip().upper() for x in args.extra_peers.split(",") if x.strip())
    ports = {r[0]: p[i] for i, r in enumerate(ROLES)}
    logs = run_capture(args.minutes, args.log_dir, ports, args.windows)
    if logs is None:
        return 2
    return 1 if analyze(logs) else 0


if __name__ == "__main__":
    sys.exit(main())
