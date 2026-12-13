# ESP-NOW — связь, регистрация и проверка производителя

[English](README.md) | **Русский**

Часть проекта [MIDCA](https://midca.by/) — открытые компоненты системы управления MIDCA.

## Возможности

- `espnowAPI::init(core)` — поднять Wi-Fi STA + ESP-NOW на указанном ядре (0 или 1).
- `espnowAPI::begin()` — разбирать принятые кадры (вызывать в цикле).
- `espnowAPI::registerESP()` — открыть окно регистрации.
- `espnowAPI::clearWhitelist()` — стереть белый список.
- `espnowAPI::scanChannels()` — сканировать каналы.
- Самопроверка при старте: `ed25519API::signature()` + `ed25519API::verify(ownId, sig)`.
  При несовпадении печатает `[ALERT ESPNOW]` и останавливается — прошивка не для этой платы.

## Состав

```
ESP_NOW/
├── CMakeLists.txt                  проект (ESP-IDF)
├── components/espnow/              переиспользуемый компонент
│   ├── include/
│   │   ├── espnow.h                C++-фасад (namespace espnowAPI)
│   │   ├── esp_now_link.h
│   │   ├── manager_esp_now.h
│   │   ├── manager_channel_scan.h
│   │   ├── network_command_builder.h
│   │   └── init_result.h
│   └── src/
└── main/                           самопроверка + основной цикл
```

## API

```cpp
namespace espnowAPI
{
    EspNowInitResult init(int core);   // Wi-Fi STA + ESP-NOW на ядре 0/1
    void begin();                      // разобрать принятые кадры
    EspNowInitResult registerESP();    // открыть окно регистрации
    void clearWhitelist();             // стереть белый список
    void scanChannels();               // сканировать каналы
}
```

## Зависимости

- Компонент [ed25519](https://github.com/Ejefix/ed25519-esp32) (проверка подписи производителя) — подтягивается с GitHub
  менеджером компонентов (`main/idf_component.yml`).

## Сборка

```powershell
idf.py set-target esp32s3
idf.py build
idf.py -p COMx flash monitor
```

## Лицензия

MIT — см. [LICENSE](LICENSE).
