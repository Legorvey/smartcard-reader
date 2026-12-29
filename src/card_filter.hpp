#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace smartcard {

struct FilterConfig {
    std::int64_t presentThresholdMs = 500;
    std::int64_t removalThresholdMs = 2000;
};

enum class RawPresence {
    Unknown,
    Empty,
    Present
};

struct RawStatusSample {
    std::int64_t timestampMs = 0;
    std::uint32_t eventStateFlags = 0;
    bool present = false;
    bool empty = false;
    bool mute = false;
    bool unpowered = false;
    std::vector<std::uint8_t> atr;
};

enum class FilterEventType {
    RawTransition,
    RawMuteChanged,
    SuppressedBounce,
    CounterDiscontinuity,
    StableEmptyReady,
    CardAccepted,
    PresentNotRearmed,
    DelayedAtrAvailable
};

struct FilterEvent {
    FilterEventType type = FilterEventType::RawTransition;
    std::int64_t timestampMs = 0;
    RawPresence presence = RawPresence::Unknown;
    bool mute = false;
    bool unpowered = false;
    std::uint32_t eventStateFlags = 0;
    std::uint16_t eventCounter = 0;
    std::uint16_t counterDelta = 0;
    std::int64_t bounceDurationMs = 0;
    std::uint64_t acceptedEventNumber = 0;
    std::vector<std::uint8_t> atr;
    std::string atrHex;
    std::string profileName;
};

struct FilterStats {
    std::uint64_t rawTransitions = 0;
    std::uint64_t suppressedBounces = 0;
    std::uint64_t counterDiscontinuities = 0;
    std::uint64_t acceptedEvents = 0;
    std::uint64_t eventsWithAtr = 0;
    std::uint64_t eventsWithoutAtr = 0;
    std::uint64_t muteEvents = 0;
    std::uint64_t readerDisconnects = 0;
    std::uint64_t serviceInterruptions = 0;
    std::uint64_t recoveries = 0;
};

class CardEventFilter {
public:
    explicit CardEventFilter(FilterConfig config = FilterConfig{});

    void resetForReconnect();

    std::vector<FilterEvent> onStatusSample(const RawStatusSample& sample);
    std::vector<FilterEvent> tick(std::int64_t nowMs);

    void recordReaderDisconnect();
    void recordServiceInterruption();
    void recordRecovery();

    const FilterConfig& config() const { return config_; }
    const FilterStats& stats() const { return stats_; }
    bool isArmed() const { return armed_; }
    RawPresence rawState() const { return rawState_; }
    RawPresence stableState() const { return stableState_; }

private:
    FilterConfig config_;
    FilterStats stats_;

    RawPresence rawState_ = RawPresence::Unknown;
    RawPresence stableState_ = RawPresence::Unknown;

    bool counterKnown_ = false;
    std::uint16_t lastCounter_ = 0;

    bool armed_ = false;
    bool currentMute_ = false;
    bool currentUnpowered_ = false;
    bool acceptedAwaitingAtr_ = false;
    std::uint32_t lastEventFlags_ = 0;
    std::int64_t candidateSinceMs_ = 0;
    std::vector<std::uint8_t> currentAtr_;
};

}  // namespace smartcard
