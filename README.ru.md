# ESP-NOW — связь, регистрация и проверка производителя

[English](README.md) | **Русский**

Часть проекта [MIDCA](https://midca.by/) — открытые компоненты системы управления MIDCA.

## Возможности

- `espnowAPI::init(core)` — поднять Wi-Fi STA + ESP-NOW на указанном ядре (0 или 1).
- `espnowAPI::begin()` — разбирать принятые кадры и передавать события в решатель сканирования (вызывать в цикле).
- `espnowAPI::registerESP()` — открыть окно регистрации.
- `espnowAPI::clearWhitelist()` — стереть белый список.
- `espnowAPI::setCountry("BY")` — код страны для 2.4 ГГц (нужен для каналов 12/13).
- Автоматическое сканирование каналов: `ManagerChannelScan` решает, когда нужно сканирование, `ManagerEspNow` его запускает; приложение только видит состояние, которое вернул `begin()`.
- Лимит белого списка: до 1000 MAC-адресов (`espnowAPI::max_whitelist`); список синхронизируется между зарегистрированными пирами и может опционально сохраняться в файл на SPIFFS, если приложение смонтирует SPIFFS.
- Самопроверка при старте: `ed25519API::signature()` + `ed25519API::verify(ownId, sig)`.
  При несовпадении печатает `[ALERT ESPNOW]` и останавливается — прошивка не для этой платы.

## Архитектура

В публичном каталоге заголовков лежат только `espnow_api.h` и `espnow_result.h`.
Остальное — в `private_include/` (`PRIV_INCLUDE_DIRS`), поэтому потребитель не может
добраться до внутренних классов и методов.

| Класс | Ответственность |
|---|---|
| `espnowAPI` (`espnow_api.h`) | Публичный фасад: init/begin/registerESP/clearWhitelist/setCountry, константы стеков задач и лимита белого списка. |
| `ManagerEspNow` | Главный менеджер: задачи (поиск, регистрация, смена канала, синхронизация white list), диспетчер кадров, хранение и слияние белого списка, обработчики протокола, жизненный цикл линка. Только он выходит наружу через фасад. |
| `ManagerChannelScan` | Политика сканирования: хранит таймер «нет ответа от пиров» и таймаут сканирования; ответы пиров сбрасывают таймер; `needScan()` говорит, что сканирование нужно; `selectChannel()` выбирает целевой канал. Политики каналов в `ManagerEspNow` нет. |
| `EspNowLink` | Только транспорт: Wi-Fi STA + ESP-NOW, широковещательная/точечная отправка, очередь приёма, состояние подключения STA, страна, буфер unicast-peer'ов ESP-NOW. Ничего не знает о кадрах и политике сканирования. |
| `NetworkCommandBuilder` | Сборщик кадров без состояния: запросы/ответы и пачки белого списка. |

Тестовые лазейки не публичны: `ManagerEspNow` объявляет `friend class EspNowTestAccess`
(определён в `tests/test_access.h`); тесты через него сокращают таймеры и запускают
явный скан.

## Автосканирование (ManagerChannelScan)

- `setScanAllowed(!staConnected)`, `setPeersPresent(!whitelistEmpty)`, `setScanTimeout(3 × период discovery)`.
- Состояние подключения STA берётся из событий `WIFI_EVENT_STA_CONNECTED` / `WIFI_EVENT_STA_DISCONNECTED`; `isStaConnected()` не опрашивает `esp_wifi_sta_get_ap_info()` на каждом `begin()` (из-за этого драйвер IDF спамил `Haven't to connect to a suitable AP now!` на каждой итерации, пока STA не подключена).
- Таймер сбрасывают только ответы от точки доступа; остальной трафик — нет.
- Если `scanAllowed && peersPresent && таймер истёк`, `begin()` пишет
  `ManagerChannelScan: timer expired, starting channel scan` и вызывает `startScan()`.
- После последнего просканированного канала есть окно 600 мс (состояние всё ещё
  `Scanning`), чтобы поздние ответы discovery успели повлиять на выбор канала.
- Подключённая STA сканирование не запускает (канал задаёт точка доступа).
- Явный скан — внутренний/тестовый (`EspNowTestAccess::scanChannels()`); публичного
  `scanChannels()` и состояния `NeedScan` нет.

## Обмен белым списком

Протокол (команды 5 и 6; обе отправляются **широковещательно**):

- `WhitelistRequest (5)`: `cmd + id` (5 байт). Подписи намеренно нет; получатель
  принимает запрос только от MAC, который уже есть в его белом списке.
- `WhitelistResponse (6)`: `cmd + id + до 150 ненулевых MAC` (5 + 8 × N байт, максимум
  1205 байт; укладывается в 1470-байтный payload ESP-NOW v2). Кадры режутся на пачки по 150 записей; метаданных чанков и подписи нет
  (намеренное упрощение). Получатель принимает данные только от пира из белого
  списка и сразу вливает каждый кадр:
  - `std::set` убирает дубли; кадры могут повторяться, приходить не по порядку или
    частично теряться — пропущенный кадр доберётся в следующем раунде синхронизации;
  - свой MAC получателя и нулевые записи пропускаются; список ограничен
    `max_whitelist` (1000);
  - каждое слияние, добавившее MAC, вызывает `saveWhitelist()`: если приложение
    смонтировало SPIFFS, список пишется в `/spiffs/whitelistEspNow.bin`; иначе
    печатается предупреждение, и список остаётся только в RAM.

Задача синхронизации: раз в 30 мин (в продакшене; в тестах — 15 с) шлёт один
**широковещательный** `WhitelistRequest`; ответы не ждёт. Каждый получатель из
белого списка отвечает broadcast-кадрами по снимку (мьютекс белого списка
отпускается до отправки), пачки по 150 записей. В тестовом harness снимок можно
подменить фиксированной фикстурой на 600 MAC (`EspNowTestAccess::setWhitelistFixture`);
в продакшене используется живой белый список. Неудачное/редкое сохранение в SPIFFS (только если он
смонтирован) повторяется раз в 10 с в `begin()` и один раз в деструкторе
(`whitelistDirty` + `whitelistRetryAtMs`).

Буфер unicast-peer'ов: ESP-NOW требует запись пира для каждого точечного получателя.
`EspNowLink` держит **последние 5 добавленных получателей** в FIFO (`std::deque`):

- `addUnicastPeer(mac)` / `sendTo` гарантируют наличие пира; если MAC отсутствует и
  буфер полон, сначала удаляется самый старый, затем новый добавляется в конец;
- отправитель запроса добавляется перед ответом на whitelist и остаётся в буфере,
  пока его не вытеснят новые пиры (после отправки не удаляется);
- `removeUnicastPeer(mac)` оставлен, но срабатывает **только при полном буфере
  (5 записей)**; иначе ничего не делает.

## Хранение whitelist (SPIFFS, опционально)

Компонент **никогда не монтирует SPIFFS сам**. Решает приложение:

* **SPIFFS смонтирован** (раздел `spiffs`, base path `/spiffs`) до
  `espnowAPI::init()`: `loadWhitelist()` читает `/spiffs/whitelistEspNow.bin`, а
  `saveWhitelist()` пишет его после каждого добавленного MAC, при `clearWhitelist()`,
  при повторе и в деструкторе. Формат: `"WLST"` + версия (1 Б) + count (uint16) +
  count × 6-байтовых MAC; при 1000 записях файл ~6.0 КБ. Отсутствующий или
  повреждённый файл — предупреждение, список стартует пустым.
* **SPIFFS не смонтирован**: whitelist работает только в RAM. `loadWhitelist()`
  печатает `SPIFFS partition "spiffs" is not mounted; starting empty (RAM only)`;
  `saveWhitelist()` печатает `... not saving (RAM only)` и ничего не пишет. Без
  аварий и кодов ошибок — список просто заново собирается в следующей регистрации.

Приложение может добавить раздел SPIFFS и смонтировать его, например:

```cpp
esp_vfs_spiffs_conf_t cfg{};
cfg.base_path = "/spiffs";
cfg.partition_label = "spiffs";
cfg.max_files = 4;
cfg.format_if_mount_failed = true;
esp_vfs_spiffs_register(&cfg);   // до espnowAPI::init()
```

Стандартный NVS (`nvs`) по-прежнему используется Wi-Fi/системой; whitelist там не
хранится. В `main`/`tests` этого репозитория приложения намеренно **не монтируют**
SPIFFS (development/RAM-only): предупреждение ожидаемо, ничего не сохраняется,
дополнительный раздел не нужен. Для сохранения в продукте добавьте раздел `spiffs`
(256 КБ достаточно) и смонтируйте его в приложении.

## Стеки задач

Рабочие задачи и их стеки (заданы в `espnow_api.h`):

| Задача | Назначение | Стек |
|---|---|---|
| `NetworkScan` | периодический поиск устройств (`espnowAPI::scanTaskStack`) | 2048 Б |
| синхронизация white list | периодический обмен белым списком (`espnowAPI::scanTaskStack`) | 2048 Б |
| `RegisterTask` | окно регистрации (`espnowAPI::registerTaskStack`) | 2048 Б |
| `change_channel` | сканирование каналов (`espnowAPI::channelTaskStack`) | 2048 Б |

Если работа идёт в главной задаче (`main`/`app_main`), задайте ей стек **не меньше
6144 байт** (`CONFIG_ESP_MAIN_TASK_STACK_SIZE`):

```cpp
CONFIG_ESP_MAIN_TASK_STACK_SIZE=6144
```

## Состав

```
ESP_NOW/
├── CMakeLists.txt                  проект (ESP-IDF)
├── components/espnow/              переиспользуемый компонент
│   ├── include/                    только публичные заголовки
│   │   ├── espnow_api.h            публичный C++-фасад (namespace espnowAPI)
│   │   └── espnow_result.h
│   ├── private_include/            внутренние заголовки (PRIV_INCLUDE_DIRS)
│   │   ├── espnow_log.h
│   │   ├── esp_now_link.h
│   │   ├── manager_channel_scan.h
│   │   ├── manager_esp_now.h
│   │   └── network_command_builder.h
│   └── src/
├── main/                           самопроверка + демо/тестовый цикл
└── tests/                          host-, target- и многоплатные ролевые тесты
```

## API

```cpp
namespace espnowAPI
{
    enum class EspNowState : uint8_t { Normal, Registering, Scanning };

    inline constexpr uint32_t scanTaskStack = 2048;      // NetworkScan + синхронизация white list
    inline constexpr uint32_t registerTaskStack = 2048;  // RegisterTask
    inline constexpr uint32_t channelTaskStack = 2048;   // change_channel
    inline constexpr uint32_t max_whitelist = 1000;

    EspNowInitResult init(int core);          // Wi-Fi STA + ESP-NOW на ядре 0/1
    EspNowState begin();                      // разобрать кадры, автоскан, вернуть состояние
    EspNowInitResult registerESP(int sec = 180);
    void clearWhitelist();                    // стереть белый список (и файл SPIFFS, если смонтирован)
    void setCountry(const char *code);        // страна для 2.4 ГГц; вызывать до init()
}
```

`begin()` никогда не возвращает состояние «нужно сканирование»: скан запускается сам.
Приложение использует `Normal` / `Registering` / `Scanning` только для логов/UI.

## Тесты

См. [tests/README.md](tests/README.md) и [tests/FINDINGS.md](tests/FINDINGS.md).

- Host: **3/3** (`ManagerChannelScan` — решения, `NetworkCommandBuilder` — включая новый формат whitelist).
- Target: приложение с 9 тестами собирается; последний зафиксированный прогон на железе —
  **9/9** до упрощения протокола whitelist; перезапуск ещё нужен.
- Ролевой прогон (2026-12-14, 2 мин, 4 снимаемые платы: COM8 новая S3 PLAIN1, COM12
  STA1, COM13 PLAIN2, COM3 WROOM STA2 + старая плата в эфире): **80/80** в RAM-only
  режиме (SPIFFS не смонтирован; предупреждения есть, ничего не сохраняется),
  whitelist 4 адреса, периодическая очистка перед каждым циклом регистрации, автоскан
  поймал канал 4. Запущен ночной 600-минутный прогон на той же конфигурации; логи в
  workspace (`espnow_logs/overnight_20261214`). Динамическая смена каналов и
  вытеснение при >5 пирах всё ещё не проверялись.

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
