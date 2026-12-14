# ESP-NOW tests

| Level | Where | Hardware | What it covers |
|---|---|---|---|
| Host | `tests/host/` | none | `ManagerChannelScan` decisions, new whitelist frame builder |
| Target | `tests/target/` | one ESP32-S3 | protocol, config, signature, Wi-Fi preconditions/state changes, lifecycle |
| Roles | `tests/roles/`, `tests/roles_esp32/` | 3 or 4 boards | registration, whitelist sync, auto-scan, router channel tracking |

## Board roles (channel-tracking scenario)

| Role | Port | MAC | Board | Behavior |
|---|---|---|---|---|
| `PLAIN1` (node A) | COM11 | `D8:85:AC:CB:22:04` | ESP32-S3 | no router; follows the router channel via automatic `ManagerChannelScan` |
| `STA1` (node B) | COM12 | `D8:85:AC:CA:10:04` | ESP32-S3 | connected to router `Asterix`/`09090909`; auto-reconnects on channel change |
| `PLAIN2` (node C) | COM13 | `D8:85:AC:CB:91:44` | ESP32-S3 | no router; follows the router channel via automatic `ManagerChannelScan` |
| `STA2` (node D, optional) | COM3 | `4C:C3:82:C3:21:00` | ESP32 WROOM (ESP32-D0WD-V3) | connected to router; auto-reconnects on channel change |

The S3 boards use the same firmware; the role is selected by MAC. `STA2` is optional:
`run_roles.py --ports COM11,COM12,COM13` runs the 3-board scenario, and adding COM3
runs the 4-board one. The WROOM build is a separate target (`tests/roles_esp32`, target
`esp32`, UART console) and includes the same `tests/roles/main/role_main.cpp`.

Every board embeds its own manufacturer signature: **sign for the board MAC, build and
flash that board immediately**. Do not sign board A, sign board B, and then reflash
several boards: after the last build every board receives the last signature (this
caused a false registration failure during the first 3-board run).

```powershell
powershell -ExecutionPolicy Bypass -File D:\MIDCA_IDF\Ed25519\tools\sign_mac.ps1 `
    -Mac <BOARD_MAC> -OutDir D:\MIDCA_IDF\ESP_NOW\managed_components\ed25519\certs
```

## API used by the role tests

```cpp
espnowAPI::setCountry("BY");                  // public: 2.4 GHz country (channels 12/13)
EspNowTestAccess::setScanInterval(4000);      // test-only: discovery 4 s -> scan timeout 12 s
EspNowTestAccess::setWhitelistSyncInterval(15); // test-only: production default 1800 s
```

`setCountry()` is public and must be called before `init()`. The interval overrides and
`EspNowTestAccess::scanChannels()` are **not** public API: `ManagerEspNow` declares
`friend class EspNowTestAccess`; tests include `tests/test_access.h`.

## Role test (3 or 4 boards, channel tracking)

```powershell
# sign -> build -> flash each board separately (COM11, COM12, COM13; optionally COM3)
idf.py -C tests/roles set-target esp32s3
idf.py -C tests/roles build
idf.py -C tests/roles -p COM11 flash
# ... repeat sign + build + flash for COM12 and COM13 (new signature each time)

# run: 3 boards (default) or 4 boards with --ports COM11,COM12,COM13,COM3
D:\Espressif\tools\python\v6.1\venv\Scripts\python.exe tests\roles\run_roles.py `
    --minutes 2 --ports COM11,COM12,COM13 --log-dir espnow_logs\roles_3board
```

Firmware behavior:

* all nodes clear the whitelist once at startup and register for **30 s** at
  25 s + n×120 s; the registration window uses the common rendezvous channel 1, so
  boards on different channels (PLAIN on 7, STA connected to the router) can register;
* **STA boards**: connect to router `Asterix`/`09090909`; on link loss (router channel
  change, registration disconnect, router reboot) they call `esp_wifi_connect()`
  automatically and log `router reconnected` / `router channel changed: old -> new`;
* **PLAIN boards**: no router. After registration the whitelist is non-empty and the
  `ManagerChannelScan` timer starts; when it expires (12 s without an AP-source reply
  from a whitelisted peer), the manager starts a scan automatically. During the scan
  the PLAIN learns the router channel from whitelisted STA peers' discovery responses
  (`channel = N (from router)`), switches to it and logs `scan done: channel=N` /
  `channel changed: old -> new`. There are no manual/periodic scans in the role
  firmware any more;
* whitelist sync runs every 15 s (test period) using the new simple protocol (see
  below) and persists new MACs to NVS;
* a **600 ms grace window** after the last scanned channel keeps the manager in
  `Scanning` so late discovery responses still take part in the channel choice.

The analyzer supports 3 or 4 boards, expects `boards - 1` whitelist entries per node,
checks registration, whitelist sync (`TX list to`, `from … received/added/total`), STA
reconnect/link loss, automatic PLAIN scans and channel catch-up. The 3-board run has 48
assertions (`[ROLES DONE] failures=0`).

### Latest run (2026-12-14, 3 boards, 2 min)

`PLAIN1 (COM11)`, `STA1 (COM12)`, `PLAIN2 (COM13)`; router channel **4**:
**48 passed, 0 failed**.

* All three nodes registered: whitelist saved with **2 addresses**; whitelist sync
  rounds ran; `TX list to` and `from … received 2, added 0, total 2` observed.
* STA1 connected to router channel 4 and reconnected after the registration window.
* Both PLAIN boards auto-scanned (`ManagerChannelScan: timer expired` → `Scanning`)
  and caught the initial router channel **4** at ~72.5 s; both logged
  `channel changed`/`scan done`.
* No panics or unexpected reboots.

This short run did **not** change the router channel and did not involve more than 5
peers, so dynamic channel tracking and FIFO-peer eviction are still open (see
[FINDINGS.md](FINDINGS.md)).

### Earlier run (historical, old firmware)

An 866 s 4-board run with the previous (manual/periodic scans, chunked+signed
whitelist) firmware reached 60/60 across 9 router channels. It is kept as history only;
the current code uses `ManagerChannelScan` auto-scan and the simplified whitelist.

## Target tests (single board)

`tests/target` is a standalone ESP-IDF app with a custom runner (no Unity). Default
board: COM11.

```powershell
idf.py -C tests/target set-target esp32s3
idf.py -C tests/target -p COM11 build flash monitor
```

Tests (9): protocol incl. whitelist request/response frames; config/result texts;
channel-scan registry; embedded signature; pre-existing softAP (no client) →
`WifiInitFailed`, AP survives; pre-existing STA connected to `Asterix` →
`WifiInitFailed`, connection survives; initialized-not-started → `WifiInitFailed`;
softAP raised after init, then STA connects to router → scan cannot change the AP
channel; lifecycle (invalid core, scan, 2 s registration window, restart, clear during
window, re-init, scan after re-init). Country is set via `espnowAPI::setCountry("BY")`.

Status: the app (updated for the new whitelist frames) **builds**; last recorded
hardware result was **9/9** before the whitelist protocol simplification — re-run is
pending. Test-side explicit scans use `EspNowTestAccess::scanChannels()`.

## Host tests

```powershell
powershell -ExecutionPolicy Bypass -File tests\host\run_host_tests.ps1
```

3 tests: `ManagerChannelScan`, `testChannelScanDecisions`, `NetworkCommandBuilder`
(incl. new whitelist request/response and 20-entry batch). Last recorded result:
**3/3** (`[host] PASSED`).

## OpenOCD liveness

```powershell
D:\Espressif\tools\python\v6.1\venv\Scripts\python.exe tests\roles\ocd_watch.py `
    --minutes 90 --interval 30 --log espnow_logs\channel\ocd_watch.log
```

Checks `PLAIN1` (COM11), `STA1` (COM12) and `PLAIN2` (COM13) through the built-in
USB-JTAG (`adapter serial <MAC>`), reads the target table and expects
`esp32s3.cpu0=running, esp32s3.cpu1=running`. The WROOM has no built-in USB-JTAG and
is checked via its UART log.

## Whitelist synchronization (current)

Commands 5 (`WhitelistRequest`, 5 B: `cmd + id`) and 6 (`WhitelistResponse`, 5 + 8×N
B, up to 20 non-zero MACs per frame = 165 B max). **No chunk metadata and no signature**
— intentional simplification; receivers accept both commands only from a MAC in their
whitelist.

* The sync task sends a request to every whitelisted peer every 30 min (15 s in
  tests) and does not wait for replies.
* A responder snapshots its whitelist (mutex released before sending), splits it into
  batches of 20 and sends each batch point-to-point to the requester. Every batch is a
  separate frame with the same request id; missing frames are filled in the next round.
* The requester merges each frame immediately into `std::set` (duplicates ignored),
  skips its own MAC and zeros, caps at `max_whitelist` (200) and saves to NVS when
  something was added.
* `EspNowLink` keeps the **last 5 added unicast destinations** in a FIFO (`std::deque`).
  A new peer evicts the oldest when the buffer is full; the whitelist requester is
  added before the reply and stays until evicted. `removeUnicastPeer(mac)` only acts
  when the buffer is full (5); otherwise it is a no-op.

See [FINDINGS.md](FINDINGS.md) for what works, what changed and what remains.
