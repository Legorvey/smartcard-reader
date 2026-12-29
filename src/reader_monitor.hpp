#pragma once

#include "card_filter.hpp"
#include "pcsc_interface.hpp"

#include <cstdint>
#include <functional>
#include <string>

namespace smartcard {

struct MonitorConfig {
    FilterConfig filter;
    std::uint32_t pollMs = 100;
    std::int64_t initialRetryMs = 1000;
    std::int64_t maxRetryMs = 5000;
    std::string readerMatch = "5122CL";
};

enum class MonitorPhase {
    NeedContext,
    NeedReader,
    Monitoring
};

struct MonitorCallbacks {
    std::function<void(const std::string&)> onInfo;
    std::function<void(const std::string&)> onWarn;
    std::function<void(const std::string&)> onDebug;
    std::function<void(const FilterEvent&)> onFilterEvent;
};

class ReaderMonitor {
public:
    ReaderMonitor(IPcscBackend& backend,
                  MonitorConfig config = MonitorConfig{},
                  MonitorCallbacks callbacks = MonitorCallbacks{});

    // Execute a single state-machine step (returns false if interrupted by shouldStop).
    bool step(const StopCheck& shouldStop = StopCheck{});

    // Loop step() until shouldContinue returns false, then release resources cleanly.
    void run(const std::function<bool()>& shouldContinue);

    // Explicitly release PC/SC context if held.
    bool shutdown();

    MonitorPhase phase() const { return phase_; }
    const std::string& selectedReader() const { return readerState_.readerName; }
    const FilterStats& stats() const { return filter_.stats(); }
    bool contextAcquired() const { return everEstablishedContext_; }
    bool contextReleasedCleanly() const { return lastReleaseOk_; }

private:
    void emitInfo(const std::string& msg) const;
    void emitWarn(const std::string& msg) const;
    void emitDebug(const std::string& msg) const;
    void dispatchEvents(const std::vector<FilterEvent>& events) const;
    void backoffSleep(const StopCheck& shouldStop);
    void resetBackoff();
    void handleServiceLoss(const std::string& reason, const StopCheck& shouldStop);
    void handleReaderLoss(const std::string& reason, const StopCheck& shouldStop);

    IPcscBackend& backend_;
    MonitorConfig config_;
    MonitorCallbacks callbacks_;
    CardEventFilter filter_;

    MonitorPhase phase_ = MonitorPhase::NeedContext;
    PcscReaderState readerState_;
    std::int64_t currentRetryMs_ = 1000;
    bool hasContext_ = false;
    bool everEstablishedContext_ = false;
    bool lastReleaseOk_ = true;
    bool awaitingRecovery_ = false;
    bool waitingReaderLogged_ = false;
    bool waitingServiceLogged_ = false;
};

}  // namespace smartcard
