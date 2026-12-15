#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <vector>
#include "esp_now.h"
#include "esp_event.h"
#include "freertos/FreeRTOS.h"
#include "espnow_result.h"
#include "network_command_builder.h"

/*
 * EspNowLink — ESP-NOW link.
 *
 * Purpose: ESP-NOW transport between the audio board and the hardware controller.
 *
 * Principle: the class knows nothing about the frame format and creates no tasks.
 * It is given bytes and sends them; whatever arrives over the air is returned
 * as a frame with sender and receiver addresses.
 *
 * Responsibilities:
 *  - init() brings up NVS, Wi-Fi in STA mode without connecting, and ESP-NOW;
 *  - send() sends bytes over the air to everyone, sendTo() — to a specific device;
 *  - read() collects everything received since the previous call.
 */
// ESP-NOW v2 payload limit, bytes (ESP_NOW_MAX_DATA_LEN_V2 = 1470).
static constexpr size_t mMaxPayload = 1470;

/*
 * ReceivedFrame — received frame.
 *
 * What arrived from the air: who sent it, to whom, how many bytes, and the bytes themselves.
 * Frame boundaries are preserved: this is one ESP-NOW frame.
 */
struct ReceivedFrame
{
  uint8_t srcMac[6]{};         // sender MAC
  uint8_t dstMac[6]{};         // receiver MAC
  uint16_t len{};              // payload size (ESP-NOW v2 allows up to 1470 bytes)
  uint8_t data[mMaxPayload]{}; // payload data
};

class EspNowLink
{
  EspNowLink(const EspNowLink &) = delete;
  EspNowLink &operator=(const EspNowLink &) = delete;

public:
  EspNowLink() = default;
  ~EspNowLink();

  /*
   * init — initialize.
   * What it does: NVS → netif → event loop → Wi-Fi STA → channel → ESP-NOW.
   * Result: EspNowInitResult::Ok or the specific failure reason.
   */
  EspNowInitResult init();

  // isReady — the link is up and ready to operate.
  bool isReady() const;

  // channel — current Wi-Fi channel: own default or assigned by the access point.
  uint8_t channel() const;
  uint8_t channelDefault() const;

  // isStaConnected — whether we are connected to an access point.
  bool isStaConnected() const;

  // channelSource — where the current channel comes from: own default or the AP channel.
  ChannelSource channelSource() const;

  /*
   * setChannel — change channel.
   * What it does: switches Wi-Fi/ESP-NOW to the specified channel (1..13).
   * Needed by the scanner and for the registration rendezvous.
   * Result: true — the channel is set.
   */
  bool setChannel(uint8_t channel);

  /*
   * disconnectFromAp — disconnect from the access point.
   * What it does: disconnects STA from the router and waits for the driver to release the AP,
   * so that a common channel for registration can be set afterwards.
   * Result: true — there is no connection to the AP anymore.
   */
  bool disconnectFromAp();

  /*
   * send — send over the air.
   * What it does: sends bytes over the air to everyone (broadcast).
   * Result: true — the frame is queued for transmission.
   */
  bool send(const std::vector<uint8_t> &data);

  /*
   * sendTo — send to a device.
   * What it does: sends bytes to a specific device by MAC.
   * Result: true — the frame is queued for transmission.
   */
  bool sendTo(const uint8_t *mac, const std::vector<uint8_t> &data);

  /*
   * read — read received frames.
   * What it does: takes all received frames from the queue.
   * Result: all available frames with sender and receiver MAC;
   * if nothing arrived — an empty vector.
   */
  std::vector<ReceivedFrame> read();

private:
  friend class ManagerEspNow; // the only class allowed to configure the link

  /* Country code for the 2.4 GHz band (two letters, e.g. "BY"); applied in init().
   * Empty/invalid code leaves the ESP-IDF default ("01", channels 1..11).
   * Configured by ManagerEspNow::setCountry() (routed from espnowAPI::setCountry()). */
  static void setCountry(const char *code);

  // Releases everything acquired by init() (also used to roll back a failed init).
  void cleanup();

  // Ensures a unicast ESP-NOW peer exists; keeps only the last 5 added destinations
  // in a FIFO buffer and deletes the oldest one when a new peer arrives.
  // Must be called with sendMutex held.
  bool ensureUnicastPeer(const uint8_t *mac);

  // addUnicastPeer — add a unicast peer if it is not in the buffer yet.
  // Takes sendMutex internally.
  bool addUnicastPeer(const uint8_t *mac);

  // removeUnicastPeer — removes the peer only when the buffer is full (5);
  // otherwise nothing is removed. Takes sendMutex internally.
  bool removeUnicastPeer(const uint8_t *mac);

  // Default Wi-Fi channel: must match the controller channel.
  uint8_t mDefaultChannel = 7;
  // [ESPNOW] callback stores the received frame in the queue.
  static void onReceive(const esp_now_recv_info_t *info, const uint8_t *data, int dataLen);

  // Wi-Fi callback: tracks connection to the access point.
  static void onWifiEvent(void *arg, esp_event_base_t eventBase, int32_t eventId, void *data);

  static std::atomic<EspNowLink *> instance; // current object for the callback
  static std::atomic<int> mActiveCallbacks;  // callbacks currently using the object
  static std::atomic<bool> mClosing;         // set before the object is torn down
  static char mCountry[3];                   // two-letter country code, empty = default

  // Serializes esp_now_add_peer()/esp_now_send() from the manager tasks.
  std::mutex sendMutex;

  /* ESP-NOW allows 20 peers in total (broadcast included). Keep the last 5 added
   * unicast destinations; when a new peer is added, the oldest one is removed. */
  static constexpr size_t mMaxUnicastPeers = 5;
  std::deque<std::array<uint8_t, 6>> mUnicastPeers;

  static constexpr size_t mQueueSize = 15;
  ReceivedFrame queue[mQueueSize]{};
  uint8_t head{0};
  uint8_t tail{0};
  uint8_t count{0};
  portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;

  std::atomic<bool> ready{false};        // link is up (written in init/destructor)
  std::atomic<bool> staConnected{false}; // connected to an access point (written by the Wi-Fi event task)

  // What was actually acquired by init() — used for rollback and destructor.
  bool wifiInited{false};
  bool wifiStarted{false};
  bool handlerRegistered{false};
  bool espNowInited{false};
};
