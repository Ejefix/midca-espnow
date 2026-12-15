#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <set>
#include <vector>

#include "esp_now.h"
#include "esp_event.h"
#include "freertos/FreeRTOS.h"
#include "espnow_result.h"
#include "network_command_builder.h"
#include "esp_now_link.h"
#include "manager_channel_scan.h"

class EspNowTestAccess; // test friend: overrides internal timers without public API

/*
 * ManagerEspNow — ESP-NOW link manager.
 */
class ManagerEspNow // ESP-NOW network manager
{
public:
  /*
   * Mode — manager state:
   *   Normal      — normal operation (periodic device discovery);
   *   Registering — the registration window is open;
   *   Scanning    — a channel scan is in progress.
   */
  enum class Mode : uint8_t
  {
    Normal = 0,
    Registering,
    Scanning
  };

  EspNowInitResult init(int core); // initialize the manager

  /*
   * ~ManagerEspNow — graceful shutdown of the manager.
   * What it does: raises the "not running" flag, deletes all created tasks,
   * then destroys the link (ESP-NOW/Wi-Fi) and the registrator.
   */
  ~ManagerEspNow();
  Mode begin(); // process received packets; returns the state

  EspNowInitResult registerESP(int sec = 3 * 60);
  void clear_whitelist();

  // setCountry — 2.4 GHz country code (two letters); applied by EspNowLink::init().
  // Static so it can be called before init(); routed from espnowAPI::setCountry().
  static void setCountry(const char *code);

private:
  friend class EspNowTestAccess; // tests may override internal timers (see tests/test_access.h)

  static ManagerEspNow *mActive; // current instance, used only by EspNowTestAccess

  // Test/tuning hooks, not exposed through the public API.
  static void setWhitelistSyncInterval(uint32_t seconds);
  static void setScanInterval(uint32_t ms);
  // Test-only: use a fixed constant list for WhitelistResponse snapshots
  // (nullptr/0 = normal live whitelist). The pointer must stay valid while set.
  static void setWhitelistFixture(const uint64_t *list, size_t count);

  // scanChannels — explicit scan request used by tests through EspNowTestAccess;
  // asks ManagerChannelScan whether scanning is allowed (isScan()), then startScan().
  // The application never calls this: scans are started automatically by begin().
  EspNowInitResult scanChannels();

  static void scanTask(void *arg);           // periodic discovery task
  static void registerTask(void *arg);       // registration task
  static void change_channelTask(void *arg); // channel change task
  static void whitelistSyncTask(void *arg);  // periodic whitelist exchange task

  // startScan — executes the scan decision: starts change_channelTask.
  EspNowInitResult startScan();

  bool set_default_channel();
  // --- received frame handling: begin() is only a dispatcher ---
  static constexpr size_t mHeaderSize = 1 + sizeof(uint32_t); // command + id
  static constexpr size_t mPendingMax = 16;                   // how many IDs we remember (scan = 13 channels)

  static uint32_t readRequestId(const ReceivedFrame &packet); // ID from the frame header

  void sendDiscoveryRequest(ManagerEspNow *self);
  void addPendingId(uint32_t id);                      // register a request ID before sending
  void removePendingId(uint32_t id);                   // remove the ID if sending failed
  bool isOwnPacket(const ReceivedFrame &packet) const; // is it our own frame?
  bool isPendingId(uint32_t id) const;                 // are we waiting for this ID?
  bool isWhitelist(const uint8_t mac[6]) const;        // is the MAC already in the whitelist?
  bool isWhitelistEmpty() const;                       // is the list empty?
  bool isWhitelistFull() const;                        // is the max_whitelist limit reached?
  bool whitelistNeedsSave() const;                     // are there unsaved changes?
  void trimPending();                                  // trim the ID queue
  bool waitWhileRunning(uint32_t ms);                  // sleep, waking up on shutdown

  // One handler per command: requests above, responses below.
  void onDiscoveryRequest(const ReceivedFrame &packet, uint32_t id);
  void onRegisterRequest(const ReceivedFrame &packet, uint32_t id);
  void onDiscoveryResponse(const ReceivedFrame &packet, uint32_t id);
  void onRegisterResponse(const ReceivedFrame &packet, uint32_t id);
  void onWhitelistRequest(const ReceivedFrame &packet, uint32_t id);
  void onWhitelistResponse(const ReceivedFrame &packet, uint32_t id);

  // --- whitelist exchange ---
  void broadcastWhitelistRequest();
  static std::atomic<uint32_t> mWhitelistSyncIntervalMs; // default 30 min
  static const uint64_t *mTestWhitelistFixture;          // test-only fixed response list
  static size_t mTestWhitelistFixtureCount;              // 0 = use the live whitelist

  /*
   * The whitelist is stored as a file on SPIFFS: /spiffs/whitelistEspNow.bin
   * (partition label "spiffs"). The application decides whether to mount SPIFFS;
   * the component never mounts it. If SPIFFS is not mounted, the whitelist works
   * in RAM only: load/save print a warning and do nothing.
   * loadWhitelist — read at startup (called from init());
   * saveWhitelist — write (called right after adding a MAC).
   * A mounted write error keeps the list in RAM, marks it dirty, and retries later
   * (begin()/destructor).
   */
  bool loadWhitelist();
  bool saveWhitelist();
  uint64_t get_mac_ESP() const;
  uint64_t get_mac_ESP(const uint8_t srcMac[6]) const;
  uint32_t hashCommandId() const; // 32-bit hash: device MAC + random number

  /* setStatus — change the status; entering Normal resets ManagerChannelScan's timer. */
  void setStatus(Mode next);

  static constexpr int mMaxRegisterSec = 24 * 60 * 60; // max registration window, seconds

  ManagerChannelScan registrator{};
  EspNowLink link{}; // radio link object
  uint8_t ownMac[6]{};
  mutable portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
  std::deque<uint32_t> requestId;
  std::atomic<Mode> status{Mode::Normal}; // current manager state (shared between tasks)
  std::atomic<bool> restartTask{false};   // one-shot signal: extend the registration window
  std::set<uint64_t> whitelist{};
  mutable std::mutex whitelistMutex;            // protects whitelist
  std::atomic<bool> whitelistDirty{false};      // RAM is newer than NVS — needs saving
  std::atomic<uint32_t> whitelistRetryAtMs{0};  // when to retry the write (rate limit)
  static std::atomic<uint32_t> mScanIntervalMs; // periodic discovery interval (default 60 s)
  std::atomic<int> interval_register{1000 * 60 * 3};
  int runCore{0}; // core for all manager tasks (set by init)

  // Task lifecycle: the destructor sets running=false and waits for all tasks
  // to finish (the counter is incremented before task creation and decremented
  // as the last action of each task).
  std::atomic<int> runningTasks{0};
  std::atomic<bool> running{true};
  // Serializes registration-window transitions (registerESP / registerTask end).
  std::mutex stateMutex;
};
