#include "manager_esp_now.h"
#include <cstdio>
#include <cstring>
#include "esp_mac.h"
#include "esp_random.h"
#include "esp_spiffs.h"
#include "ed25519_api.h"

namespace
{
    // Время с запуска в миллисекундах — для префикса лога.
    unsigned uptimeMs()
    {
        return static_cast<unsigned>(xTaskGetTickCount() * portTICK_PERIOD_MS);
    }

    // MAC в текст "AA:BB:CC:DD:EE:FF".
    const char *macText(const uint8_t *mac, char *buf)
    {
        std::snprintf(buf, 18, "%02X:%02X:%02X:%02X:%02X:%02X",
                      mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
        return buf;
    }

    // Файл белого списка на разделе spiffs.
    constexpr const char *kWhitelistPath = "/spiffs/whitelistEspNow.bin";
    constexpr uint8_t kWhitelistMagic[4] = {'W', 'L', 'S', 'T'};
    constexpr uint8_t kWhitelistVersion = 1;
} // namespace
EspNowInitResult ManagerEspNow::init(int core) // Инициализация менеджера
{
    if ((core != 0) && (core != 1))
    {
        return EspNowInitResult::CoreError;
    }

    runCore = core;
    running = true;
    auto answer = link.init(); // Инициализируем ESP-NOW

    // MAC нашего устройства
    esp_read_mac(ownMac, ESP_MAC_WIFI_STA); // Получаем MAC Wi-Fi интерфейса
    {
        char own[18]{};
        printf("[ESPNOW] мой MAC: %s (числ. %llu), канал %u\n",
               macText(ownMac, own),
               static_cast<unsigned long long>(get_mac_ESP(ownMac)),
               static_cast<unsigned>(link.channel()));
    }

    loadWhitelist();              // Загружаем белый список из файла
    if (answer == EspNowInitResult::Ok) // Проверяем результат
    {
        BaseType_t result = xTaskCreatePinnedToCore( // Создаём задачу
            scanTask,                                // Функция задачи
            "NetworkScan",                           // Имя задачи
            4096,                                    // Размер стека
            this,                                    // Передаём объект
            1,                                       // Приоритет
            &scanTaskHandle,                                 // Дескриптор
            runCore                         // Текущее ядро
        );

        if (result != pdPASS) // Проверяем создание задачи
        {
            printf("[ESPNOW] Failed to create scan task!\n"); // Выводим ошибку
            return EspNowInitResult::EspNowInitFailed;               // Возвращаем ошибку
        }
    }
    registrator.setScanAllowed(!link.isStaConnected());
    return answer; // Возвращаем результат
}

void ManagerEspNow::scanTask(void *arg) // Задача периодического поиска
{
    auto *self = static_cast<ManagerEspNow *>(arg); // Получаем объект менеджера
    TickType_t lastWake = xTaskGetTickCount();      // Запоминаем время запуска

    while (self->running) // Постоянный цикл
    {
        if (!self->registerESP_ && !self->scanChannel)
        {
            self->sendDiscoveryRequest(self);
        }
        vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(self->interval_scanTask));
    }
}

void ManagerEspNow::change_channelTask(void *arg)
{
    auto *self = static_cast<ManagerEspNow *>(arg); // Получаем объект менеджера
    vTaskDelay(pdMS_TO_TICKS(1000));
    int channel{1};
    int errors{};
    self->scanChannel = true;
    self->registrator.clear();
    while (self->running && channel < 14 && errors < 4)
    {
        if (self->link.setChannel(channel))
        {
            ++channel;
            errors = 0;
            self->sendDiscoveryRequest(self);
        }
        else
        {
            ++errors;
        }
        vTaskDelay(pdMS_TO_TICKS(300));
    }
    self->scanChannel = false;
    auto chek = self->registrator.get_channel();
    self->link.setChannel(chek.second ? chek.first : self->link.channelDefault());
    self->changeChannelTaskHandle = nullptr; // задача завершилась сама
    vTaskDelete(nullptr); // Удаляем текущую задачу
}

void ManagerEspNow::registerTask(void *arg)
{
    auto *self = static_cast<ManagerEspNow *>(arg); // Получаем объект менеджера
    TickType_t start = xTaskGetTickCount();
    const TickType_t duration = pdMS_TO_TICKS(1000*60*3); // Длительность 3 минуты

    while (self->running && (xTaskGetTickCount() - start) < duration) // Работаем две минуты
    {
        if (self->set_default_channel())
        {
            printf("[ESPNOW] TX регистрация: Текущий канал = %u\n", // Выводим текущий канал
                   static_cast<unsigned>(self->link.channel()));           // Преобразуем канал для printf
            if (self->restartTask)
            {
                self->restartTask = false;
                start = xTaskGetTickCount();
            }
            const auto id = self->hashCommandId();
            const auto data = NetworkCommandBuilder::request(NetworkCommand::RegisterRequest, id);
            if (self->link.isReady() && !data.empty())
            {
                const unsigned ms = uptimeMs();
                printf("[ESPNOW %u.%03u] TX  регистрация: запрос, req=%u\n",
                       ms / 1000, ms % 1000, static_cast<unsigned>(id));
                if (self->link.send(data))
                {
                    taskENTER_CRITICAL(&self->mux);
                    self->requestId.push_back(id);
                    taskEXIT_CRITICAL(&self->mux);
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(1000 * 30));
    }
    self->registerESP_ = false;
    self->scanChannels();
    self->registerTaskHandle = nullptr;     // задача завершилась сама
    vTaskDelete(nullptr); // Удаляем текущую задачу
}

bool ManagerEspNow::set_default_channel()
{
    const uint8_t channel{1};
    if (link.channel() != channel && link.isStaConnected())
    {
        if (link.disconnectFromAp())
        {
            return link.setChannel(channel);
        }
    }
    return link.setChannel(channel);
}

void ManagerEspNow::scanChannels() // Сканирование каналов
{

    if (!running || !registrator.isScan())
    {
        return;
    }
    BaseType_t result = xTaskCreatePinnedToCore( // Создаём задачу
        change_channelTask,                      // Функция задачи
        "change_channel",                        // Имя задачи
        4096,                                    // Размер стека
        this,                                    // Передаём объект
        2,                                       // Приоритет
        &changeChannelTaskHandle,                                 // Дескриптор
        runCore                                  // Текущее ядро
    );

    if (result != pdPASS) // Проверяем создание задачи
    {
        printf("[ESPNOW] Failed to create scanChannels!\n"); // Выводим ошибку
        return;                                               // Возвращаем ошибку
    }
}
void ManagerEspNow::begin() // Диспетчер принятых кадров
{
    if (!link.isReady())
    {
        return;
    }

    trimPending(); // Обрезаем очередь отправленных ID

    for (const ReceivedFrame &packet : link.read())
    {
        if (isOwnPacket(packet)) // Свой же кадр — пропускаем
        {
            continue;
        }

        if (packet.len < kHeaderSize) // Меньше шапки — не разобрать
        {
            continue;
        }

        const uint32_t id = readRequestId(packet); // ID из шапки

        switch (packet.data[0])
        {
        case static_cast<uint8_t>(NetworkCommand::DiscoveryRequest):
            onDiscoveryRequest(packet, id);
            break;

        case static_cast<uint8_t>(NetworkCommand::RegisterRequest):
            if (isWhitelist(packet.srcMac)) // Уже зарегистрирован — внутрь не заходим
            {
                printf("[ESPNOW]  MAC уже в whitelist\n");
            }
            else
            {
                onRegisterRequest(packet, id); // Новичок — регистрируем
            }
            break;

        case static_cast<uint8_t>(NetworkCommand::DiscoveryResponse):
            onDiscoveryResponse(packet, id);
            break;

        case static_cast<uint8_t>(NetworkCommand::RegisterResponse):
            onRegisterResponse(packet, id);
            break;

        default:
            break;
        }
    }
}

// --- запросы ---------------------------------------------------------------

void ManagerEspNow::onDiscoveryRequest(const ReceivedFrame &packet, uint32_t id) // «Кто рядом?»
{
    auto data = NetworkCommandBuilder::answer(NetworkCommand::DiscoveryResponse, id, link.channel(), link.channelSource());

    if (!link.isReady() || data.empty())
    {
        return;
    }

    const unsigned ms = uptimeMs();
    char from[18]{};
    printf("[ESPNOW %u.%03u] RX  скан: запрос кто рядом от %s, отвечаем\n",
           ms / 1000, ms % 1000, macText(packet.srcMac, from));
    link.send(data);
}

void ManagerEspNow::onRegisterRequest(const ReceivedFrame &packet, uint32_t id) // Регистрация
{
    if (!registerESP_) // Принимаем регистрацию только в своём окне
    {
        return;
    }

    const uint64_t mac = get_mac_ESP(packet.srcMac);

    if (packet.len < kHeaderSize + 64) // Нет подписи
    {
        return;
    }

    uint8_t signature[64]{};
    std::memcpy(signature, packet.data + kHeaderSize, sizeof(signature));

    const unsigned ms = uptimeMs();
    char from[18]{};

    if (ed25519API::verify(mac, signature) != Ed25519Result::Ok) // Чужая подпись
    {
        printf("[ESPNOW %u.%03u] RX  регистрация: запрос от %s, подпись НЕВЕРНА, игнорируем\n",
               ms / 1000, ms % 1000, macText(packet.srcMac, from));
        return;
    }

    if (whitelist.insert(mac).second) // Новый MAC — сразу на диск
    {
        saveWhitelist();
    }

    printf("[ESPNOW %u.%03u] RX регистрация: запрос от %s, подпись OK, whitelist: %zu адресов\n",
           ms / 1000, ms % 1000, macText(packet.srcMac, from), whitelist.size());

    auto data = NetworkCommandBuilder::answer(NetworkCommand::RegisterResponse, id, link.channel(), link.channelSource());

    if (link.isReady() && !data.empty())
    {
        link.send(data);
    }
}

// --- ответы ----------------------------------------------------------------

void ManagerEspNow::onDiscoveryResponse(const ReceivedFrame &packet, uint32_t id) // Ответ на наш скан
{
    if (packet.len < kHeaderSize + 2) // Канал + источник канала
    {
        return;
    }

    if (!isPendingId(id)) // Ответ не на наш запрос
    {
        return;
    }

    const uint8_t channel = packet.data[kHeaderSize];
    const auto source = static_cast<ChannelSource>(packet.data[kHeaderSize + 1]);

    const unsigned ms = uptimeMs();
    char from[18]{};
    printf("[ESPNOW %u.%03u] RX  скан: ответ на запрос кто рядом от %s, канал = %u (%s), req = %u\n",
           ms / 1000, ms % 1000, macText(packet.srcMac, from),
           static_cast<unsigned>(channel),
           source == ChannelSource::AccessPoint ? "от роутера" : "по умолчанию",
           static_cast<unsigned>(id));
    if (scanChannel && isWhitelist(packet.srcMac) && source == ChannelSource::AccessPoint)
    {
        manager_channel_scan mcu{};
        mcu.wifi = source == ChannelSource::AccessPoint;
        mcu.channel = channel;
        mcu.id = get_mac_ESP(packet.srcMac);
        registrator.add(mcu);
    }
}

void ManagerEspNow::onRegisterResponse(const ReceivedFrame &packet, uint32_t id) // Нас зарегистрировали
{
    if (!registerESP_ || !isPendingId(id)) // Не ждём или чужой ID
    {
        return;
    }

    const unsigned ms = uptimeMs();
    char from[18]{};
    printf("[ESPNOW %u.%03u] RX  регистрация: %s подтвердил наш запрос, req=%u\n",
           ms / 1000, ms % 1000, macText(packet.srcMac, from), static_cast<unsigned>(id));
}

// --- общие помощники -------------------------------------------------------

uint32_t ManagerEspNow::readRequestId(const ReceivedFrame &packet)
{
    uint32_t id = 0;
    std::memcpy(&id, packet.data + 1, sizeof(id));
    return id;
}

void ManagerEspNow::sendDiscoveryRequest(ManagerEspNow *self)
{
    if (!self)
    {
        return;
    }
    auto id = self->hashCommandId();
    auto data = NetworkCommandBuilder::request(NetworkCommand::DiscoveryRequest, id);
    if (self->link.isReady() && !data.empty())
    {
        const unsigned ms = uptimeMs();
        printf("[ESPNOW %u.%03u] TX  скан: ищем кто рядом, req=%u\n",
               ms / 1000, ms % 1000, static_cast<unsigned>(id));
        if (self->link.send(data))
        {
            taskENTER_CRITICAL(&self->mux);
            self->requestId.push_back(id);
            taskEXIT_CRITICAL(&self->mux);
        }
    }
}

bool ManagerEspNow::isOwnPacket(const ReceivedFrame &packet) const
{
    return std::memcmp(packet.srcMac, ownMac, sizeof(ownMac)) == 0;
}

bool ManagerEspNow::isPendingId(uint32_t id) const
{
    bool found = false;

    taskENTER_CRITICAL(&mux);
    for (uint32_t sentId : requestId)
    {
        if (sentId == id)
        {
            found = true;
            break;
        }
    }
    taskEXIT_CRITICAL(&mux);

    return found;
}

bool ManagerEspNow::isWhitelist(const uint8_t mac[6]) const
{
    return whitelist.find(get_mac_ESP(mac)) != whitelist.end();
}

void ManagerEspNow::trimPending()
{
    taskENTER_CRITICAL(&mux);
    while (requestId.size() > kPendingMax)
    {
        requestId.pop_front();
    }
    taskEXIT_CRITICAL(&mux);
}
EspNowInitResult ManagerEspNow::registerESP()
{
    if (registerESP_)
    {
        restartTask = true;
        return EspNowInitResult::Ok;
    }
    BaseType_t result = xTaskCreatePinnedToCore( // Создаём задачу
        registerTask,                            // Функция задачи
        "RegisterTask",                          // Имя задачи
        4096,                                    // Размер стека
        this,                                    // Передаём объект
        1,                                       // Приоритет
        &registerTaskHandle,                                 // Дескриптор
        runCore                                  // Текущее ядро
    );

    if (result != pdPASS) // Проверяем создание задачи
    {
        printf("[ESPNOW] Failed to create scan task!\n"); // Выводим ошибку
        return EspNowInitResult::EspNowInitFailed;               // Возвращаем ошибку
    }
    registerESP_ = true;
    return EspNowInitResult::Ok;
}

void ManagerEspNow::clear_whitelist()
{
    whitelist.clear();
    saveWhitelist();
}

uint64_t ManagerEspNow::get_mac_ESP() const
{
    uint64_t mac = 0;
    esp_efuse_mac_get_default(reinterpret_cast<uint8_t *>(&mac));
    return mac;
}

uint64_t ManagerEspNow::get_mac_ESP(const uint8_t srcMac[6]) const
{
    uint64_t mac = 0;
    std::memcpy(&mac, srcMac, 6);
    return mac;
}

uint32_t ManagerEspNow::hashCommandId() const
{
    uint32_t hash = 2166136261u; // FNV-1a: начальное значение

    for (uint8_t byte : ownMac) // Вмешиваем MAC устройства
    {
        hash = (hash ^ byte) * 16777619u;
    }

    const uint32_t random = esp_random(); // Случайное число от аппаратного ГПСЧ
    hash = (hash ^ random) * 16777619u;   // Вмешиваем случайное число

    // Финальное перемешивание: соседние значения не должны давать похожие хеши
    hash ^= hash >> 16;
    hash *= 0x7feb352dU;
    hash ^= hash >> 15;
    hash *= 0x846ca68bU;
    hash ^= hash >> 16;

    return hash;
}

bool ManagerEspNow::loadWhitelist() // Загружаем белый список из файла
{
    if (!esp_spiffs_mounted("spiffs")) // Раздел монтируется в main.cpp до init()
    {
        printf("[ESPNOW] whitelist: раздел spiffs не смонтирован\n");
        return false;
    }

    FILE *file = std::fopen(kWhitelistPath, "rb");

    if (file == nullptr)
    {
        printf("[ESPNOW] whitelist: файла нет, начинаем с пустого\n");
        return true; // Это не ошибка: список просто пустой
    }

    uint8_t magic[4]{};
    uint8_t version = 0;
    uint16_t count = 0;

    if (std::fread(magic, 1, sizeof(magic), file) != sizeof(magic) ||
        std::memcmp(magic, kWhitelistMagic, sizeof(magic)) != 0 ||
        std::fread(&version, 1, sizeof(version), file) != sizeof(version) ||
        version != kWhitelistVersion ||
        std::fread(&count, 1, sizeof(count), file) != sizeof(count))
    {
        std::fclose(file);
        printf("[ESPNOW] whitelist: файл повреждён, начинаем с пустого\n");
        return false;
    }

    whitelist.clear();

    for (uint16_t i = 0; i < count; ++i)
    {
        uint8_t bytes[6]{};

        if (std::fread(bytes, 1, sizeof(bytes), file) != sizeof(bytes))
        {
            break; // Файл короче, чем обещал заголовок
        }

        uint64_t mac = 0;
        std::memcpy(&mac, bytes, sizeof(bytes));
        whitelist.insert(mac);
    }

    std::fclose(file);

    printf("[ESPNOW] whitelist загружен: %zu адресов\n", whitelist.size());
    return true;
}

bool ManagerEspNow::saveWhitelist() // Сохраняем белый список в файл
{
    if (!esp_spiffs_mounted("spiffs")) // Раздел монтируется в main.cpp до init()
    {
        printf("[ESPNOW] whitelist: раздел spiffs не смонтирован\n");
        return false;
    }

    FILE *file = std::fopen(kWhitelistPath, "wb");

    if (file == nullptr)
    {
        printf("[ESPNOW] whitelist: не удалось открыть файл на запись\n");
        return false;
    }

    const uint16_t count = static_cast<uint16_t>(whitelist.size());

    std::fwrite(kWhitelistMagic, 1, sizeof(kWhitelistMagic), file);
    std::fwrite(&kWhitelistVersion, 1, sizeof(kWhitelistVersion), file);
    std::fwrite(&count, 1, sizeof(count), file);

    for (uint64_t mac : whitelist)
    {
        uint8_t bytes[6]{};
        std::memcpy(bytes, &mac, sizeof(bytes)); // Те же 6 байт, что пришли по эфиру
        std::fwrite(bytes, 1, sizeof(bytes), file);
    }

    std::fclose(file);

    printf("[ESPNOW] whitelist сохранён: %zu адресов\n", whitelist.size());
    return true;
}

ManagerEspNow::~ManagerEspNow()
{
    // Задачи обращаются к link и к членам класса: сначала останавливаем их,
    // только потом разрушаются члены (link закроет ESP-NOW/Wi-Fi).
    running = false;

    if (scanTaskHandle != nullptr)
    {
        vTaskDelete(scanTaskHandle);
        scanTaskHandle = nullptr;
    }
    if (registerTaskHandle != nullptr)
    {
        vTaskDelete(registerTaskHandle);
        registerTaskHandle = nullptr;
    }
    if (changeChannelTaskHandle != nullptr)
    {
        vTaskDelete(changeChannelTaskHandle);
        changeChannelTaskHandle = nullptr;
    }

    // Даём FreeRTOS завершить удаление задач до разрушения членов класса.
    vTaskDelay(pdMS_TO_TICKS(50));
}