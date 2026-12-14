# ESP-NOW tests — findings

Current "what works / what changed / what remains" extract. The latest hardware run
is the 3-board role run of 2026-12-14 (2 min, new architecture and whitelist protocol).
Older 4-board numbers are kept only as history.

## Verified working

* **Host tests**: **3/3** — `ManagerChannelScan`, `testChannelScanDecisions`,
  `NetworkCommandBuilder` (incl. new whitelist request/response and 20-entry batches).
* **Target tests** (single S3, 9 tests): the app with updated whitelist tests
  **builds**; last recorded hardware run was **9/9** before the whitelist protocol
  simplification. Re-run is pending.
* **Role run 2026-12-14** (3 S3 boards: PLAIN1 COM11, STA1 COM12, PLAIN2 COM13;
  2 minutes; router channel 4; run4): **48 passed, 0 failed**.
  * all three nodes registered: whitelist saved with **2 addresses** each;
  * whitelist sync over the new format: rounds ran, `TX list to …` and
    `from …: received 2, added 0, total 2` observed;
  * STA1 connected to router channel 4 and reconnected after the registration window;
  * both PLAIN boards auto-scanned by `ManagerChannelScan: timer expired`, entered
    `Scanning`, caught the initial router channel **4** at ~72.5 s and logged
    `scan done` / `channel changed`;
  * no panics, no unexpected reboots, one boot per board;
  * **0** `Haven't to connect to a suitable AP now!` lines on all boards after
    switching STA state to Wi-Fi events.
* **Historical** (old firmware, before auto-scan and the simplified whitelist):
  4-board 866 s run — 60/60, router channels 2→12→5→9→3→1→10→13→4; peer table limit,
  grace window, AP-only timer reset and cross-chip registration were validated then.
  Those results do not directly cover the current protocol.

## Changed in this round

1. **Architecture cleanup**:
   * public headers are only `include/espnow_api.h` and `include/espnow_result.h`;
     all internal headers moved to `private_include/` with `PRIV_INCLUDE_DIRS`;
   * `espnowAPI` calls only `ManagerEspNow`; `setCountry()` is routed through
     `ManagerEspNow::setCountry()` → `EspNowLink` (country config remained in Link);
   * removed public `scanChannels()` and `NeedScan`; explicit scan is private and
     reachable only through `friend class EspNowTestAccess`;
   * `ManagerChannelScan` owns scan policy (timer/reset/timeout/allowed/peers/channel
     choice); `ManagerEspNow` only feeds events, asks `needScan()` and executes;
   * `main` uses only the public API (local log macro, no internal headers).
2. **Auto scan**: `begin()` starts a scan after the configured timeout without
   AP-source replies from whitelisted peers; 600 ms grace after the last channel; a
   connected STA never scans; role firmware has no manual/periodic scans.
3. **Whitelist simplification**:
   * `WhitelistCollector`, chunk indices/counts, pending-request matching, generation
     counter, timeouts and wait loops removed;
   * request = `cmd + id` (5 B, unsigned by design); response = `cmd + id + up to 20
     MACs` (max 165 B, unsigned by design);
   * response is sent point-to-point to the requester; sender must already be in the
     receiver's whitelist for both request and response;
   * each received frame is merged into `std::set` immediately (duplicates ignored),
     own MAC and zeros skipped, cap 200, NVS save when something was added;
   * `TX list to …` / `from … received …, added …, total …` logs added for tests.
4. **Unicast peer FIFO of 5**: `EspNowLink` keeps the last 5 added destinations
   (`std::deque`). Adding an absent peer evicts the oldest when full; `sendTo` ensures
   the peer in the same buffer. The reply sender stays in the buffer and is evicted by
   later additions; `removeUnicastPeer` exists but only acts when the buffer is full
   (5). Send-callback tracking and the wait-before-remove logic were removed.
5. **Tests/tooling**:
   * `run_roles.py` supports 3 or 4 boards (`--ports`), dynamic whitelist count
     (`boards - 1`), new whitelist logs and dynamic STA set; default is 3 boards;
   * host/target protocol tests updated to the new frame format;
   * `tests/roles/__pycache__` and `*.pyc` ignored.
6. **Flashing pitfall**: a failed fast-reflash verification made us reflash COM12 and
   COM13 after the last board had been signed, so STA1 ran a PLAIN2-signed image and
   its registration signature was rejected. Re-signing and reflashing only COM12 fixed
   it. Always sign → build → flash each board immediately.
7. **Wi-Fi warning spam**: `EspNowLink::isStaConnected()` used to call
   `esp_wifi_sta_get_ap_info()` on every `begin()` (and role firmware polled it every
   50 ms), which makes the IDF Wi-Fi driver print `Haven't to connect to a suitable AP
   now!` continuously while the STA is not connected. STA state is now tracked only
   from `WIFI_EVENT_STA_CONNECTED` / `WIFI_EVENT_STA_DISCONNECTED`; the role test uses
   its own event handler too. Verified: 0 warnings in run4, 48/48.

## Remaining / not covered

1. **Dynamic router channel changes on the new architecture**: the 2-minute run only
   caught the initial channel 4. Reconnect and PLAIN catch-up after a real channel
   change (the 600 ms grace path, 12 s timer expiry) still need a longer run with
   manual router channel changes.
2. **FIFO peer buffer >5 and `removeUnicastPeer`**: with 3 boards there are only 2
   peers, so eviction of the oldest and the "remove only when full" path are not
   exercised. Needs 6+ nodes or a focused test/harness.
3. **Whitelist without signature**: intentional; trust is only "MAC is in my
   whitelist". A spoofed whitelisted MAC could read/contribute lists; keep in mind if
   the threat model changes.
4. **Target tests re-run** on hardware after the new whitelist protocol; host tests
   already pass.
5. **Existing Wi-Fi reuse** (AP/STA already initialized → `WifiInitFailed`) and
   **AP-client tracking** remain open from earlier rounds.
6. **Classic ESP32 WROOM** reacts slower to router changes (up to ~7.5 s earlier);
   not part of the latest 3-board run.
7. **Production timing soak**: 30-min whitelist sync, 60 s discovery / 180 s scan
   timeout, 30 s+ registration cycles — not soaked; tests use 15 s / 4 s / 12 s.
8. **Peer table with large whitelists**: FIFO-5 means requests/responses to >5
   destinations evict peers continuously; large-whitelist sync is not stress-tested.
9. **Host PC note**: during earlier runs the test PC hit Windows bugchecks (`0xD1`,
   `0x50`) with Driver Verifier enabled; the ESP boards themselves showed no panics.
   This is a host-environment issue, not an ESP-NOW firmware crash.

## Artifacts

* Workspace `espnow_logs/roles_3board_run4/` — latest 3-board run (2 min, 48/48,
  no Wi-Fi warning spam):
  `roles_PLAIN1_COM11.log`, `roles_STA1_COM12.log`, `roles_PLAIN2_COM13.log`.
* Workspace `espnow_logs/roles_3board_run3/` — previous 3-board run (48/48) before
  the event-driven STA state fix.
* Workspace `espnow_logs/roles_3board_run2/` — interrupted run (PC bugcheck at start).
* `espnow_logs/channel/` — historical 866 s 4-board run (old firmware).
* `tests/target`, `tests/host`, `tests/roles`, `tests/roles_esp32` — current test
  sources; [README.md](README.md) — how to run.
