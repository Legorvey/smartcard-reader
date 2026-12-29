#include "reader_monitor.hpp"

#include <sstream>

namespace smartcard {

ReaderMonitor::ReaderMonitor(IPcscBackend& backend,
                             MonitorConfig config,
                             MonitorCallbacks callbacks)
    : backend_(backend)
    , config_(std::move(config))
    , callbacks_(std::move(callbacks))
    , filter_(config_.filter)
    , currentRetryMs_(1000)
{
    if (config_.initialRetryMs < 1)
        config_.initialRetryMs = 1;
    if (config_.maxRetryMs < config_.initialRetryMs)
        config_.maxRetryMs = config_.initialRetryMs;
    currentRetryMs_ = config_.initialRetryMs;
}

void ReaderMonitor::emitInfo(const std::string& msg) const
{
    if (callbacks_.onInfo)
        callbacks_.onInfo(msg);
}

void ReaderMonitor::emitWarn(const std::string& msg) const
{
    if (callbacks_.onWarn)
        callbacks_.onWarn(msg);
}

void ReaderMonitor::emitDebug(const std::string& msg) const
{
    if (callbacks_.onDebug)
        callbacks_.onDebug(msg);
}

void ReaderMonitor::dispatchEvents(const std::vector<FilterEvent>& events) const
{
    if (!callbacks_.onFilterEvent)
        return;
    for (const auto& ev : events)
        callbacks_.onFilterEvent(ev);
}

void ReaderMonitor::resetBackoff()
{
    currentRetryMs_ = config_.initialRetryMs;
}

void ReaderMonitor::backoffSleep(const StopCheck& shouldStop)
{
    emitDebug("Retry backoff sleep: " + std::to_string(currentRetryMs_) + " ms");
    backend_.sleepMs(currentRetryMs_, shouldStop);
    if (currentRetryMs_ >= config_.maxRetryMs / 2)
        currentRetryMs_ = config_.maxRetryMs;
    else
        currentRetryMs_ *= 2;
}

void ReaderMonitor::handleServiceLoss(const std::string& reason, const StopCheck& shouldStop)
{
    filter_.recordServiceInterruption();
    filter_.resetForReconnect();
    awaitingRecovery_ = true;
    waitingReaderLogged_ = false;

    if (hasContext_)
    {
        backend_.releaseContext();
        hasContext_ = false;
    }
    readerState_.readerName.clear();
    readerState_.currentState = kStateUnaware;
    phase_ = MonitorPhase::NeedContext;

    emitWarn("PC/SC service interrupted (" + reason + "); retrying");
    waitingServiceLogged_ = true;
    backoffSleep(shouldStop);
}

void ReaderMonitor::handleReaderLoss(const std::string& reason, const StopCheck& shouldStop)
{
    filter_.recordReaderDisconnect();
    filter_.resetForReconnect();
    awaitingRecovery_ = true;

    readerState_.readerName.clear();
    readerState_.currentState = kStateUnaware;
    phase_ = MonitorPhase::NeedReader;

    emitWarn("Reader unavailable (" + reason + "); rediscovering");
    waitingReaderLogged_ = true;
    backoffSleep(shouldStop);
}

bool ReaderMonitor::step(const StopCheck& shouldStop)
{
    if (shouldStop && shouldStop())
        return false;

    if (phase_ == MonitorPhase::NeedContext)
    {
        const PcscResult rc = backend_.establishContext();
        if (rc.status != PcscStatus::Ok)
        {
            if (!waitingServiceLogged_)
            {
                emitWarn("Waiting for PC/SC service: " + rc.message);
                waitingServiceLogged_ = true;
            }
            else
            {
                emitDebug("PC/SC context retry failed: " + rc.message);
            }
            backoffSleep(shouldStop);
            return !(shouldStop && shouldStop());
        }

        hasContext_ = true;
        everEstablishedContext_ = true;
        waitingServiceLogged_ = false;
        waitingReaderLogged_ = false;
        resetBackoff();
        phase_ = MonitorPhase::NeedReader;
        emitInfo("PC/SC context established");
        return true;
    }

    if (phase_ == MonitorPhase::NeedReader)
    {
        std::vector<std::string> readers;
        const PcscResult rc = backend_.listReaders(readers);
        if (rc.status == PcscStatus::ServiceUnavailable || rc.status == PcscStatus::Error)
        {
            handleServiceLoss(rc.message, shouldStop);
            return !(shouldStop && shouldStop());
        }
        if (rc.status != PcscStatus::Ok)
        {
            if (!waitingReaderLogged_)
            {
                emitWarn("Waiting for reader matching '" + config_.readerMatch +
                         "': " + rc.message);
                waitingReaderLogged_ = true;
            }
            else
            {
                emitDebug("Reader discovery retry: " + rc.message);
            }
            backoffSleep(shouldStop);
            return !(shouldStop && shouldStop());
        }

        const bool autoMatch = (config_.readerMatch == "auto");
        std::string selected;
        int matches = 0;
        for (const auto& name : readers)
        {
            emitDebug("Enumerated reader: " + name);
            if (autoMatch || name.find(config_.readerMatch) != std::string::npos)
            {
                selected = name;
                matches++;
            }
        }

        if (matches != 1)
        {
            if (!waitingReaderLogged_)
            {
                emitWarn("Expected 1 reader matching '" + config_.readerMatch +
                         "'; found " + std::to_string(matches) + "; retrying");
                waitingReaderLogged_ = true;
            }
            else
            {
                emitDebug("Matching reader count: " + std::to_string(matches));
            }
            backoffSleep(shouldStop);
            return !(shouldStop && shouldStop());
        }

        readerState_.readerName = selected;
        readerState_.currentState = kStateUnaware;
        readerState_.eventState = 0;
        readerState_.atr.clear();
        waitingReaderLogged_ = false;
        resetBackoff();
        filter_.resetForReconnect();
        phase_ = MonitorPhase::Monitoring;

        if (awaitingRecovery_)
        {
            filter_.recordRecovery();
            awaitingRecovery_ = false;
            emitInfo("Recovered contactless reader: " + selected);
        }
        else
        {
            emitInfo("Contactless reader selected: " + selected);
        }
        return true;
    }

    // MonitorPhase::Monitoring
    const PcscResult rc = backend_.getStatusChange(config_.pollMs, readerState_);
    if (shouldStop && shouldStop())
        return false;

    if (rc.status == PcscStatus::Cancelled)
    {
        handleServiceLoss("unexpected cancel: " + rc.message, shouldStop);
        return !(shouldStop && shouldStop());
    }
    if (rc.status == PcscStatus::ServiceUnavailable)
    {
        handleServiceLoss(rc.message, shouldStop);
        return !(shouldStop && shouldStop());
    }
    if (rc.status == PcscStatus::ReaderUnavailable || rc.status == PcscStatus::NoReaders)
    {
        handleReaderLoss(rc.message, shouldStop);
        return !(shouldStop && shouldStop());
    }
    if (rc.status == PcscStatus::Error)
    {
        handleReaderLoss(rc.message, shouldStop);
        return !(shouldStop && shouldStop());
    }

    const std::int64_t now = backend_.nowMs();

    if (rc.status == PcscStatus::Timeout)
    {
        dispatchEvents(filter_.tick(now));
        return true;
    }

    // PcscStatus::Ok
    const std::uint32_t flags = readerState_.eventState;
    if (flags & (kStateUnknown | kStateUnavailable | kStateIgnore))
    {
        std::ostringstream oss;
        oss << "state flags 0x" << std::hex << flags;
        handleReaderLoss(oss.str(), shouldStop);
        return !(shouldStop && shouldStop());
    }

    const bool present = (flags & kStatePresent) != 0;
    const bool empty = (flags & kStateEmpty) != 0;
    if (present == empty)
    {
        std::ostringstream oss;
        oss << "invalid card state flags 0x" << std::hex << flags;
        handleReaderLoss(oss.str(), shouldStop);
        return !(shouldStop && shouldStop());
    }

    RawStatusSample sample;
    sample.timestampMs = now;
    sample.eventStateFlags = flags;
    sample.present = present;
    sample.empty = empty;
    sample.mute = (flags & kStateMute) != 0;
    sample.unpowered = (flags & kStateUnpowered) != 0;
    sample.atr = readerState_.atr;

    {
        std::ostringstream oss;
        oss << "dwEventState=0x" << std::hex << flags
            << " counter=" << std::dec << ((flags >> 16) & 0xFFFFu)
            << " atrLen=" << sample.atr.size();
        emitDebug(oss.str());
    }

    dispatchEvents(filter_.onStatusSample(sample));
    readerState_.currentState = flags & ~kStateChanged;
    return true;
}

void ReaderMonitor::run(const std::function<bool()>& shouldContinue)
{
    const StopCheck shouldStop = [&]() -> bool {
        return shouldContinue && !shouldContinue();
    };

    while (!shouldStop())
    {
        if (!step(shouldStop))
            break;
    }

    shutdown();
}

bool ReaderMonitor::shutdown()
{
    if (!hasContext_)
    {
        lastReleaseOk_ = true;
        return true;
    }

    const PcscResult rc = backend_.releaseContext();
    hasContext_ = false;
    lastReleaseOk_ = (rc.status == PcscStatus::Ok);
    if (!lastReleaseOk_)
        emitWarn("PC/SC context release error: " + rc.message);
    return lastReleaseOk_;
}

}  // namespace smartcard
