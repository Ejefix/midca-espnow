#pragma once
#include <cstddef>
#include <cstdint>
#include <deque>
#include <set>

#include "esp_now.h"
#include "esp_event.h"
#include "freertos/FreeRTOS.h"
#include "espnow_result.h"
#include "network_command_builder.h"
#include "esp_now_link.h"
#include "manager_channel_scan.h"
/*
 * ManagerEspNow — МенеджерСвязиESP-NOW.
 */
class ManagerEspNow // Менеджер сети ESP-NOW
{
public:
    EspNowInitResult init(int core ); // Инициализация менеджера

    /*
     * ~ManagerEspNow — корректная остановка менеджера.
     * Что делает: поднимает флаг «не работаем», удаляет все созданные задачи,
     * после чего разрушает link (ESP-NOW/Wi-Fi) и registrator.
     */
    ~ManagerEspNow();
    void begin();      // Обработка принятых пакетов (диспетчер команд)

    EspNowInitResult registerESP();
    void clear_whitelist();
    void scanChannels();
private:
    static void scanTask(void *arg);     // Задача периодического поиска
    static void registerTask(void *arg); // Задача регистарции
    static void change_channelTask(void *arg); // смены канала

    bool set_default_channel();
    /*
     * scanChannels — СканироватьКаналы.
     * Что делает: перебирает каналы и ищет устройства (логика будет описана
     * отдельно). Пока каркас.
     */
    
    // --- разбор принятых кадров: begin() только диспетчер ---
    static constexpr size_t mHeaderSize = 1 + sizeof(uint32_t); // команда + id
    static constexpr size_t mPendingMax = 10;                   // сколько ID помним

    static uint32_t readRequestId(const ReceivedFrame &packet); // ID из шапки кадра

    void sendDiscoveryRequest(ManagerEspNow *self);
    bool isOwnPacket(const ReceivedFrame &packet) const;        // наш же кадр?
    bool isPendingId(uint32_t id) const;                        // ждём такой ID?
    bool isWhitelist(const uint8_t mac[6]) const;               // MAC уже в белом списке?
    void trimPending();                                         // обрезать очередь ID

    // По обработчику на каждую команду: запросы сверху, ответы снизу.
    void onDiscoveryRequest(const ReceivedFrame &packet, uint32_t id);
    void onRegisterRequest(const ReceivedFrame &packet, uint32_t id);
    void onDiscoveryResponse(const ReceivedFrame &packet, uint32_t id);
    void onRegisterResponse(const ReceivedFrame &packet, uint32_t id);

    /*
     * Белый список хранится в NVS (namespace "espnow", ключ "whitelist"):
     * loadWhitelist — прочитать при старте (вызывается из init());
     * saveWhitelist — записать (вызывается сразу после добавления MAC).
     * Ошибка записи — потеря списка: вызывающий код не может вернуть ошибку
     * (void/bool), поэтому прошивка аварийно останавливается.
     */
    bool loadWhitelist();
    bool saveWhitelist();
    uint64_t get_mac_ESP() const;
    uint64_t get_mac_ESP(const uint8_t srcMac[6]) const;
    uint32_t hashCommandId() const; // 32-битный хеш: MAC устройства + случайное число
    ManagerChannelScan registrator{};
    EspNowLink link{};              // Объект радиосвязи
    uint8_t ownMac[6]{};
    mutable portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
    std::deque<uint32_t> requestId;
    bool scanChannel{false};
    bool registerESP_{false};
    bool restartTask{false};
    std::set<uint64_t> whitelist{};
    int interval_scanTask{60000};
    int runCore{0}; // core for all manager tasks (set by init)

    // Задачи менеджера и флаг жизни: деструктор останавливает их.
    TaskHandle_t scanTaskHandle{nullptr};
    TaskHandle_t registerTaskHandle{nullptr};
    TaskHandle_t changeChannelTaskHandle{nullptr};
    bool running{true};
};
