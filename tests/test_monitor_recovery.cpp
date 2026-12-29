#include "../src/reader_monitor.hpp"

#include <cstdint>
#include <deque>
#include <iostream>
#include <string>
#include <vector>

using namespace smartcard;

namespace {

int g_testsRun = 0;
int g_testsFailed = 0;

void fail(const char* testName, int line, const std::string& msg)
{
    std::cerr << "[FAIL] " << testName << ":" << line << ": " << msg << '\n';
    g_testsFailed++;
}

#define CHECK(cond, msg)                          \
    do {                                          \
        if (!(cond)) {                            \
            fail(kTestName, __LINE__, (msg));     \
            return false;                         \
        }                                         \
    } while (0)

const std::vector<std::uint8_t> kEmoneyAtr = {
    0x3B, 0x88, 0x80, 0x01, 0x4A, 0x43, 0x4F, 0x50, 0x42, 0x4D, 0x42, 0x32, 0x60
};

struct StatusReply {
    PcscStatus status = PcscStatus::Timeout;
    std::uint32_t eventState = 0;
    std::vector<std::uint8_t> atr;
    std::int64_t advanceMs = 100;
    std::string message;
};

struct ListReply {
    PcscStatus status = PcscStatus::Ok;
    std::vector<std::string> readers;
    std::string message;
};

class FakePcscBackend final : public IPcscBackend {
public:
    std::deque<PcscStatus> establishReplies;
    std::deque<ListReply> listReplies;
    std::deque<StatusReply> statusReplies;

    std::deque<PcscStatus> releaseReplies;
    bool stopFlag = false;
    std::int64_t timeMs = 0;
    int establishCalls = 0;
    int releaseCalls = 0;
    int sleepChecks = 0;
    int stopAfterSleepChecks = 0;
    std::vector<std::int64_t> sleepDurations;
    bool interruptSleep = false;

    PcscResult establishContext() override
    {
        establishCalls++;
        PcscStatus st = PcscStatus::Ok;
        if (!establishReplies.empty())
        {
            st = establishReplies.front();
            establishReplies.pop_front();
        }
        return PcscResult{st, st == PcscStatus::Ok ? 0 : -1,
                          st == PcscStatus::Ok ? "OK" : "Service not running"};
    }

    PcscResult releaseContext() override
    {
        releaseCalls++;
        PcscStatus st = PcscStatus::Ok;
        if (!releaseReplies.empty())
        {
            st = releaseReplies.front();
            releaseReplies.pop_front();
        }
        return PcscResult{st, st == PcscStatus::Ok ? 0 : -1,
                          st == PcscStatus::Ok ? "OK" : "Release failed"};
    }

    PcscResult listReaders(std::vector<std::string>& outReaders) override
    {
        outReaders.clear();
        if (listReplies.empty())
            return PcscResult{PcscStatus::NoReaders, -1, "No readers"};

        ListReply r = listReplies.front();
        listReplies.pop_front();
        outReaders = r.readers;
        return PcscResult{r.status, r.status == PcscStatus::Ok ? 0 : -1,
                          r.message.empty() ? (r.status == PcscStatus::Ok ? "OK" : "List failed")
                                            : r.message};
    }

    PcscResult getStatusChange(std::uint32_t, PcscReaderState& state) override
    {
        if (statusReplies.empty())
        {
            timeMs += 100;
            return PcscResult{PcscStatus::Timeout, -1, "Timeout"};
        }

        StatusReply r = statusReplies.front();
        statusReplies.pop_front();
        timeMs += r.advanceMs;
        if (r.status == PcscStatus::Ok)
        {
            state.eventState = r.eventState;
            state.atr = r.atr;
        }
        return PcscResult{r.status, r.status == PcscStatus::Ok ? 0 : -1,
                          r.message.empty() ? (r.status == PcscStatus::Ok ? "OK" : "Status error")
                                            : r.message};
    }

    std::int64_t nowMs() const override { return timeMs; }

    void sleepMs(std::int64_t durationMs, const StopCheck& shouldStop) override
    {
        sleepDurations.push_back(durationMs);
        if (interruptSleep)
            return;
        std::int64_t remaining = durationMs;
        while (remaining > 0)
        {
            sleepChecks++;
            if (stopAfterSleepChecks > 0 && sleepChecks >= stopAfterSleepChecks)
                stopFlag = true;
            if (shouldStop && shouldStop())
                return;
            const std::int64_t step = remaining < 50 ? remaining : 50;
            timeMs += step;
            remaining -= step;
        }
    }
};

std::uint32_t flagsFor(std::uint16_t counter, std::uint32_t stateBits)
{
    return (static_cast<std::uint32_t>(counter) << 16) | stateBits;
}

bool test_startup_waiting_for_reader()
{
    constexpr const char* kTestName = "test_startup_waiting_for_reader";
    FakePcscBackend fake;
    fake.listReplies.push_back({PcscStatus::NoReaders, {}, "Cannot find a smart card reader"});
    fake.listReplies.push_back({PcscStatus::Ok, {
        "HID Global OMNIKEY 5122 [5122CL] 00 01",
        "HID Global OMNIKEY 5122 [5122] 00 00"
    }, ""});

    fake.statusReplies.push_back({PcscStatus::Ok, flagsFor(1, kStateEmpty), {}, 0, ""});
    fake.statusReplies.push_back({PcscStatus::Timeout, 0, {}, 2000, ""});
    fake.statusReplies.push_back({PcscStatus::Ok, flagsFor(2, kStatePresent), kEmoneyAtr, 100, ""});
    fake.statusReplies.push_back({PcscStatus::Timeout, 0, {}, 500, ""});

    ReaderMonitor monitor(fake);
    for (int i = 0; i < 7; ++i)
        CHECK(monitor.step(), "step should succeed");

    CHECK(monitor.phase() == MonitorPhase::Monitoring, "should be monitoring");
    CHECK(monitor.selectedReader() == "HID Global OMNIKEY 5122 [5122CL] 00 01",
          "must select contactless 5122CL interface");
    CHECK(monitor.stats().acceptedEvents == 1, "expected 1 accepted event");
    CHECK(monitor.stats().eventsWithAtr == 1, "expected ATR recorded");
    CHECK(fake.sleepDurations.size() == 1 && fake.sleepDurations[0] == 1000,
          "expected 1000ms retry sleep while waiting for reader");
    CHECK(monitor.shutdown(), "clean shutdown");
    CHECK(fake.releaseCalls == 1, "context released once");
    return true;
}

bool test_reader_disconnect_and_reconnect()
{
    constexpr const char* kTestName = "test_reader_disconnect_and_reconnect";
    FakePcscBackend fake;
    const std::vector<std::string> readers = {"HID Global OMNIKEY 5122 [5122CL] 00 01"};
    fake.listReplies.push_back({PcscStatus::Ok, readers, ""});
    fake.listReplies.push_back({PcscStatus::Ok, readers, ""});
    fake.listReplies.push_back({PcscStatus::Ok, readers, ""});

    // Normal startup + disconnect via SCARD_STATE_UNAVAILABLE.
    fake.statusReplies.push_back({PcscStatus::Ok, flagsFor(1, kStateEmpty), {}, 0, ""});
    fake.statusReplies.push_back({PcscStatus::Timeout, 0, {}, 2000, ""});
    fake.statusReplies.push_back({PcscStatus::Ok, flagsFor(2, kStateUnavailable), {}, 100, ""});
    // After first reconnect: card already present -> must NOT accept, then disconnect via ReaderUnavailable.
    fake.statusReplies.push_back({PcscStatus::Ok, flagsFor(1, kStatePresent), kEmoneyAtr, 0, ""});
    fake.statusReplies.push_back({PcscStatus::Timeout, 0, {}, 500, ""});
    fake.statusReplies.push_back({PcscStatus::ReaderUnavailable, 0, {}, 100, "Unknown reader"});
    // After second reconnect: stable empty -> accept card.
    fake.statusReplies.push_back({PcscStatus::Ok, flagsFor(1, kStateEmpty), {}, 0, ""});
    fake.statusReplies.push_back({PcscStatus::Timeout, 0, {}, 2000, ""});
    fake.statusReplies.push_back({PcscStatus::Ok, flagsFor(2, kStatePresent), kEmoneyAtr, 100, ""});
    fake.statusReplies.push_back({PcscStatus::Timeout, 0, {}, 500, ""});

    ReaderMonitor monitor(fake);
    for (int i = 0; i < 14; ++i)
        CHECK(monitor.step(), "step should keep running");

    CHECK(monitor.stats().readerDisconnects == 2, "expected 2 reader disconnects");
    CHECK(monitor.stats().recoveries == 2, "expected 2 recoveries");
    CHECK(monitor.stats().acceptedEvents == 1, "expected 1 accepted event after rearm");
    CHECK(monitor.shutdown(), "clean shutdown");
    return true;
}

bool test_pcsc_service_interruption_and_recovery()
{
    constexpr const char* kTestName = "test_pcsc_service_interruption_and_recovery";
    FakePcscBackend fake;
    const std::vector<std::string> readers = {"HID Global OMNIKEY 5122 [5122CL] 00 01"};

    fake.establishReplies.push_back(PcscStatus::Ok);
    fake.establishReplies.push_back(PcscStatus::ServiceUnavailable);
    fake.establishReplies.push_back(PcscStatus::ServiceUnavailable);
    fake.establishReplies.push_back(PcscStatus::Ok);

    fake.listReplies.push_back({PcscStatus::Ok, readers, ""});
    fake.listReplies.push_back({PcscStatus::Ok, readers, ""});

    fake.statusReplies.push_back({PcscStatus::ServiceUnavailable, 0, {}, 100, "Service stopped"});
    fake.statusReplies.push_back({PcscStatus::Ok, flagsFor(1, kStateEmpty), {}, 0, ""});
    fake.statusReplies.push_back({PcscStatus::Timeout, 0, {}, 2000, ""});
    fake.statusReplies.push_back({PcscStatus::Ok, flagsFor(2, kStatePresent), kEmoneyAtr, 100, ""});
    fake.statusReplies.push_back({PcscStatus::Timeout, 0, {}, 500, ""});

    MonitorConfig cfg;
    cfg.initialRetryMs = 500;
    cfg.maxRetryMs = 1500;
    ReaderMonitor monitor(fake, cfg);

    for (int i = 0; i < 11; ++i)
        CHECK(monitor.step(), "step should continue");

    CHECK(monitor.stats().serviceInterruptions == 1, "expected 1 service interruption");
    CHECK(monitor.stats().recoveries == 1, "expected 1 recovery");
    CHECK(monitor.stats().acceptedEvents == 1, "expected 1 accepted event after service recovery");
    CHECK(fake.establishCalls == 4, "expected 4 establishContext calls");
    CHECK(fake.sleepDurations.size() == 3, "expected 3 retry sleeps");
    CHECK(fake.sleepDurations[0] == 500, "initial backoff 500ms");
    CHECK(fake.sleepDurations[1] == 1000, "second backoff 1000ms");
    CHECK(fake.sleepDurations[2] == 1500, "capped backoff 1500ms");
    CHECK(monitor.shutdown(), "clean shutdown");
    CHECK(fake.releaseCalls == 2, "old context released on interruption + new on shutdown");
    return true;
}

bool test_graceful_shutdown_during_backoff()
{
    constexpr const char* kTestName = "test_graceful_shutdown_during_backoff";
    FakePcscBackend fake;
    fake.listReplies.push_back({PcscStatus::NoReaders, {}, "No readers"});
    fake.stopAfterSleepChecks = 3;

    ReaderMonitor monitor(fake);
    monitor.run([&]() { return !fake.stopFlag; });

    CHECK(fake.sleepChecks == 3, "sleepMs polled shouldStop and stopped on 3rd check");
    CHECK(fake.timeMs == 100, "backoff interrupted early at 100ms instead of full 1000ms");
    CHECK(monitor.contextAcquired(), "contextAcquired true");
    CHECK(monitor.contextReleasedCleanly(), "context released cleanly");
    CHECK(fake.releaseCalls == 1, "context released exactly once");
    return true;
}

bool test_unexpected_cancelled_recovers()
{
    constexpr const char* kTestName = "test_unexpected_cancelled_recovers";
    FakePcscBackend fake;
    const std::vector<std::string> readers = {"HID Global OMNIKEY 5122 [5122CL] 00 01"};
    fake.listReplies.push_back({PcscStatus::Ok, readers, ""});
    fake.listReplies.push_back({PcscStatus::Ok, readers, ""});
    fake.statusReplies.push_back({PcscStatus::Cancelled, 0, {}, 10, "Cancelled"});
    fake.statusReplies.push_back({PcscStatus::Ok, flagsFor(1, kStateEmpty), {}, 0, ""});

    ReaderMonitor monitor(fake);
    bool stopFlag = false;
    for (int i = 0; i < 6; ++i)
        CHECK(monitor.step([&]() { return stopFlag; }), "unexpected cancel must recover, not exit");

    CHECK(monitor.stats().serviceInterruptions == 1, "counted as service interruption");
    CHECK(monitor.stats().recoveries == 1, "recovered after unexpected cancel");
    CHECK(monitor.shutdown(), "clean shutdown");
    return true;
}

bool test_need_reader_error_reestablishes_context()
{
    constexpr const char* kTestName = "test_need_reader_error_reestablishes_context";
    FakePcscBackend fake;
    fake.listReplies.push_back({PcscStatus::Error, {}, "Internal IPC error"});
    fake.listReplies.push_back({PcscStatus::Ok, {"Reader 5122CL"}, ""});

    ReaderMonitor monitor(fake);
    for (int i = 0; i < 4; ++i)
        CHECK(monitor.step(), "step continues through error recovery");

    CHECK(fake.establishCalls == 2, "context re-established after NeedReader Error");
    CHECK(monitor.stats().serviceInterruptions == 1, "service interruption recorded");
    CHECK(monitor.stats().recoveries == 1, "recovery recorded");
    CHECK(monitor.phase() == MonitorPhase::Monitoring, "back in Monitoring phase");
    return true;
}

bool test_multiple_readers_and_auto_match()
{
    constexpr const char* kTestName = "test_multiple_readers_and_auto_match";
    {
        FakePcscBackend fake;
        fake.listReplies.push_back({PcscStatus::Ok, {"Reader A 5122CL", "Reader B 5122CL"}, ""});
        ReaderMonitor monitor(fake);
        monitor.step();
        monitor.step();
        CHECK(monitor.phase() == MonitorPhase::NeedReader, "must wait when multiple readers match");
    }
    {
        FakePcscBackend fake;
        fake.listReplies.push_back({PcscStatus::Ok, {"ACS ACR122U PICC Interface 00 00"}, ""});
        MonitorConfig cfg;
        cfg.readerMatch = "auto";
        ReaderMonitor monitor(fake, cfg);
        monitor.step();
        monitor.step();
        CHECK(monitor.phase() == MonitorPhase::Monitoring, "auto matches single reader");
        CHECK(monitor.selectedReader() == "ACS ACR122U PICC Interface 00 00", "auto selected sole reader");
    }
    return true;
}

bool test_contradictory_event_flags_trigger_rediscovery()
{
    constexpr const char* kTestName = "test_contradictory_event_flags_trigger_rediscovery";
    FakePcscBackend fake;
    fake.listReplies.push_back({PcscStatus::Ok, {"Reader 5122CL"}, ""});
    fake.statusReplies.push_back({PcscStatus::Ok, flagsFor(1, kStatePresent | kStateEmpty), {}, 10, ""});

    ReaderMonitor monitor(fake);
    monitor.step();
    monitor.step();
    monitor.step();
    CHECK(monitor.stats().readerDisconnects == 1, "contradictory present+empty triggers reader loss");
    CHECK(monitor.phase() == MonitorPhase::NeedReader, "returned to NeedReader");
    return true;
}

bool test_release_failure_reported()
{
    constexpr const char* kTestName = "test_release_failure_reported";
    FakePcscBackend fake;
    fake.releaseReplies.push_back(PcscStatus::Error);

    ReaderMonitor monitor(fake);
    monitor.step();
    CHECK(!monitor.shutdown(), "shutdown returns false on release error");
    CHECK(monitor.contextAcquired(), "contextAcquired true");
    CHECK(!monitor.contextReleasedCleanly(), "contextReleasedCleanly false");
    return true;
}

void runTest(const char* name, bool (*fn)())
{
    g_testsRun++;
    if (fn())
        std::cout << "[PASS] " << name << '\n';
}

}  // namespace

int main()
{
    std::cout << "Running ReaderMonitor recovery tests...\n";
    runTest("test_startup_waiting_for_reader", test_startup_waiting_for_reader);
    runTest("test_reader_disconnect_and_reconnect", test_reader_disconnect_and_reconnect);
    runTest("test_pcsc_service_interruption_and_recovery", test_pcsc_service_interruption_and_recovery);
    runTest("test_graceful_shutdown_during_backoff", test_graceful_shutdown_during_backoff);
    runTest("test_unexpected_cancelled_recovers", test_unexpected_cancelled_recovers);
    runTest("test_need_reader_error_reestablishes_context", test_need_reader_error_reestablishes_context);
    runTest("test_multiple_readers_and_auto_match", test_multiple_readers_and_auto_match);
    runTest("test_contradictory_event_flags_trigger_rediscovery", test_contradictory_event_flags_trigger_rediscovery);
    runTest("test_release_failure_reported", test_release_failure_reported);

    std::cout << "\nReaderMonitor summary: " << (g_testsRun - g_testsFailed)
              << "/" << g_testsRun << " passed\n";
    return g_testsFailed == 0 ? 0 : 1;
}
