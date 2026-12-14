#include "esp_now_link.h"

#include <cstdio>
#include <cstring>

#include "esp_event.h"
#include "esp_netif.h"
#include "esp_now.h"
#include "esp_wifi.h"
#include "nvs_flash.h"

#include "freertos/task.h"

namespace
{
    // Broadcast-адрес [ESPNOW] кадр уходит всем в эфир.
    constexpr uint8_t mBroadcastMac[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
} // namespace
EspNowLink *EspNowLink::instance{nullptr};

EspNowLink::~EspNowLink()
{
    if (!ready)
    {
        return;
    }

    instance = nullptr;
    esp_event_handler_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, &EspNowLink::onWifiEvent);
    esp_now_deinit();
    esp_wifi_stop();
    esp_wifi_deinit();
    ready = false;
}
EspNowInitResult EspNowLink::init() // Инициализация ESP-NOW
{
    if (ready) // Проверяем, была ли уже выполнена инициализация
    {
        return EspNowInitResult::Ok; // Возвращаем успешный результат
    }

    esp_err_t err = nvs_flash_init(); // Инициализируем NVS

    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) // Проверяем необходимость очистки NVS
    {
        if (nvs_flash_erase() != ESP_OK || nvs_flash_init() != ESP_OK) // Очищаем и повторно инициализируем NVS
        {
            std::printf("[ESPNOW] NVS не инициализируется\n"); // Выводим ошибку
            return EspNowInitResult::WifiNvsFailed;                  // Возвращаем ошибку NVS
        }
    }
    else if (err != ESP_OK) // Проверяем остальные ошибки NVS
    {
        std::printf("[ESPNOW] NVS: %s\n", esp_err_to_name(err)); // Выводим причину ошибки
        return EspNowInitResult::WifiNvsFailed;                        // Возвращаем ошибку NVS
    }

    err = esp_netif_init(); // Инициализируем сетевой интерфейс

    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) // Проверяем результат инициализации
    {
        std::printf("[ESPNOW] esp_netif_init: %s\n", esp_err_to_name(err)); // Выводим ошибку
        return EspNowInitResult::WifiNetifFailed;                                 // Возвращаем ошибку сетевого интерфейса
    }

    err = esp_event_loop_create_default(); // Создаём цикл системных событий

    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) // Проверяем результат создания цикла
    {
        std::printf("[ESPNOW] event loop: %s\n", esp_err_to_name(err)); // Выводим ошибку
        return EspNowInitResult::WifiNetifFailed;                             // Возвращаем ошибку сетевого интерфейса
    }

    esp_netif_t *staNetif = esp_netif_create_default_wifi_sta(); // Создаём интерфейс Wi-Fi STA

    if (staNetif == nullptr)
    {
        std::printf("[ESPNOW] esp_netif_create_default_wifi_sta: null\n");
        return EspNowInitResult::WifiNetifFailed;
    }

    wifi_init_config_t wifiCfg = WIFI_INIT_CONFIG_DEFAULT(); // Получаем стандартную конфигурацию Wi-Fi
    err = esp_wifi_init(&wifiCfg);                           // Инициализируем Wi-Fi

    if (err != ESP_OK) // Проверяем результат инициализации Wi-Fi
    {
        std::printf("[ESPNOW] esp_wifi_init: %s\n", esp_err_to_name(err)); // Выводим ошибку
        return EspNowInitResult::WifiInitFailed;                                 // Возвращаем ошибку Wi-Fi
    }

    err = esp_wifi_set_storage(WIFI_STORAGE_RAM); // Храним настройки Wi-Fi только в оперативной памяти

    if (err != ESP_OK)
    {
        std::printf("[ESPNOW] esp_wifi_set_storage: %s\n", esp_err_to_name(err));
        return EspNowInitResult::WifiInitFailed;
    }

    err = esp_wifi_set_mode(WIFI_MODE_STA); // Устанавливаем режим станции

    if (err != ESP_OK) // Проверяем результат установки режима
    {
        std::printf("[ESPNOW] esp_wifi_set_mode: %s\n", esp_err_to_name(err)); // Выводим ошибку
        return EspNowInitResult::WifiInitFailed;                                     // Возвращаем ошибку Wi-Fi
    }

    err = esp_wifi_start(); // Запускаем Wi-Fi

    if (err != ESP_OK) // Проверяем результат запуска
    {
        std::printf("[ESPNOW] esp_wifi_start: %s\n", esp_err_to_name(err)); // Выводим ошибку
        return EspNowInitResult::WifiStartFailed;                                 // Возвращаем ошибку запуска
    }

    err = esp_wifi_set_channel(mDefaultChannel, WIFI_SECOND_CHAN_NONE); // Устанавливаем канал ESP-NOW

    // Следим за подключением к точке доступа: от этого зависит источник канала.
    err = esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &EspNowLink::onWifiEvent, this);

    if (err != ESP_OK)
    {
        std::printf("[ESPNOW] esp_event_handler_register: %s\n", esp_err_to_name(err));
        esp_wifi_stop();
        esp_wifi_deinit();
        return EspNowInitResult::WifiNetifFailed;
    }

    if (err != ESP_OK) // Проверяем результат установки канала
    {
        std::printf("[ESPNOW] esp_wifi_set_channel(%u): %s\n", static_cast<unsigned>(mDefaultChannel), esp_err_to_name(err)); // Выводим ошибку
        return EspNowInitResult::WifiChannelFailed;                                                                                 // Возвращаем ошибку канала
    }

    err = esp_now_init(); // Инициализируем ESP-NOW

    if (err != ESP_OK) // Проверяем результат инициализации ESP-NOW
    {
        std::printf("[ESPNOW] esp_now_init: %s\n", esp_err_to_name(err)); // Выводим ошибку
        return EspNowInitResult::EspNowInitFailed;                              // Возвращаем ошибку ESP-NOW
    }

    esp_now_peer_info_t peer{};                    // Создаём описание широковещательного получателя
    std::memcpy(peer.peer_addr, mBroadcastMac, 6); // Копируем широковещательный MAC-адрес
    peer.channel = 0;                             // 0 — текущий канал интерфейса (нужно для смены канала)
    peer.ifidx = WIFI_IF_STA;                      // Используем интерфейс Wi-Fi STA
    peer.encrypt = false;                          // Отключаем шифрование широковещательных пакетов

    err = esp_now_add_peer(&peer); // Добавляем широковещательного получателя

    if (err != ESP_OK && err != ESP_ERR_ESPNOW_EXIST) // Проверяем результат регистрации
    {
        std::printf("[ESPNOW] add broadcast peer: %s (%d)\n", esp_err_to_name(err), err); // Выводим ошибку
        esp_now_deinit();                                                                 // Освобождаем ESP-NOW
        return EspNowInitResult::EspNowInitFailed;                                              // Возвращаем ошибку ESP-NOW
    }

    instance = this;                                        // Сохраняем указатель на текущий объект
    err = esp_now_register_recv_cb(&EspNowLink::onReceive); // Регистрируем callback приёма

    if (err != ESP_OK) // Проверяем результат регистрации callback
    {
        std::printf("[ESPNOW] register callback: %s\n", esp_err_to_name(err)); // Выводим ошибку
        esp_now_deinit();                                                      // Освобождаем ESP-NOW
        instance = nullptr;                                                    // Сбрасываем указатель на объект
        return EspNowInitResult::EspNowInitFailed;                                   // Возвращаем ошибку ESP-NOW
    }

    ready = true; // Отмечаем ESP-NOW как готовый

    std::printf("[ESPNOW] готов, канал %u\n", static_cast<unsigned>(mDefaultChannel)); // Выводим сообщение об успехе

    return EspNowInitResult::Ok; // Возвращаем успешный результат
}

bool EspNowLink::isReady() const
{
    return ready;
}

uint8_t EspNowLink::channel() const
{
    if (!ready)
    {
        return mDefaultChannel; // Связь ещё не поднята
    }

    uint8_t primary = 0;                               // Первичный канал
    wifi_second_chan_t second = WIFI_SECOND_CHAN_NONE; // Второй канал не нужен

    if (esp_wifi_get_channel(&primary, &second) != ESP_OK)
    {
        return mDefaultChannel; // Драйвер не ответил — отдаём свой
    }

    return primary; // Текущий канал: свой или выданный точкой доступа
}

uint8_t EspNowLink::channelDefault() const
{
    return mDefaultChannel;
}

void EspNowLink::onWifiEvent(void *arg, esp_event_base_t, int32_t eventId, void *)
{
    auto *self = static_cast<EspNowLink *>(arg);

    if (self == nullptr)
    {
        return;
    }

    if (eventId == WIFI_EVENT_STA_CONNECTED)
    {
        self->staConnected = true; // Канал теперь задаёт точка доступа
    }
    else if (eventId == WIFI_EVENT_STA_DISCONNECTED)
    {
        self->staConnected = false; // Отключились — снова свой канал
    }
}

bool EspNowLink::isStaConnected() const
{
    return staConnected;
}

ChannelSource EspNowLink::channelSource() const
{
    return staConnected ? ChannelSource::AccessPoint : ChannelSource::Default;
}
bool EspNowLink::setChannel(uint8_t channel)
{
    if (!ready)
    {
        return false;
    }

    if (channel < 1 || channel > 13) // Диапазон 2.4 ГГц
    {
        std::printf("[ESPNOW] недопустимый канал %u\n", static_cast<unsigned>(channel));
        return false;
    }

    uint8_t current = 0;                               // Текущий канал
    wifi_second_chan_t second = WIFI_SECOND_CHAN_NONE; // Второй канал не нужен

    if (esp_wifi_get_channel(&current, &second) == ESP_OK && current == channel)
    {
        return true; // Уже на этом канале — переключать нечего
    }

    if (staConnected) // Пока подключены к AP, канал задаёт роутер
    {
        std::printf("[ESPNOW] канал задаёт AP, сначала disconnectFromAp()\n");
        return false;
    }

    const esp_err_t err = esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);

    if (err != ESP_OK)
    {
        std::printf("[ESPNOW] set_channel(%u): %s\n", static_cast<unsigned>(channel), esp_err_to_name(err));
        return false;
    }

    return true;
}

bool EspNowLink::disconnectFromAp()
{
    if (!ready)
    {
        return false;
    }

    if (!staConnected)
    {
        return true; // Уже не подключены
    }

    const esp_err_t err = esp_wifi_disconnect();

    if (err != ESP_OK && err != ESP_ERR_WIFI_NOT_CONNECT)
    {
        std::printf("[ESPNOW] esp_wifi_disconnect: %s\n", esp_err_to_name(err));
        return false;
    }

    // Ждём, пока драйвер отпустит AP: иначе set_channel не применится.
    for (int i = 0; i < 200 && staConnected; ++i) // ~2 секунды
    {
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    return !staConnected;
}

bool EspNowLink::send(const std::vector<uint8_t> &data)
{
    return sendTo(mBroadcastMac, data);
}

bool EspNowLink::sendTo(const uint8_t *mac, const std::vector<uint8_t> &data) // Отправка пакета
{
    if (!ready || mac == nullptr || data.empty() || data.size() > mMaxPayload) // Проверяем параметры
    {
        return false; // Выходим при ошибке
    }

    esp_err_t err = esp_now_send(mac, data.data(), data.size()); // Отправляем пакет

    if (err != ESP_OK) // Проверяем результат
    {
        std::printf("[ESPNOW] Send error: %s (%d)\n", esp_err_to_name(err), err); // Выводим причину
        return false;                                                              // Сообщаем об ошибке
    }

    return true; // Пакет принят драйвером к отправке
}

void EspNowLink::onReceive(const esp_now_recv_info_t *info, const uint8_t *data, int dataLen) // Приём ESP-NOW пакета
{
    if (instance == nullptr || info == nullptr || data == nullptr) // Проверяем указатели
    {
        return; // Выходим при ошибке
    }

    if (info->src_addr == nullptr || info->des_addr == nullptr) // Проверяем MAC-адреса
    {
        return; // Выходим при ошибке
    }

    if (dataLen <= 0 || dataLen > static_cast<int>(mMaxPayload)) // Проверяем размер пакета
    {
        return; // Выходим при ошибке
    }

    taskENTER_CRITICAL(&instance->mux); // Блокируем доступ к очереди

    if (instance->count < mQueueSize) // Проверяем наличие свободного места
    {
        ReceivedFrame &slot = instance->queue[instance->head]; // Выбираем свободную ячейку

        std::memcpy(slot.srcMac, info->src_addr, 6); // Копируем MAC отправителя
        std::memcpy(slot.dstMac, info->des_addr, 6); // Копируем MAC получателя

        slot.len = static_cast<uint8_t>(dataLen);                   // Сохраняем размер пакета
        std::memcpy(slot.data, data, static_cast<size_t>(dataLen)); // Копируем данные

        instance->head = static_cast<uint8_t>((instance->head + 1) % mQueueSize); // Сдвигаем позицию записи
        ++instance->count;                                                        // Увеличиваем количество пакетов
    }

    taskEXIT_CRITICAL(&instance->mux); // Освобождаем блокировку
}

std::vector<ReceivedFrame> EspNowLink::read()
{
    std::vector<ReceivedFrame> frames;

    for (;;)
    {
        ReceivedFrame slot{};

        taskENTER_CRITICAL(&mux);
        if (count == 0)
        {
            taskEXIT_CRITICAL(&mux);
            break;
        }
        slot = queue[tail];
        tail = static_cast<uint8_t>((tail + 1) % mQueueSize);
        --count;
        taskEXIT_CRITICAL(&mux);

        frames.push_back(slot);
    }

    return frames;
}
