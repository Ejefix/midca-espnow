#include "test_runner.h"
#include "manager_channel_scan.h"

namespace
{
    manager_channel_scan makeEntry(uint64_t id, uint8_t channel, bool wifi)
    {
        manager_channel_scan entry{};
        entry.id = id;
        entry.channel = channel;
        entry.wifi = wifi;
        return entry;
    }
} // namespace

void testManagerChannelScan()
{
    ManagerChannelScan scan;

    // Scanning is disallowed by default; there are no candidates yet.
    CHECK(!scan.isScan());
    CHECK(!scan.get_channel().second);
    CHECK_EQ(scan.get_channel().first, 0);

    scan.setScanAllowed(true);
    CHECK(scan.isScan());
    scan.setScanAllowed(false);
    CHECK(!scan.isScan());
    scan.setScanAllowed(true);
    CHECK(scan.isScan());

    // Non-AP entries are stored but never selected as the channel source.
    scan.add(makeEntry(1, 3, false));
    CHECK(!scan.get_channel().second);
    CHECK_EQ(scan.get_channel().first, 0);

    scan.add(makeEntry(2, 7, true));
    auto channel = scan.get_channel();
    CHECK(channel.second);
    CHECK_EQ(channel.first, 7);

    // The first AP entry wins; a duplicate ID is ignored.
    scan.add(makeEntry(2, 9, true));
    scan.add(makeEntry(3, 11, true));
    channel = scan.get_channel();
    CHECK(channel.second);
    CHECK_EQ(channel.first, 7);

    // clear() drops all candidates.
    scan.clear();
    CHECK(!scan.get_channel().second);
    scan.add(makeEntry(4, 5, true));
    channel = scan.get_channel();
    CHECK(channel.second);
    CHECK_EQ(channel.first, 5);
}

void testChannelScanDecisions()
{
    ManagerChannelScan scan;
    scan.setScanTimeout(1000);

    // Not allowed / no peers -> no scan, even after the timeout.
    scan.resetTimer(100);
    CHECK(!scan.isScan());
    CHECK(!scan.needScan(5000));
    scan.setPeersPresent(true);
    CHECK(!scan.needScan(5000));

    // Allowed + peers + timer expired -> scan; a reset event postpones it.
    scan.setScanAllowed(true);
    CHECK(scan.isScan());
    scan.resetTimer(1000);
    CHECK(!scan.needScan(1999));
    CHECK(scan.needScan(2000));

    // A non-AP peer reply does not reset the timer; an AP peer reply does.
    scan.notePeerReply(2500, false);
    CHECK(scan.needScan(3000));
    scan.notePeerReply(3000, true);
    CHECK(!scan.needScan(3999));
    CHECK(scan.needScan(4000));

    // Connected to an AP -> scanning prohibited, even when the timer expired.
    scan.setScanAllowed(false);
    CHECK(!scan.isScan());
    CHECK(!scan.needScan(9000));

    // No peers -> no scan.
    scan.setScanAllowed(true);
    scan.setPeersPresent(false);
    CHECK(!scan.needScan(9000));

    // Channel choice: AP channel wins over the default; no AP report -> default.
    CHECK_EQ(scan.selectChannel(7), uint8_t{7});
    scan.add(makeEntry(10, 3, false));
    CHECK_EQ(scan.selectChannel(7), uint8_t{7});
    scan.add(makeEntry(11, 12, true));
    scan.add(makeEntry(12, 5, true));
    CHECK_EQ(scan.selectChannel(7), uint8_t{12});
}
