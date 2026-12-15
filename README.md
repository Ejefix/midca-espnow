# ESP-NOW — link, registration and manufacturer check

**English** | [Русский](README.ru.md)

Part of the [MIDCA](https://midca.by/en/) project — open components of the MIDCA control system.

## Features

- `espnowAPI::init(core)` — bring up Wi-Fi STA + ESP-NOW on the given core (0 or 1).
- `espnowAPI::begin()` — process received frames and feed the scan decision (call in a loop).
- `espnowAPI::registerESP()` — open a registration window.
- `espnowAPI::clearWhitelist()` — erase the whitelist.
- `espnowAPI::setCountry("BY")` — 2.4 GHz country code (needed for channels 12/13).
- Automatic channel scanning: `ManagerChannelScan` decides when a scan is needed, `ManagerEspNow` starts it; the application only observes the state returned by `begin()`.
- Whitelist limit: up to 1000 MAC addresses (`espnowAPI::max_whitelist`); the list is synchronized between registered peers and can optionally be persisted in a SPIFFS file when the application mounts SPIFFS.
- Boot self-check: `ed25519API::signature()` + `ed25519API::verify(ownId, sig)`.
  On mismatch it prints `[ALERT ESPNOW]` and stops — the firmware is for another board.

## Architecture

The public include directory contains only `espnow_api.h` and `espnow_result.h`.
Everything else lives in `private_include/` (`PRIV_INCLUDE_DIRS`), so the consumer
cannot reach internal classes or methods.

| Class | Responsibility |
|---|---|
| `espnowAPI` (`espnow_api.h`) | Public facade: init/begin/registerESP/clearWhitelist/setCountry, task-stack and whitelist-limit constants. |
| `ManagerEspNow` | Main manager: tasks (discovery, registration, channel change, whitelist sync), frame dispatch, whitelist storage/merge, protocol handlers, link lifecycle. Only this class is exposed through the facade. |
| `ManagerChannelScan` | Scan policy: stores the "no peer reply" timer and the scan timeout; peer replies reset the timer; `needScan()` says when a scan is required; `selectChannel()` chooses the target channel. Channel policy is not in `ManagerEspNow`. |
| `EspNowLink` | Transport only: Wi-Fi STA + ESP-NOW, broadcast/unicast send, receive queue, STA connection state, country, ESP-NOW unicast peer buffer. Knows nothing about frames or scan policy. |
| `NetworkCommandBuilder` | Stateless frame builder for requests/responses and whitelist batches. |

Test-only hooks are not public: `ManagerEspNow` declares `friend class EspNowTestAccess`
(defined in `tests/test_access.h`); tests use it to shorten timers and trigger an
explicit scan.

## Auto scan (ManagerChannelScan)

- `setScanAllowed(!staConnected)`, `setPeersPresent(!whitelistEmpty)`, `setScanTimeout(3 × discovery period)`.
- STA connection state comes from `WIFI_EVENT_STA_CONNECTED` / `WIFI_EVENT_STA_DISCONNECTED`; `isStaConnected()` does not query `esp_wifi_sta_get_ap_info()` per `begin()` (that made the IDF driver spam `Haven't to connect to a suitable AP now!` every loop while disconnected).
- Peer replies from an access point reset the timer; other traffic does not.
- When `scanAllowed && peersPresent && timer expired`, `begin()` logs
  `ManagerChannelScan: timer expired, starting channel scan` and calls `startScan()`.
- After the last scanned channel there is a 600 ms grace window (still `Scanning`) so
  late discovery replies take part in the channel choice.
- A connected STA never starts a scan (the AP defines its channel).
- Explicit scan is internal/test-only (`EspNowTestAccess::scanChannels()`); there is no
  public `scanChannels()` and no `NeedScan` state.

## Whitelist exchange

Protocol (commands 5 and 6; both sent **broadcast**):

- `WhitelistRequest (5)`: `cmd + id` (5 bytes). Deliberately unsigned; the receiver
  accepts it only from a MAC that is already in its whitelist.
- `WhitelistResponse (6)`: `cmd + id + up to 150 non-zero MACs` (5 + 8 × N bytes, max
  1205 bytes; fits ESP-NOW v2's 1470-byte payload). Frames are batched by 150 entries;
  there is no chunk metadata and no
  signature (intentional simplification). A receiver accepts data only from a
  whitelisted sender and merges every frame immediately:
  - `std::set` removes duplicates; frames may be repeated, reordered or partially
    lost — a missing frame is filled by the next sync round;
  - the receiver's own MAC and zero entries are skipped; the list is capped at
    `max_whitelist` (1000);
  - every merge that adds a MAC calls `saveWhitelist()`: if the application has
    mounted SPIFFS, the list is written to `/spiffs/whitelistEspNow.bin`; otherwise
    a warning is printed and the list stays in RAM only.

Sync task: every 30 min (production; 15 s in tests) it sends one **broadcast**
`WhitelistRequest`; it does not wait for responses. Every whitelisted receiver answers
with broadcast frames built from a snapshot (whitelist mutex is released before
sending), split into batches of 150. The test harness can substitute a fixed
600-MAC fixture for the snapshot (`EspNowTestAccess::setWhitelistFixture`); production
uses the live whitelist. A failed/low-rate SPIFFS save
(only when mounted) is retried every 10 s in `begin()` and once in the destructor
(`whitelistDirty` + `whitelistRetryAtMs`).

Unicast peer buffer: ESP-NOW requires a peer entry for every unicast destination.
`EspNowLink` keeps the **last 5 added destinations** in a FIFO (`std::deque`):

- `addUnicastPeer(mac)` / `sendTo` ensure the peer exists; if the MAC is absent and
  the buffer is full, the oldest peer is deleted first and the new one appended;
- the request's sender is added before a whitelist reply; it stays in the buffer
  until pushed out by new peers (no removal after sending);
- `removeUnicastPeer(mac)` still exists, but acts **only when the buffer is full
  (5 entries)**; otherwise it does nothing.

## Whitelist storage (SPIFFS, optional)

The component **never mounts SPIFFS itself**. The application decides:

* **SPIFFS mounted** (partition label `spiffs`, base path `/spiffs`) before
  `espnowAPI::init()`: `loadWhitelist()` reads `/spiffs/whitelistEspNow.bin`, and
  `saveWhitelist()` writes it after every added MAC, on `clearWhitelist()`, on retry
  and in the destructor. File format: `"WLST"` + version (1 B) + count (uint16) +
  count × 6-byte MAC; at 1000 entries the file is ~6.0 KB. A corrupt/incomplete file or
  a missing file is reported as a warning and the list starts empty.
* **SPIFFS not mounted**: the whitelist works in RAM only. `loadWhitelist()` prints
  `SPIFFS partition "spiffs" is not mounted; starting empty (RAM only)`;
  `saveWhitelist()` prints `... not saving (RAM only)` and returns without writing.
  No abort, no error code — the list is simply rebuilt after the next registration.

The application can add a SPIFFS partition and mount it, for example:

```cpp
esp_vfs_spiffs_conf_t cfg{};
cfg.base_path = "/spiffs";
cfg.partition_label = "spiffs";
cfg.max_files = 4;
cfg.format_if_mount_failed = true;
esp_vfs_spiffs_register(&cfg);   // before espnowAPI::init()
```

Default NVS (`nvs` partition) is still used by Wi-Fi/system; the whitelist does not
live there. In this repository's `main`/`tests` the applications intentionally do
**not** mount SPIFFS (development/RAM-only mode): the warning is expected, nothing is
saved, and no extra partition is required. To enable persistence in a product, add a
`spiffs` partition (256 KB is plenty) and mount it in the application.

## Task stacks

Worker tasks and their stacks (defined in `espnow_api.h`):

| Task | Purpose | Stack |
|---|---|---|
| `NetworkScan` | periodic peer discovery (`espnowAPI::scanTaskStack`) | 2048 B |
| whitelist sync | periodic whitelist exchange (`espnowAPI::scanTaskStack`) | 2048 B |
| `RegisterTask` | registration window (`espnowAPI::registerTaskStack`) | 2048 B |
| `change_channel` | channel scanning (`espnowAPI::channelTaskStack`) | 2048 B |

If the work runs in the main task (`main`/`app_main`), set the main task stack to
**at least 6144 bytes** (`CONFIG_ESP_MAIN_TASK_STACK_SIZE`):

```cpp
CONFIG_ESP_MAIN_TASK_STACK_SIZE=6144
```

## Layout

```
ESP_NOW/
├── CMakeLists.txt                  project (ESP-IDF)
├── components/espnow/              reusable component
│   ├── include/                    public headers only
│   │   ├── espnow_api.h            public C++ facade (namespace espnowAPI)
│   │   └── espnow_result.h
│   ├── private_include/            internal headers (PRIV_INCLUDE_DIRS)
│   │   ├── espnow_log.h
│   │   ├── esp_now_link.h
│   │   ├── manager_channel_scan.h
│   │   ├── manager_esp_now.h
│   │   └── network_command_builder.h
│   └── src/
├── main/                           boot self-check + demo/test loop
└── tests/                          host, target and multi-board role tests
```

## API

```cpp
namespace espnowAPI
{
    enum class EspNowState : uint8_t { Normal, Registering, Scanning };

    inline constexpr uint32_t scanTaskStack = 2048;      // NetworkScan + whitelist sync
    inline constexpr uint32_t registerTaskStack = 2048;  // RegisterTask
    inline constexpr uint32_t channelTaskStack = 2048;   // change_channel
    inline constexpr uint32_t max_whitelist = 1000;

    EspNowInitResult init(int core);          // Wi-Fi STA + ESP-NOW on core 0/1
    EspNowState begin();                      // process frames, auto-scan, return state
    EspNowInitResult registerESP(int sec = 180);
    void clearWhitelist();                    // erase the whitelist (and SPIFFS file if mounted)
    void setCountry(const char *code);        // 2.4 GHz country; call before init()
}
```

`begin()` never returns a "need scan" state: scanning is automatic. The application
only uses `Normal` / `Registering` / `Scanning` for logging or UI.

## Tests

See [tests/README.md](tests/README.md) and [tests/FINDINGS.md](tests/FINDINGS.md).

- Host: **3/3** (`ManagerChannelScan` decisions, `NetworkCommandBuilder` incl. new whitelist frames).
- Target: app with 9 tests builds; last recorded hardware run was **9/9** before the
  whitelist protocol simplification — re-run pending.
- Role run (2026-12-14, 2 min, 4 captured boards: COM8 new S3 PLAIN1, COM12 STA1,
  COM13 PLAIN2, COM3 WROOM STA2 + one old-firmware board on air): **80/80** in
  RAM-only mode (SPIFFS not mounted; warnings present, nothing saved), whitelist
  size 4, periodic clear before each registration cycle, auto-scan caught channel 4.
  A 600-minute overnight run was started on the same setup; logs are kept in the
  workspace (`espnow_logs/overnight_20261214`). Dynamic channel changes and
  >5-peer FIFO eviction are still not covered.

## Dependencies

- The [ed25519](https://github.com/Ejefix/ed25519-esp32) component (manufacturer signature verification) — pulled from
  GitHub by the IDF component manager (`main/idf_component.yml`).

## Build

```powershell
idf.py set-target esp32s3
idf.py build
idf.py -p COMx flash monitor
```

## License

MIT — see [LICENSE](LICENSE).
