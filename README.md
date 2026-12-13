# ESP-NOW — link, registration and manufacturer check

**English** | [Русский](README.ru.md)

Part of the [MIDCA](https://midca.by/en/) project — open components of the MIDCA control system.

A standalone ESP-IDF (ESP32-S3) project with a reusable `espnow` component:
the ESP-NOW link, a manager (registration + whitelist), a channel scanner and a
command builder. At boot the firmware checks that the baked manufacturer
signature matches this board's MAC.

## Features

- `espnow::init()` — bring up Wi-Fi STA + ESP-NOW.
- `espnow::begin()` — process received frames (call in a loop).
- `espnow::registerESP()` — open a registration window.
- `espnow::clearWhitelist()` — erase the whitelist.
- Boot self-check: `ed25519::signature()` + `ed25519::verify(ownId, sig)`.
  On mismatch it prints `[ALERT]` and stops — the firmware is for another board.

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
    bool init();          // Wi-Fi STA + ESP-NOW
    void begin();         // process received frames
    bool registerESP();   // open a registration window
    void clearWhitelist();
}
```

## Dependencies

- The `ed25519` component (manufacturer signature verification). The root
  `CMakeLists.txt` points to it with `EXTRA_COMPONENT_DIRS`.

## Build

```powershell
idf.py set-target esp32s3
idf.py build
idf.py -p COMx flash monitor
```

## License

MIT — see [LICENSE](LICENSE).
