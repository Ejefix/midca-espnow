# ESP-NOW — link, registration and manufacturer check

**English** | [Русский](README.ru.md)

Part of the [MIDCA](https://midca.by/en/) project — open components of the MIDCA control system.

## Features

- `espnowAPI::init(core)` — bring up Wi-Fi STA + ESP-NOW on the given core (0 or 1).
- `espnowAPI::begin()` — process received frames (call in a loop).
- `espnowAPI::registerESP()` — open a registration window.
- `espnowAPI::clearWhitelist()` — erase the whitelist.
- `espnowAPI::scanChannels()` — scan channels.
- Boot self-check: `ed25519API::signature()` + `ed25519API::verify(ownId, sig)`.
  On mismatch it prints `[ALERT ESPNOW]` and stops — the firmware is for another board.

## Layout

```
ESP_NOW/
├── CMakeLists.txt                  project (ESP-IDF)
├── components/espnow/              the reusable component
│   ├── include/
│   │   ├── espnow.h                C++ facade (namespace espnowAPI)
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
namespace espnowAPI
{
    EspNowInitResult init(int core);   // Wi-Fi STA + ESP-NOW on core 0/1
    void begin();                      // process received frames
    EspNowInitResult registerESP();    // open a registration window
    void clearWhitelist();             // erase the whitelist
    void scanChannels();               // scan channels
}
```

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
