# ESP-NOW tests

| Level | Where | Hardware | What it covers |
|---|---|---|---|
| Host | `tests/host/` | none | `ManagerChannelScan` decisions, new whitelist frame builder |
| Target | `tests/target/` | one ESP32-S3 | protocol, config, signature, Wi-Fi preconditions/state changes, lifecycle |
| Roles | `tests/roles/`, `tests/roles_esp32/` | 3 or 4 captured boards (+ optional on-air board) | registration, whitelist sync, auto-scan, periodic whitelist clear, router channel tracking |

## Board roles (channel-tracking scenario)

| Role | Port | MAC | Board | Behavior |
|---|---|---|---|---|
| `PLAIN1` (node A) | COM8 or COM11 | `D8:85:AC:CB:24:00` (COM8, CH343) or `D8:85:AC:CB:22:04` (COM11, native USB) | ESP32-S3 | no router; follows the router channel via automatic `ManagerChannelScan` |
| `STA1` (node B) | COM12 | `D8:85:AC:CA:10:04` | ESP32-S3 | connected to router `Asterix`/`09090909`; auto-reconnects on channel change |
| `PLAIN2` (node C) | COM13 | `D8:85:AC:CB:91:44` | ESP32-S3 | no router; follows the router channel via automatic `ManagerChannelScan` |
| `STA2` (node D, optional) | COM3 | `4C:C3:82:C3:21:00` | ESP32 WROOM (ESP32-D0WD-V3) | connected to router; auto-reconnects on channel change |

The S3 boards use the same firmware; the role is selected by MAC (two PLAIN1 MACs are
recognized: COM8 with CH343 UART and COM11 with native USB). `STA2` is optional.
The S3 role build uses **two consoles**: primary UART0 (CH343, COM8) plus secondary
USB-Serial-JTAG (COM12/COM13); the WROOM build (`tests/roles_esp32`, `esp32`, UART)
includes the same `tests/roles/main/role_main.cpp`.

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

# 4 captured boards + old-firmware board on air (not captured)
D:\Espressif\tools\python\v6.1\venv\Scripts\python.exe tests\roles\run_roles.py `
    --minutes 2 --ports COM8,COM12,COM13,COM3 --extra-peers D8:85:AC:CB:22:04 `
    --log-dir espnow_logs\roles_4board
```

Firmware behavior:

* **development/RAM-only mode**: the role firmware does **not** mount SPIFFS. All
  nodes print `SPIFFS partition "spiffs" is not mounted; starting empty (RAM only)` on
  load and `... not saving (RAM only)` on save; nothing is written to flash. This is
  intentional so old files do not interfere between runs;
* all nodes clear the whitelist once at startup, then **once per hour**
  (`cycle: periodic whitelist cleared`); registration is one **75 s** window per
  5-minute slot at a **random** offset (0…225 s), not a fixed 30 s/120 s cycle; the
  registration window uses the common rendezvous channel 1;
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
* whitelist sync runs every 15 s: one broadcast request, every whitelisted receiver
  answers with broadcast frames; the role test uses the fixed 600-MAC fixture from
  `tests/whitelist_fixture.h` so all boards exchange the same constant list; in
  RAM-only mode new MACs stay in `std::set` (no file/NVS writes);
* a **600 ms grace window** after the last scanned channel keeps the manager in
  `Scanning` so late discovery responses still take part in the channel choice.

The analyzer supports 3 or 4 captured boards; in the fixture harness it expects
`600 + captured boards - 1 + extra peers` whitelist entries per node (604 for four
cabled boards + one on-air board), checks random registration, RAM-only warnings,
broadcast whitelist sync (`TX list broadcast`, `from … received/added/total`), STA
reconnect/link loss, automatic PLAIN scans and channel catch-up. `--minutes 0` runs
until stopped. Historical examples:

* 4 captured boards + 1 old-firmware board on air: **80 assertions**, see below;
* 3 captured boards (no extra peer): **48 assertions**.

### Latest short run (2026-12-14, 4 boards + old-firmware peer, 2 min)

`PLAIN1 (COM8, CH343)`, `STA1 (COM12)`, `PLAIN2 (COM13)`, `STA2 (COM3 WROOM)` plus
old-firmware `PLAIN1 (COM11, not captured, on air)`; router channel **4**:
**80 passed, 0 failed**.

* All nodes registered in RAM: whitelist has **4 addresses** (3 captured peers + old
  board); no `whitelist saved to SPIFFS` lines; SPIFFS not-mounted warnings present.
* Periodic clear ran before the registration window; whitelist was rebuilt to 4.
* STA1/STA2 connected to router channel 4 and reconnected after the registration window.
* Both PLAIN boards auto-scanned (`ManagerChannelScan: timer expired` → `Scanning`)
  and caught the initial router channel **4** at ~72.5 s; both logged
  `channel changed`/`scan done`.
* No panics or unexpected reboots.

### Overnight run

A 600-minute run with the same setup was started on 2026-12-14 23:46 and leaves logs
in the workspace `espnow_logs/overnight_20261214/` (per-board logs + `run.out`).
This short run did **not** change the router channel; dynamic channel tracking and
FIFO-5 eviction are still open (see [FINDINGS.md](FINDINGS.md)).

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
pending. The target test app also does not mount SPIFFS (RAM-only whitelist).
Test-side explicit scans use `EspNowTestAccess::scanChannels()`.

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
  batches of up to 150 and sends each batch point-to-point to the requester. Every batch is a
  separate frame with the same request id; missing frames are filled in the next round.
* The requester merges each frame immediately into `std::set` (duplicates ignored),
  skips its own MAC and zeros, caps at `max_whitelist` (1000) and calls `saveWhitelist()`
  when something was added. `saveWhitelist()` writes the SPIFFS file only if the
  application mounted it; otherwise it logs `not saving (RAM only)` and keeps the list
  in RAM.
* `EspNowLink` keeps the **last 5 added unicast destinations** in a FIFO (`std::deque`).
  A new peer evicts the oldest when the buffer is full; the whitelist requester is
  added before the reply and stays until evicted. `removeUnicastPeer(mac)` only acts
  when the buffer is full (5); otherwise it is a no-op.

See [FINDINGS.md](FINDINGS.md) for what works, what changed and what remains.
