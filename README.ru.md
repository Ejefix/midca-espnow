# ESP-NOW — связь, регистрация и проверка производителя

[English](README.md) | **Русский**

Часть проекта [MIDCA](https://midca.by/) — открытые компоненты системы управления MIDCA.

Отдельный проект ESP-IDF (ESP32-S3) с переиспользуемым компонентом `espnow`:
канал ESP-NOW, менеджер (регистрация + белый список), сканер каналов и
сборщик команд. При старте прошивка проверяет, что зашитая подпись
производителя соответствует MAC этой платы.

## Возможности

- `espnow::init(core)` — поднять Wi-Fi STA + ESP-NOW на указанном ядре (0 или 1).
- `espnow::begin()` — разбирать принятые кадры (вызывать в цикле).
- `espnow::registerESP()` — открыть окно регистрации.
- `espnow::clearWhitelist()` — стереть белый список.
- `espnow::scanChannels()` — сканировать каналы.
- Самопроверка при старте: `ed25519::signature()` + `ed25519::verify(ownId, sig)`.
  При несовпадении печатает `[ALERT ESPNOW]` и останавливается — прошивка не для этой платы.

## Состав

```
ESP_NOW/
├── CMakeLists.txt                  проект (ESP-IDF)
├── components/espnow/              переиспользуемый компонент
│   ├── include/
│   │   ├── espnow.h                C++-фасад (namespace espnow)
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
namespace espnow
{
    EspNowInitResult init(int core);   // Wi-Fi STA + ESP-NOW на ядре 0/1
    void begin();                      // разобрать принятые кадры
    EspNowInitResult registerESP();    // открыть окно регистрации
    void clearWhitelist();             // стереть белый список
    void scanChannels();               // сканировать каналы
}
```

## Зависимости

- Компонент `ed25519` (проверка подписи производителя) — подтягивается с GitHub
  менеджером компонентов (`main/idf_component.yml`). Для локальной разработки
  есть `main/idf_component.local.yml` (через `override_path`).

## Сборка

```powershell
idf.py set-target esp32s3
idf.py build
idf.py -p COMx flash monitor
```

## Лицензия

MIT — см. [LICENSE](LICENSE).
