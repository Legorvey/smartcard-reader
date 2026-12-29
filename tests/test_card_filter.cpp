#include "../src/atr_profile.hpp"
#include "../src/card_filter.hpp"

#include <cstdint>
#include <cstdlib>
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

const std::vector<std::uint8_t> kEktpAtr = {
    0x3B, 0x88, 0x80, 0x01, 0x57, 0x69, 0x4C, 0x4C, 0x20, 0x21, 0x06, 0x29, 0x19
};

const std::vector<std::uint8_t> kOtherAtr = {
    0x3B, 0x80, 0x80, 0x01, 0x01
};

RawStatusSample makeSample(std::int64_t ts,
                           std::uint16_t counter,
                           bool present,
                           std::vector<std::uint8_t> atr = {},
                           bool mute = false)
{
    RawStatusSample s;
    s.timestampMs = ts;
    s.present = present;
    s.empty = !present;
    s.mute = mute;
    s.eventStateFlags = (static_cast<std::uint32_t>(counter) << 16) |
                        (present ? 0x0020u : 0x0010u) |
                        (mute ? 0x0200u : 0u);
    s.atr = std::move(atr);
    return s;
}

std::size_t countType(const std::vector<FilterEvent>& events, FilterEventType t)
{
    std::size_t n = 0;
    for (const auto& e : events)
        if (e.type == t) ++n;
    return n;
}

void appendAll(std::vector<FilterEvent>& dst, const std::vector<FilterEvent>& src)
{
    dst.insert(dst.end(), src.begin(), src.end());
}

bool test_normal_present_and_remove()
{
    constexpr const char* kTestName = "test_normal_present_and_remove";
    CardEventFilter filter;
    std::vector<FilterEvent> all;

    // Initial empty -> becomes READY at 2000ms.
    appendAll(all, filter.onStatusSample(makeSample(0, 1, false)));
    CHECK(!filter.isArmed(), "should not be armed immediately");
    appendAll(all, filter.tick(1999));
    CHECK(!filter.isArmed(), "should not be armed at 1999ms");
    appendAll(all, filter.tick(2000));
    CHECK(filter.isArmed(), "should be armed at 2000ms");

    // Present e-money card.
    appendAll(all, filter.onStatusSample(makeSample(5000, 2, true, kEmoneyAtr)));
    appendAll(all, filter.tick(5499));
    CHECK(filter.stats().acceptedEvents == 0, "should not accept before 500ms");
    appendAll(all, filter.tick(5500));
    CHECK(filter.stats().acceptedEvents == 1, "should accept e-money at 500ms");
    CHECK(filter.stats().eventsWithAtr == 1, "should record ATR");

    bool sawEmoney = false;
    for (const auto& e : all)
    {
        if (e.type == FilterEventType::CardAccepted &&
            e.profileName == "Matches tested e-money ATR" &&
            e.atrHex == "3B 88 80 01 4A 43 4F 50 42 4D 42 32 60")
        {
            sawEmoney = true;
        }
    }
    CHECK(sawEmoney, "expected e-money ATR profile match");

    // Remove and rearm.
    appendAll(all, filter.onStatusSample(makeSample(8000, 3, false)));
    appendAll(all, filter.tick(10000));
    CHECK(filter.isArmed(), "should rearm after 2000ms empty");

    // Present e-KTP card.
    appendAll(all, filter.onStatusSample(makeSample(11000, 4, true, kEktpAtr)));
    appendAll(all, filter.tick(11500));
    CHECK(filter.stats().acceptedEvents == 2, "should accept e-KTP");
    CHECK(filter.stats().eventsWithAtr == 2, "should record second ATR");

    bool sawEktp = false;
    for (const auto& e : all)
    {
        if (e.type == FilterEventType::CardAccepted &&
            e.acceptedEventNumber == 2 &&
            e.profileName == "Matches tested e-KTP ATR")
        {
            sawEktp = true;
        }
    }
    CHECK(sawEktp, "expected e-KTP ATR profile match");
    return true;
}

bool test_repeated_short_false_removals()
{
    constexpr const char* kTestName = "test_repeated_short_false_removals";
    // Replays the 7-flap ~280ms instability observed in an earlier NanoPi test log.
    CardEventFilter filter;
    std::vector<FilterEvent> all;
    std::uint16_t c = 1;

    appendAll(all, filter.onStatusSample(makeSample(0, c++, false)));
    appendAll(all, filter.tick(2041));
    CHECK(filter.isArmed(), "must be armed before card presentation");

    appendAll(all, filter.onStatusSample(makeSample(17962, c++, true, kEmoneyAtr)));
    appendAll(all, filter.tick(18474));
    CHECK(filter.stats().acceptedEvents == 1, "event 1 accepted");

    const std::vector<std::pair<std::int64_t, std::int64_t>> flaps = {
        {20818, 21098},
        {21426, 21706},
        {22818, 23098},
        {23634, 23898},
        {24978, 25258},
        {25538, 25802},
        {27138, 27418}
    };

    for (const auto& flap : flaps)
    {
        appendAll(all, filter.onStatusSample(makeSample(flap.first, c++, false)));
        appendAll(all, filter.onStatusSample(makeSample(flap.second, c++, true, kEmoneyAtr)));
    }

    CHECK(filter.stats().acceptedEvents == 1, "flaps must not duplicate accepted events");
    CHECK(filter.stats().suppressedBounces == 7, "expected exactly 7 suppressed bounces");
    CHECK(countType(all, FilterEventType::SuppressedBounce) == 7, "expected 7 bounce events");
    CHECK(!filter.isArmed(), "must remain disarmed during flaps");

    // Final genuine removal.
    appendAll(all, filter.onStatusSample(makeSample(29367, c++, false)));
    appendAll(all, filter.tick(31366));
    CHECK(!filter.isArmed(), "should not rearm 1ms early");
    appendAll(all, filter.tick(31401));
    CHECK(filter.isArmed(), "should rearm after continuous empty >= 2000ms");
    return true;
}

bool test_long_stationary_card()
{
    constexpr const char* kTestName = "test_long_stationary_card";
    CardEventFilter filter;

    filter.onStatusSample(makeSample(0, 1, false));
    filter.tick(2000);
    filter.onStatusSample(makeSample(3000, 2, true, kEmoneyAtr));
    filter.tick(3500);

    for (std::int64_t t = 4000; t <= 123500; t += 1000)
        filter.tick(t);

    CHECK(filter.stats().acceptedEvents == 1, "120s stationary hold must emit exactly 1 event");
    CHECK(filter.stats().suppressedBounces == 0, "no bounces expected");
    return true;
}

bool test_rapid_legitimate_taps()
{
    constexpr const char* kTestName = "test_rapid_legitimate_taps";

    // Default 2000ms removal threshold: a 1000ms gap cannot rearm (documented limitation).
    {
        CardEventFilter filter;
        filter.onStatusSample(makeSample(0, 1, false));
        filter.tick(2000);
        filter.onStatusSample(makeSample(2500, 2, true, kEmoneyAtr));
        filter.tick(3000);
        filter.onStatusSample(makeSample(3200, 3, false));
        filter.onStatusSample(makeSample(4200, 4, true, kEktpAtr));
        filter.tick(4700);
        CHECK(filter.stats().acceptedEvents == 1, "gap < removalThresholdMs must not re-trigger");
        CHECK(filter.stats().suppressedBounces == 1, "short gap recorded as suppressed bounce");
    }

    // With configured shorter removal threshold (800ms), 1000ms gap triggers cleanly.
    {
        FilterConfig cfg;
        cfg.presentThresholdMs = 200;
        cfg.removalThresholdMs = 800;
        CardEventFilter filter(cfg);
        filter.onStatusSample(makeSample(0, 1, false));
        filter.tick(800);
        filter.onStatusSample(makeSample(1000, 2, true, kEmoneyAtr));
        filter.tick(1200);
        filter.onStatusSample(makeSample(1500, 3, false));
        filter.tick(2300);
        CHECK(filter.isArmed(), "should rearm after 800ms");
        filter.onStatusSample(makeSample(2500, 4, true, kEktpAtr));
        filter.tick(2700);
        CHECK(filter.stats().acceptedEvents == 2, "both taps accepted with shorter threshold");
    }
    return true;
}

bool test_startup_with_card_already_present()
{
    constexpr const char* kTestName = "test_startup_with_card_already_present";
    CardEventFilter filter;
    std::vector<FilterEvent> all;

    appendAll(all, filter.onStatusSample(makeSample(0, 1, true, kEmoneyAtr)));
    appendAll(all, filter.tick(500));
    CHECK(filter.stats().acceptedEvents == 0, "card present at startup must not trigger event");
    CHECK(countType(all, FilterEventType::PresentNotRearmed) == 1, "must report PresentNotRearmed");

    appendAll(all, filter.onStatusSample(makeSample(2000, 2, false)));
    appendAll(all, filter.tick(4000));
    CHECK(filter.isArmed(), "must arm after card removed >= removalThresholdMs");

    appendAll(all, filter.onStatusSample(makeSample(5000, 3, true, kEmoneyAtr)));
    appendAll(all, filter.tick(5500));
    CHECK(filter.stats().acceptedEvents == 1, "next legitimate tap accepted");
    return true;
}

bool test_counter_wraparound_16bit()
{
    constexpr const char* kTestName = "test_counter_wraparound_16bit";
    CardEventFilter filter;

    filter.onStatusSample(makeSample(0, 0xFFFEu, false));
    filter.tick(2000);
    filter.onStatusSample(makeSample(2500, 0xFFFFu, true, kEmoneyAtr));
    filter.tick(3000);
    filter.onStatusSample(makeSample(4000, 0x0000u, false));
    filter.tick(6000);
    filter.onStatusSample(makeSample(6500, 0x0001u, true, kEktpAtr));
    filter.tick(7000);

    CHECK(filter.stats().counterDiscontinuities == 0, "16-bit wraparound must not trigger discontinuity");
    CHECK(filter.stats().acceptedEvents == 2, "both events accepted across wraparound");
    return true;
}

bool test_counter_discontinuities()
{
    constexpr const char* kTestName = "test_counter_discontinuities";

    // Case 1: delta > 1
    {
        CardEventFilter filter;
        filter.onStatusSample(makeSample(0, 1, false));
        filter.tick(2000);
        auto ev = filter.onStatusSample(makeSample(3000, 4, true, kEmoneyAtr));
        CHECK(countType(ev, FilterEventType::CounterDiscontinuity) == 1, "delta > 1 discontinuity");
        CHECK(!filter.isArmed(), "must disarm on delta > 1");
        filter.tick(3500);
        CHECK(filter.stats().acceptedEvents == 0, "must not accept after discontinuity without rearm");
        filter.onStatusSample(makeSample(4000, 5, false));
        filter.tick(6000);
        CHECK(filter.isArmed(), "must recover after continuous empty");
    }

    // Case 2: delta == 1 && !changed
    {
        CardEventFilter filter;
        filter.onStatusSample(makeSample(0, 10, false));
        filter.tick(2000);
        auto ev = filter.onStatusSample(makeSample(2500, 11, false));
        CHECK(countType(ev, FilterEventType::CounterDiscontinuity) == 1, "delta==1 unchanged discontinuity");
        CHECK(!filter.isArmed(), "must disarm on delta==1 unchanged");
    }

    // Case 3: delta == 0 && changed
    {
        CardEventFilter filter;
        filter.onStatusSample(makeSample(0, 20, false));
        filter.tick(2000);
        auto ev = filter.onStatusSample(makeSample(2500, 20, true, kEmoneyAtr));
        CHECK(countType(ev, FilterEventType::CounterDiscontinuity) == 1, "delta==0 changed discontinuity");
        CHECK(!filter.isArmed(), "must disarm on delta==0 changed");
    }
    return true;
}

bool test_mute_missing_and_delayed_atr()
{
    constexpr const char* kTestName = "test_mute_missing_and_delayed_atr";

    // Subcase A: Mute clears before presentThresholdMs -> normal CardAccepted with ATR.
    {
        CardEventFilter filter;
        filter.onStatusSample(makeSample(0, 1, false));
        filter.tick(2000);
        auto e1 = filter.onStatusSample(makeSample(3000, 2, true, {}, true));
        CHECK(countType(e1, FilterEventType::RawMuteChanged) == 1, "mute entry emitted");
        auto e2 = filter.onStatusSample(makeSample(3200, 2, true, kEmoneyAtr, false));
        CHECK(countType(e2, FilterEventType::RawMuteChanged) == 1, "mute exit emitted");
        auto e3 = filter.tick(3500);
        CHECK(countType(e3, FilterEventType::CardAccepted) == 1, "accepted with ATR");
        CHECK(filter.stats().eventsWithAtr == 1, "ATR present after pre-threshold unmute");
        CHECK(filter.stats().muteEvents == 0, "no mute event recorded when cleared early");
    }

    // Subcase B: Mute persists past threshold -> accepted without ATR, then delayed ATR arrives.
    {
        CardEventFilter filter;
        filter.onStatusSample(makeSample(0, 1, false));
        filter.tick(2000);
        filter.onStatusSample(makeSample(3000, 2, true, {}, true));
        auto eAccept = filter.tick(3500);
        CHECK(countType(eAccept, FilterEventType::CardAccepted) == 1, "accepted while mute");
        CHECK(filter.stats().muteEvents == 1, "mute event counted");
        CHECK(filter.stats().eventsWithoutAtr == 1, "without-ATR counted");
        CHECK(filter.stats().eventsWithAtr == 0, "with-ATR initially 0");

        auto eDelay = filter.onStatusSample(makeSample(3800, 2, true, kEktpAtr, false));
        CHECK(countType(eDelay, FilterEventType::DelayedAtrAvailable) == 1, "delayed ATR emitted");
        CHECK(filter.stats().eventsWithAtr == 1, "with-ATR updated on delayed ATR");
        CHECK(filter.stats().eventsWithoutAtr == 0, "without-ATR decremented on delayed ATR");

        // Subsequent sample with ATR must not re-emit DelayedAtrAvailable.
        auto eDup = filter.onStatusSample(makeSample(4000, 2, true, kEktpAtr, false));
        CHECK(countType(eDup, FilterEventType::DelayedAtrAvailable) == 0, "delayed ATR emitted only once");
    }

    // Subcase C: Stale ATR must never leak across cards.
    {
        CardEventFilter filter;
        filter.onStatusSample(makeSample(0, 1, false));
        filter.tick(2000);
        filter.onStatusSample(makeSample(3000, 2, true, kEmoneyAtr));
        filter.tick(3500);
        filter.onStatusSample(makeSample(4000, 3, false));
        filter.tick(6000);
        filter.onStatusSample(makeSample(7000, 4, true, {}));
        auto e = filter.tick(7500);
        CHECK(countType(e, FilterEventType::CardAccepted) == 1, "second event accepted");
        CHECK(e[0].atr.empty(), "second card with missing ATR must not inherit first card ATR");
        CHECK(filter.stats().eventsWithAtr == 1, "only first event has ATR");
        CHECK(filter.stats().eventsWithoutAtr == 1, "second event lacks ATR");
    }
    return true;
}

bool test_delayed_atr_after_suppressed_bounce()
{
    constexpr const char* kTestName = "test_delayed_atr_after_suppressed_bounce";
    CardEventFilter filter;

    filter.onStatusSample(makeSample(0, 1, false));
    filter.tick(2000);
    filter.onStatusSample(makeSample(3000, 2, true, {}, true));
    auto eAccept = filter.tick(3500);
    CHECK(countType(eAccept, FilterEventType::CardAccepted) == 1, "accepted while mute/empty ATR");
    CHECK(filter.stats().eventsWithoutAtr == 1, "initially without ATR");

    // Short 280 ms false-removal bounce before delayed ATR arrives.
    auto eBounceStart = filter.onStatusSample(makeSample(4000, 3, false));
    CHECK(countType(eBounceStart, FilterEventType::StableEmptyReady) == 0, "short bounce must not rearm");

    auto eReturn = filter.onStatusSample(makeSample(4280, 4, true, kEmoneyAtr, false));
    CHECK(countType(eReturn, FilterEventType::SuppressedBounce) == 1, "bounce suppressed");
    CHECK(countType(eReturn, FilterEventType::DelayedAtrAvailable) == 1, "delayed ATR recovered after bounce");
    CHECK(filter.stats().acceptedEvents == 1, "still single logical event");
    CHECK(filter.stats().eventsWithAtr == 1, "eventsWithAtr incremented");
    CHECK(filter.stats().eventsWithoutAtr == 0, "eventsWithoutAtr decremented");

    // Subsequent bounce + return must NOT re-emit DelayedAtrAvailable.
    filter.onStatusSample(makeSample(5000, 5, false));
    auto eDup = filter.onStatusSample(makeSample(5250, 6, true, kEmoneyAtr, false));
    CHECK(countType(eDup, FilterEventType::DelayedAtrAvailable) == 0, "delayed ATR emitted only once");
    return true;
}

bool test_unpowered_card_without_atr()
{
    constexpr const char* kTestName = "test_unpowered_card_without_atr";
    CardEventFilter filter;

    filter.onStatusSample(makeSample(0, 1, false));
    filter.tick(2000);

    RawStatusSample unpow;
    unpow.timestampMs = 3000;
    unpow.present = true;
    unpow.empty = false;
    unpow.mute = false;
    unpow.unpowered = true;
    unpow.eventStateFlags = (2u << 16) | 0x0020u | 0x0400u;

    filter.onStatusSample(unpow);
    auto eAccept = filter.tick(3500);
    CHECK(countType(eAccept, FilterEventType::CardAccepted) == 1, "accepted unpowered event");
    CHECK(eAccept[0].unpowered, "unpowered flag propagated to CardAccepted");
    CHECK(eAccept[0].eventStateFlags == unpow.eventStateFlags, "eventStateFlags propagated");
    CHECK(eAccept[0].atr.empty(), "ATR empty for unpowered card");

    // Removal clears unpowered state cleanly for next card.
    filter.onStatusSample(makeSample(4000, 3, false));
    filter.tick(6000);
    filter.onStatusSample(makeSample(7000, 4, true, kEmoneyAtr, false));
    auto eNext = filter.tick(7500);
    CHECK(countType(eNext, FilterEventType::CardAccepted) == 1, "second event accepted");
    CHECK(!eNext[0].unpowered, "unpowered flag cleared for next card");
    CHECK(eNext[0].atrHex == "3B 88 80 01 4A 43 4F 50 42 4D 42 32 60", "next card ATR intact");
    return true;
}

bool test_discontinuity_clears_stale_atr()
{
    constexpr const char* kTestName = "test_discontinuity_clears_stale_atr";
    CardEventFilter filter;

    filter.onStatusSample(makeSample(0, 1, false));
    filter.tick(2000);
    filter.onStatusSample(makeSample(2500, 2, true, kEmoneyAtr));
    filter.tick(3000);
    CHECK(filter.stats().acceptedEvents == 1, "event 1 accepted");

    // Missed swap (Present -> Empty -> Present) with delta > 1 and no valid ATR.
    auto ev = filter.onStatusSample(makeSample(4000, 4, true, {}));
    CHECK(countType(ev, FilterEventType::CounterDiscontinuity) == 1, "delta>1 discontinuity");
    CHECK(!filter.isArmed(), "disarmed after discontinuity");

    // Re-arm and present a card with empty ATR: stale e-money ATR must never leak.
    filter.onStatusSample(makeSample(5000, 5, false));
    filter.tick(7000);
    filter.onStatusSample(makeSample(7500, 6, true, {}));
    auto e2 = filter.tick(8000);
    CHECK(countType(e2, FilterEventType::CardAccepted) == 1, "event 2 accepted");
    CHECK(e2[0].atr.empty(), "stale ATR must not leak after discontinuity");
    return true;
}

bool test_contradictory_flags_ignored()
{
    constexpr const char* kTestName = "test_contradictory_flags_ignored";
    CardEventFilter filter;

    RawStatusSample both;
    both.timestampMs = 0;
    both.present = true;
    both.empty = true;
    both.eventStateFlags = (1u << 16) | 0x0030u;
    CHECK(filter.onStatusSample(both).empty(), "both present and empty ignored");

    RawStatusSample neither;
    neither.timestampMs = 100;
    neither.present = false;
    neither.empty = false;
    neither.eventStateFlags = (1u << 16);
    CHECK(filter.onStatusSample(neither).empty(), "neither present nor empty ignored");
    CHECK(filter.stats().rawTransitions == 0, "no raw transitions recorded");
    return true;
}

bool test_short_present_bounce_suppressed()
{
    constexpr const char* kTestName = "test_short_present_bounce_suppressed";
    CardEventFilter filter;

    filter.onStatusSample(makeSample(0, 1, false));
    filter.tick(2000);
    CHECK(filter.isArmed(), "armed before short present glitch");

    filter.onStatusSample(makeSample(2500, 2, true, kEmoneyAtr));
    auto eReturn = filter.onStatusSample(makeSample(2750, 3, false));
    CHECK(countType(eReturn, FilterEventType::SuppressedBounce) == 1, "short present bounce suppressed");
    CHECK(filter.stats().acceptedEvents == 0, "short present bounce not accepted");
    CHECK(filter.stats().suppressedBounces == 1, "bounce counter incremented");
    return true;
}

bool test_reset_for_reconnect_and_atr_bounds()
{
    constexpr const char* kTestName = "test_reset_for_reconnect_and_atr_bounds";
    CHECK(!isValidAtrLength(0), "length 0 invalid");
    CHECK(isValidAtrLength(1), "length 1 valid");
    CHECK(isValidAtrLength(33), "length 33 valid");
    CHECK(!isValidAtrLength(34), "length 34 invalid");

    CardEventFilter filter;
    filter.onStatusSample(makeSample(0, 1, false));
    filter.tick(2000);
    filter.onStatusSample(makeSample(2500, 2, true, kEmoneyAtr));
    filter.tick(3000);
    CHECK(filter.stats().acceptedEvents == 1, "event 1 recorded before reset");

    filter.resetForReconnect();
    CHECK(!filter.isArmed(), "disarmed after resetForReconnect");
    CHECK(filter.rawState() == RawPresence::Unknown, "rawState reset");
    CHECK(filter.stableState() == RawPresence::Unknown, "stableState reset");
    CHECK(filter.stats().acceptedEvents == 1, "cumulative stats preserved across reconnect");
    return true;
}

bool test_threshold_settled_before_poll_timeout()
{
    constexpr const char* kTestName = "test_threshold_settled_before_poll_timeout";

    // Case A: Replays the v0.7 NanoPi boundary (EMPTY for 2027 ms, then PRESENT arrives mid-poll).
    {
        CardEventFilter filter;
        filter.onStatusSample(makeSample(559, 0, false));
        filter.tick(2589);
        filter.onStatusSample(makeSample(2916, 1, true, kEmoneyAtr));
        filter.tick(3423);
        CHECK(filter.stats().acceptedEvents == 1, "event 1 accepted");

        filter.onStatusSample(makeSample(3514, 2, false));
        auto ev = filter.onStatusSample(makeSample(5541, 3, true, kEmoneyAtr));
        CHECK(countType(ev, FilterEventType::StableEmptyReady) == 1,
              "2027ms empty must settle StableEmptyReady before transition");
        CHECK(countType(ev, FilterEventType::SuppressedBounce) == 0,
              "2027ms empty must not be misclassified as bounce");
        auto evAccept = filter.tick(6041);
        CHECK(countType(evAccept, FilterEventType::CardAccepted) == 1, "event 2 accepted after rearm");
        CHECK(filter.stats().acceptedEvents == 2, "2 logical events total");
    }

    // Case B: PRESENT held 540 ms (>= 500 ms), then EMPTY arrives before poll timeout.
    {
        CardEventFilter filter;
        filter.onStatusSample(makeSample(0, 1, false));
        filter.tick(2000);
        filter.onStatusSample(makeSample(10000, 2, true, kEmoneyAtr));
        auto ev = filter.onStatusSample(makeSample(10540, 3, false));
        CHECK(countType(ev, FilterEventType::CardAccepted) == 1,
              "540ms present must settle CardAccepted before transition to empty");
        CHECK(countType(ev, FilterEventType::SuppressedBounce) == 0,
              "540ms present must not be misclassified as bounce");
        CHECK(filter.stats().eventsWithAtr == 1, "ATR preserved on settled CardAccepted");
    }

    // Case C: Ambiguous discontinuity (delta=3) must NOT pre-settle StableEmptyReady.
    {
        CardEventFilter filter;
        filter.onStatusSample(makeSample(0, 1, false));
        filter.tick(2000);
        filter.onStatusSample(makeSample(2500, 2, true, kEmoneyAtr));
        filter.tick(3000);
        filter.onStatusSample(makeSample(20000, 3, false));
        auto ev = filter.onStatusSample(makeSample(22050, 6, true, kEmoneyAtr));
        CHECK(countType(ev, FilterEventType::CounterDiscontinuity) == 1, "discontinuity detected");
        CHECK(countType(ev, FilterEventType::StableEmptyReady) == 0,
              "ambiguous jump must not pre-settle StableEmptyReady");
        CHECK(!filter.isArmed(), "must remain disarmed after discontinuity");
    }

    return true;
}

bool test_configurable_thresholds()
{
    constexpr const char* kTestName = "test_configurable_thresholds";

    // Zero-threshold edge case.
    FilterConfig zeroCfg;
    zeroCfg.presentThresholdMs = 0;
    zeroCfg.removalThresholdMs = 0;
    CardEventFilter filter(zeroCfg);

    auto e1 = filter.onStatusSample(makeSample(0, 1, false));
    CHECK(countType(e1, FilterEventType::StableEmptyReady) == 1, "0ms removal arms immediately");
    auto e2 = filter.onStatusSample(makeSample(10, 2, true, kOtherAtr));
    CHECK(countType(e2, FilterEventType::CardAccepted) == 1, "0ms present accepts immediately");
    CHECK(e2.back().profileName == "Unknown ATR", "unknown ATR profile string");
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
    std::cout << "Running CardEventFilter unit tests...\n";
    runTest("test_normal_present_and_remove", test_normal_present_and_remove);
    runTest("test_repeated_short_false_removals", test_repeated_short_false_removals);
    runTest("test_long_stationary_card", test_long_stationary_card);
    runTest("test_rapid_legitimate_taps", test_rapid_legitimate_taps);
    runTest("test_startup_with_card_already_present", test_startup_with_card_already_present);
    runTest("test_counter_wraparound_16bit", test_counter_wraparound_16bit);
    runTest("test_counter_discontinuities", test_counter_discontinuities);
    runTest("test_mute_missing_and_delayed_atr", test_mute_missing_and_delayed_atr);
    runTest("test_delayed_atr_after_suppressed_bounce", test_delayed_atr_after_suppressed_bounce);
    runTest("test_unpowered_card_without_atr", test_unpowered_card_without_atr);
    runTest("test_discontinuity_clears_stale_atr", test_discontinuity_clears_stale_atr);
    runTest("test_contradictory_flags_ignored", test_contradictory_flags_ignored);
    runTest("test_short_present_bounce_suppressed", test_short_present_bounce_suppressed);
    runTest("test_reset_for_reconnect_and_atr_bounds", test_reset_for_reconnect_and_atr_bounds);
    runTest("test_threshold_settled_before_poll_timeout", test_threshold_settled_before_poll_timeout);
    runTest("test_configurable_thresholds", test_configurable_thresholds);

    std::cout << "\nCardEventFilter summary: " << (g_testsRun - g_testsFailed)
              << "/" << g_testsRun << " passed\n";
    return g_testsFailed == 0 ? 0 : 1;
}
