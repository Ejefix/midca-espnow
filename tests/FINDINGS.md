# ESP-NOW tests — findings

Current extract after the 2026-12-14 work (architecture cleanup, simplified whitelist,
optional SPIFFS storage, 4-board RAM-only run). Older numbers are historical.

## Verified working

* **Host tests**: **3/3** — `ManagerChannelScan`, `testChannelScanDecisions`,
  `NetworkCommandBuilder` (new whitelist frames, 20-entry batches).
* **Target tests** (single S3, 9 tests): app **builds** after the whitelist changes;
  last recorded hardware result was **9/9** before the protocol simplification — a
  hardware re-run is still pending.
* **Role run 2026-12-14, 2 min, RAM-only** — **80 passed, 0 failed**:
  * captured boards: `PLAIN1 (COM8, new S3 CH343, MAC D8:85:AC:CB:24:00)`,
    `STA1 (COM12)`, `PLAIN2 (COM13)`, `STA2 (COM3, WROOM)`;
  * extra on-air board: old firmware `PLAIN1 (COM11, MAC D8:85:AC:CB:22:04)`, not
    captured over serial; whitelist on every captured board = **4 addresses**;
  * SPIFFS is **not mounted** (development/RAM-only): expected warnings
    `SPIFFS partition "spiffs" is not mounted; starting empty (RAM only)` and
    `... not saving (RAM only)`; no `whitelist saved to SPIFFS` lines;
  * periodic clear before each registration cycle (`cycle: periodic whitelist cleared`),
    whitelist rebuilt to 4; registration 30 s; sync every 15 s
    (`TX list to …`, `from … received 4, added 0, total 4`);
  * auto-scan: `ManagerChannelScan: timer expired`; both PLAIN boards caught the
    initial router channel 4 at ~72.5 s;
  * no panics, no unexpected reboots, exactly one role-test start per captured board.
* **Overnight run**: 600 min started 2026-12-14 23:46 on the same setup; logs in the
  workspace `espnow_logs/overnight_20261214/` (per-board logs + `run.out`). Analysis
  pending (next day).
* **Previous (historical)**: 3-board run 48/48 (before SPIFFS/old-peer changes); old
  firmware 4-board 866 s run 60/60 (chunked/signed whitelist, periodic scans).

## Changed in this round

1. **Architecture**: public headers only `espnow_api.h`/`espnow_result.h`; internal
   headers in `private_include/`; `ManagerChannelScan` owns scan policy; `NeedScan` and
   public `scanChannels()` removed; test hooks via `EspNowTestAccess`.
2. **Whitelist protocol**: request 5 B; response up to 20 MACs (165 B max), no chunk
   metadata and no signature (intentional); incremental merge into `std::set`; own MAC
   and zeros skipped; cap 200. Only whitelisted senders are accepted.
3. **Whitelist storage**: back to **optional SPIFFS file**
   `/spiffs/whitelistEspNow.bin` (`"WLST"` + version + uint16 count + 6-byte MACs;
   max ~1.2 KB at 200 entries). The component never mounts SPIFFS:
   * mounted → read/write; missing/corrupt file → warning, empty; write error → dirty,
     retry every 10 s in `begin()` and in destructor;
   * not mounted → warning, RAM-only; load starts empty, save does nothing.
   The earlier NVS/dedicated-partition experiment was removed (no `partitions.csv`, no
   extra partition requirement in the API). Default NVS remains only for Wi-Fi/system.
4. **Tests/development mode**: `main`/target/roles intentionally do **not** mount
   SPIFFS; no `spiffs` partition is required. The role firmware periodically clears the
   whitelist before each registration cycle.
5. **Unicast peer FIFO of 5**: `EspNowLink` keeps the last 5 added destinations; adding
   an absent peer evicts the oldest when full; `removeUnicastPeer` acts only when the
   buffer is full; the reply sender stays until evicted.
6. **STA state by events**: `isStaConnected()` uses `WIFI_EVENT_STA_CONNECTED/DISCONNECTED`
   instead of querying `esp_wifi_sta_get_ap_info()` every `begin()`; this removed the
   `Haven't to connect to a suitable AP now!` spam (0 lines in run4). Role firmware uses
   its own Wi-Fi event handler too.
7. **4-board tooling**: COM8 (new S3, CH343, MAC `D8:85:AC:CB:24:00`) recognized as
   PLAIN1; S3 role build uses primary UART0 + secondary USB-Serial-JTAG (COM8 + COM12/13);
   `--extra-peers` accounts for the old on-air board; CH343 boards skip the manual RTS
   reset in `run_roles.py` (port open already resets), avoiding a double boot log.
8. **Flashing**: always sign → build → flash each board immediately; a fast-reflash
   verify warning requires re-signing that board before retrying (otherwise the last
   signed image ends up on several boards).

## Remaining / not covered

1. **Optional SPIFFS persistence** was not exercised on hardware in the latest run
   (SPIFFS intentionally not mounted). Need a run with a `spiffs` partition + app mount
   to verify load/save/corrupt-file/retry.
2. **Dynamic router channel changes** on the new auto-scan architecture; short runs
   only caught the initial channel 4.
3. **FIFO-5 eviction / `removeUnicastPeer`**: 5 nodes on air are below the buffer limit.
4. **Target tests re-run** on hardware (9 tests) after whitelist/SPIFFS changes.
5. **Old COM11 board** stays on old firmware; when reconnected it should be reflashed
   (new code, no SPIFFS mount).
6. **AP-client tracking and pre-existing Wi-Fi reuse** remain open from earlier rounds.
7. **Production timing soak** (30-min sync, 60 s discovery, 180 s scan timeout, 30 s+
   registration) and large whitelists (>20 MAC, >5 peers) are not soaked.
8. **Host environment**: the test PC had Windows bugchecks (`0xD1`, `0x50`) with Driver
   Verifier enabled; ESP boards showed no panics. If the overnight run stops, check
   whether the PC rebooted.
9. **Store-and-forward / atomic write**: SPIFFS write is direct; power loss during
   write can leave a corrupt file, which is handled on load as a warning + empty list.

## Artifacts

* Workspace `espnow_logs/overnight_20261214/` — 600-min overnight run (4 captured
  boards + old on-air peer, RAM-only): `roles_PLAIN1_COM8.log`,
  `roles_STA1_COM12.log`, `roles_PLAIN2_COM13.log`, `roles_STA2_COM3.log`,
  `run.out`, `run.err`, `run_info.txt`, `NOTES.md`.
* `espnow_logs/overnight_20261214_partial/` — initial 10-min partial run (stopped after
  discovering the old on-air peer; kept for history).
* `espnow_logs/roles_4board_ram3/` — 2-min RAM-only sanity run: 80/80.
* `espnow_logs/roles_3board_run4/` — earlier 3-board run: 48/48 (event-driven STA state).
* `tests/target`, `tests/host`, `tests/roles`, `tests/roles_esp32` — test sources;
  [README.md](README.md) — how to run.
