#pragma once
#include <cstdint>
#include <deque>
#include <mutex>

/*
 * ManagerChannelScan — channel scan decision manager.
 *
 * The single place that answers:
 *   - is channel scanning allowed now? (a STA connected to an access point has no
 *     say over the channel: the AP defines it, so scanning is prohibited);
 *   - do we need to scan now? (there are peers to look for and no reset event from
 *     the main class for the configured interval);
 *   - which channel should we be on, and do we need to change the current one?
 *
 * Timer model: the main class reports "channel is still fine" events
 * (resetTimer()/notePeerReply()); each reset pushes the deadline forward. If no
 * event arrives for scanTimeoutMs(), needScan() becomes true and ManagerEspNow
 * starts the scan. ManagerEspNow only feeds inputs and executes decisions.
 */
struct manager_channel_scan
{
    uint64_t id;
    uint8_t channel;
    bool wifi{};
};

class ManagerChannelScan
{
public:
    // --- inputs from ManagerEspNow / the radio state ---

    // setScanAllowed — allow/disallow channel scanning (false while connected to an AP).
    void setScanAllowed(bool allowed);

    // setPeersPresent — whether there is anyone in the whitelist to look for.
    void setPeersPresent(bool present);

    // setScanTimeout — interval without a reset event after which a scan is needed
    // (ManagerEspNow sets 3 × discovery interval).
    void setScanTimeout(uint32_t ms);

    // resetTimer — "the channel is still fine" event: restart the countdown.
    void resetTimer(uint32_t nowMs);

    // notePeerReply — a whitelisted peer answered; only AP-connected peers prove
    // that we are on the router channel and reset the timer.
    void notePeerReply(uint32_t nowMs, bool fromAccessPoint);

    // --- decisions ---

    // isScan — scanning is allowed by the radio state (not connected to an AP, enabled).
    bool isScan() const;

    // needScan — true when scanning is allowed, peers exist and the timer expired
    // since the last reset event.
    bool needScan(uint32_t nowMs) const;

    // selectChannel — which channel we should be on: the first AP channel reported by
    // whitelisted peers, or defaultChannel when there is no such report.
    uint8_t selectChannel(uint8_t defaultChannel) const;

    // --- scan candidates / lifecycle ---

    // clear — drop collected candidates (called when a scan starts).
    void clear();

    std::pair<uint8_t, bool> get_channel();
    void add(const manager_channel_scan &mcu);

 private:
    bool scanAllowed{false};           // scanning is not allowed by default
    bool scan{true};                   // scanning feature enabled
    bool peersPresent{false};          // whitelist is not empty
    uint32_t lastResetMs{0};           // last "channel is still fine" event
    uint32_t timeoutMs{180000};        // no reset event for this long -> scan needed
    std::deque<manager_channel_scan> mcs;
    mutable std::mutex mux; // protects the state above
};
