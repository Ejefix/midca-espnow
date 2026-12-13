#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>
#include "esp_now.h"
#include "esp_event.h"
#include "freertos/FreeRTOS.h"
#include "espnow_result.h"
#include "network_command_builder.h"

/*
 * EspNowLink — СвязьПоЭСП.
 *
 * Назначение: транспорт ESP-NOW между аудио-платой и железным контроллером.
 *
 * Принцип: класс ничего не знает о формате кадров и не создаёт задач.
 * Ему дают байты — он их отправляет; что пришло из эфира — отдаёт кадром
 * с адресами отправителя и получателя.
 *
 * Обязанности:
 *  - init() поднимает NVS, Wi-Fi в режиме STA без подключения и ESP-NOW;
 *  - send() отправляет байты в эфир всем, sendTo() — конкретному устройству;
 *  - read() забирает всё принятое с прошлого вызова.
 */
// Предел полезной нагрузки ESP-NOW, байт.
static constexpr size_t kMaxPayload = 250;

/*
 * ReceivedFrame — ПринятыйКадр.
 *
 * Что пришло из эфира: кто отправил, кому, сколько байт и сами байты.
 * Границы кадров сохранены: это один кадр ESP-NOW.
 */
struct ReceivedFrame
{
    uint8_t srcMac[6]{};         // MAC отправителя
    uint8_t dstMac[6]{};         // MAC получателя
    uint8_t len{};               // размер полезных данных
    uint8_t data[kMaxPayload]{}; // полезные данные
};

class EspNowLink
{
    EspNowLink(const EspNowLink &) = delete;
    EspNowLink &operator=(const EspNowLink &) = delete;

public:
    EspNowLink() = default;
    ~EspNowLink();

    /*
     * init — Инициализировать.
     * Что делает: NVS → netif → event loop → Wi-Fi STA → канал → ESP-NOW.
     * Результат: EspNowInitResult::Ok или конкретная причина отказа.
     */
    EspNowInitResult init();

    // isReady — связь поднята и готова к работе.
    bool isReady() const;

    // channel — текущий канал Wi-Fi: свой или выданный точкой доступа.
    uint8_t channel() const;
    uint8_t channelDefault() const;

    // isStaConnected — подключены ли к точке доступа.
    bool isStaConnected() const;

    // channelSource — откуда текущий канал: свой дефолт или канал AP.
    ChannelSource channelSource() const;

    /*
     * setChannel — СменитьКанал.
     * Что делает: переключает Wi-Fi/ESP-NOW на указанный канал (1..13).
     * Нужен сканеру и «рандеву» для регистрации.
     * Результат: true — канал установлен.
     */
    bool setChannel(uint8_t channel);

    /*
     * disconnectFromAp — ОтключитьсяОтТочкиДоступа.
     * Что делает: отключает STA от роутера и ждёт, пока драйвер отпустит AP,
     * чтобы после этого можно было выставить общий канал для регистрации.
     * Результат: true — соединения с AP больше нет.
     */
    bool disconnectFromAp();

    /*
     * send — ОтправитьВСеть.
     * Что делает: отправляет байты в эфир всем (broadcast).
     * Результат: true — кадр поставлен в очередь отправки.
     */
    bool send(const std::vector<uint8_t> &data);

    /*
     * sendTo — ОтправитьУстройству.
     * Что делает: отправляет байты конкретному устройству по MAC.
     * Результат: true — кадр поставлен в очередь отправки.
     */
    bool sendTo(const uint8_t *mac, const std::vector<uint8_t> &data);

    /*
     * read — ПрочитатьПринятое.
     * Что делает: забирает из очереди все принятые кадры.
     * Результат: все доступные кадры с MAC отправителя и получателя;
     * если ничего не пришло — пустой вектор.
     */
    std::vector<ReceivedFrame> read();

private:
    // Канал Wi-Fi по умолчанию: должен совпадать с каналом контроллера.
    uint8_t kDefaultChannel = 7;
    // Колбэк [ESPNOW] складывает принятый кадр в очередь.
    static void onReceive(const esp_now_recv_info_t *info, const uint8_t *data, int dataLen);

    // Колбэк Wi-Fi: следит за подключением к точке доступа.
    static void onWifiEvent(void *arg, esp_event_base_t eventBase, int32_t eventId, void *data);

    static EspNowLink *instance; // текущий объект для колбэка

    static constexpr size_t kQueueSize = 15;
    ReceivedFrame queue[kQueueSize]{};
    uint8_t head{0};
    uint8_t tail{0};
    uint8_t count{0};
    portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;

    bool ready{false};
    bool staConnected{false}; // подключены к точке доступа
};
