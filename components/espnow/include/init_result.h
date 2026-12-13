#pragma once
#include <cstdint>

/*
 * InitResult — РезультатИнициализации.
 *
 * Назначение: единый перечень ошибок, которые могут возникнуть при
 * инициализации любого класса проекта (пин GPIO, индикатор, аудио, задачи).
 *
 * Обязанности:
 *  - дать единообразный тип результата для всех init()-методов;
 *  - перечислить конкретные ошибки, а не «просто false»;
 *  - позволять единообразно печатать текст ошибки.
 *
 * Принцип: Ok — успех, любое другое значение — конкретная причина отказа.
 */
enum class InitResult : uint8_t
{
    Ok = 0,                    // всё поднялось

    // --- пин GPIO ---
    PinConfigFailed,           // gpio_config не удался

    // --- светодиод ---
    RmtCreateFailed,           // led_strip_new_rmt_device не удался
    LedTaskCreateFailed,       // не создалась задача мигания

    // --- микрофон I2S ---
    I2sCreateFailed,           // i2s_new_channel не удался
    I2sConfigFailed,           // i2s_channel_init_std_mode не удался
    I2sEnableFailed,           // i2s_channel_enable не удался

    // --- модели и AFE ---
    ModelPartitionMissing,     // не найден раздел model с моделями
    WakeModelMissing,          // в разделе нет модели слова активации
    AfeConfigFailed,           // afe_config_init вернул NULL
    AfeCreateFailed,           // create_from_config не удался
    FeedBufferAllocFailed,     // не хватило памяти под feed-буферы

    // --- задачи ---
    TaskCreateFailed,          // не создалась задача FreeRTOS

    // --- Wi-Fi и ESP-NOW ---
    WifiNvsFailed,             // NVS не инициализируется
    WifiNetifFailed,           // сетевой стек / event loop
    WifiInitFailed,            // esp_wifi_init / режим
    WifiStartFailed,           // esp_wifi_start
    WifiChannelFailed,         // не удалось выставить канал
    EspNowInitFailed,          // esp_now_init
    EspNowPeerFailed,          // esp_now_add_peer
    EspNowSendFailed,          // esp_now_send

    // --- команды MultiNet ---
    CommandModelMissing,       // в разделе нет модели команд (EN)
    CommandCreateFailed,       // не удалось создать MultiNet
    CommandBufferAllocFailed   // не хватило памяти под буфер команд
};

/*
 * initResultText — ТекстРезультата.
 * Что делает: переводит код результата в понятную русскую строку для лога.
 * Результат: текстовое описание; для неизвестного кода — «неизвестная ошибка».
 */
inline const char *initResultText(InitResult result)
{
    switch (result)
    {
    case InitResult::Ok:
        return "всё в порядке";
    case InitResult::PinConfigFailed:
        return "не удалось настроить пин GPIO";
    case InitResult::RmtCreateFailed:
        return "не удалось создать RMT-канал для светодиода";
    case InitResult::LedTaskCreateFailed:
        return "не удалось создать задачу мигания светодиода";
    case InitResult::I2sCreateFailed:
        return "не удалось создать канал I2S (микрофон)";
    case InitResult::I2sConfigFailed:
        return "не удалось настроить I2S (микрофон)";
    case InitResult::I2sEnableFailed:
        return "не удалось включить I2S (микрофон)";
    case InitResult::ModelPartitionMissing:
        return "не найден раздел model с моделями распознавания";
    case InitResult::WakeModelMissing:
        return "в разделе model нет модели слова активации";
    case InitResult::AfeConfigFailed:
        return "не удалось создать конфигурацию AFE";
    case InitResult::AfeCreateFailed:
        return "не удалось создать AFE (распознавание речи)";
    case InitResult::FeedBufferAllocFailed:
        return "не хватило памяти под буферы AFE";
    case InitResult::TaskCreateFailed:
        return "не удалось создать задачу FreeRTOS";
    case InitResult::WifiNvsFailed:
        return "не удалось инициализировать NVS (Wi-Fi)";
    case InitResult::WifiNetifFailed:
        return "не удалось поднять сетевой стек";
    case InitResult::WifiInitFailed:
        return "не удалось инициализировать Wi-Fi";
    case InitResult::WifiStartFailed:
        return "не удалось запустить Wi-Fi";
    case InitResult::WifiChannelFailed:
        return "не удалось выставить канал Wi-Fi";
    case InitResult::EspNowInitFailed:
        return "не удалось запустить ESP-NOW";
    case InitResult::EspNowPeerFailed:
        return "не удалось добавить получателя ESP-NOW";
    case InitResult::EspNowSendFailed:
        return "не удалось отправить кадр ESP-NOW";
    case InitResult::CommandModelMissing:
        return "в разделе model нет модели команд MultiNet";
    case InitResult::CommandCreateFailed:
        return "не удалось создать MultiNet (распознавание команд)";
    case InitResult::CommandBufferAllocFailed:
        return "не хватило памяти под буфер команд";
    }
    return "неизвестная ошибка инициализации";
}
