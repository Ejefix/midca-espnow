# ESP-NOW — link, registration and manufacturer check

**English** | [Русский](README.ru.md)

Part of the [MIDCA](https://midca.by/en/) project — open components of the MIDCA control system.

A standalone ESP-IDF (ESP32-S3) project with a reusable `espnow` component:
the ESP-NOW link, a manager (registration + whitelist), a channel scanner and a
command builder. At boot the firmware checks that the baked manufacturer
signature matches this board's MAC.

## Features

- `espnow::init(core)` — bring up Wi-Fi STA + ESP-NOW on the given core (0 or 1).
- `espnow::begin()` — process received frames (call in a loop).
- `espnow::registerESP()` — open a registration window.
- `espnow::clearWhitelist()` — erase the whitelist.
- `espnow::scanChannels()` — scan channels.
- Boot self-check: `ed25519::signature()` + `ed25519::verify(ownId, sig)`.
  On mismatch it prints `[ALERT ESPNOW]` and stops — the firmware is for another board.

## Layout

```
ESP_NOW/
├── CMakeLists.txt                  project (ESP-IDF)
├── components/espnow/              the reusable component
│   ├── include/
│   │   ├── espnow.h                C++ facade (namespace espnow)
│   │   ├── esp_now_link.h
│   │   ├── manager_esp_now.h
│   │   ├── manager_channel_scan.h
│   │   ├── network_command_builder.h
│   │   └── init_result.h
│   └── src/
└── main/                           boot self-check + main loop
```

## API

```cpp
namespace espnow
{
    EspNowInitResult init(int core);   // Wi-Fi STA + ESP-NOW on core 0/1
    void begin();                      // process received frames
    EspNowInitResult registerESP();    // open a registration window
    void clearWhitelist();             // erase the whitelist
    void scanChannels();               // scan channels
}
```

## Dependencies

- The `ed25519` component (manufacturer signature verification) — pulled from
  GitHub by the IDF component manager (`main/idf_component.yml`). For local
  development there is `main/idf_component.local.yml` (uses `override_path`).

## Build

```powershell
idf.py set-target esp32s3
idf.py build
idf.py -p COMx flash monitor
```

## License

MIT — see [LICENSE](LICENSE).
