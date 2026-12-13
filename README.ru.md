# ESP-NOW — связь, регистрация и проверка производителя

[English](README.md) | **Русский**

Часть проекта [MIDCA](https://midca.by/) — открытые компоненты системы управления MIDCA.

Отдельный проект ESP-IDF (ESP32-S3) с переиспользуемым компонентом `espnow`:
канал ESP-NOW, менеджер (регистрация + белый список), сканер каналов и
сборщик команд. При старте прошивка проверяет, что зашитая подпись
производителя соответствует MAC этой платы.

## Возможности

- `espnow::init()` — поднять Wi-Fi STA + ESP-NOW.
- `espnow::begin()` — разбирать принятые кадры (вызывать в цикле).
- `espnow::registerESP()` — открыть окно регистрации.
- `espnow::clearWhitelist()` — стереть белый список.
- Самопроверка при старте: `ed25519::signature()` + `ed25519::verify(ownId, sig)`.
  При несовпадении печатает `[ALERT]` и останавливается — прошивка не для этой платы.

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
    bool init();          // Wi-Fi STA + ESP-NOW
    void begin();         // разобрать принятые кадры
    bool registerESP();   // открыть окно регистрации
    void clearWhitelist();
}
```

## Зависимости

- Компонент `ed25519` (проверка подписи производителя). Корневой
  `CMakeLists.txt` указывает на него через `EXTRA_COMPONENT_DIRS`.

## Сборка

```powershell
idf.py set-target esp32s3
idf.py build
idf.py -p COMx flash monitor
```

## Лицензия

MIT — см. [LICENSE](LICENSE).
