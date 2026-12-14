#include "test_runner.h"

void testManagerChannelScan();
void testChannelScanDecisions();
void testNetworkCommandBuilder();

int g_testsRun = 0;
int g_testsFailed = 0;

int main()
{
    std::printf("===== ESP-NOW host tests =====\n");

    TEST_RUN(testManagerChannelScan);
    TEST_RUN(testChannelScanDecisions);
    TEST_RUN(testNetworkCommandBuilder);

    std::printf("===== %d test(s), %d failed =====\n", g_testsRun, g_testsFailed);
    return (g_testsFailed == 0) ? 0 : 1;
}
