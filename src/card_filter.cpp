#include "card_filter.hpp"

#include "atr_profile.hpp"

namespace smartcard {

CardEventFilter::CardEventFilter(FilterConfig config)
    : config_(config)
{
}

void CardEventFilter::resetForReconnect()
{
    rawState_ = RawPresence::Unknown;
    stableState_ = RawPresence::Unknown;
    counterKnown_ = false;
    lastCounter_ = 0;
    armed_ = false;
    currentMute_ = false;
    currentUnpowered_ = false;
    acceptedAwaitingAtr_ = false;
    lastEventFlags_ = 0;
    candidateSinceMs_ = 0;
    currentAtr_.clear();
}

std::vector<FilterEvent> CardEventFilter::onStatusSample(const RawStatusSample& sample)
{
    std::vector<FilterEvent> events;

    // Reject contradictory flags (both present and empty, or neither).
    if (sample.present == sample.empty)
        return events;

    const RawPresence nextState = sample.present ? RawPresence::Present : RawPresence::Empty;

    const std::uint16_t counter =
        static_cast<std::uint16_t>((sample.eventStateFlags >> 16) & 0xFFFFu);
    const std::uint16_t delta =
        static_cast<std::uint16_t>(counter - lastCounter_);

    const bool changed = (nextState != rawState_);
    const bool ambiguous =
        counterKnown_ &&
        (delta > 1 ||
         (delta == 1 && !changed) ||
         (delta == 0 && changed));

    if (ambiguous)
    {
        stats_.counterDiscontinuities++;
        FilterEvent ev;
        ev.type = FilterEventType::CounterDiscontinuity;
        ev.timestampMs = sample.timestampMs;
        ev.presence = nextState;
        ev.eventStateFlags = sample.eventStateFlags;
        ev.eventCounter = counter;
        ev.counterDelta = delta;
        events.push_back(ev);

        armed_ = false;
        stableState_ = RawPresence::Unknown;
        acceptedAwaitingAtr_ = false;
        currentAtr_.clear();
        currentMute_ = false;
        currentUnpowered_ = false;
        candidateSinceMs_ = sample.timestampMs;
    }
    else
    {
        // Settle any prior candidate state whose threshold elapsed before this transition arrived mid-poll.
        if (changed && counterKnown_)
        {
            auto preEvents = tick(sample.timestampMs);
            events.insert(events.end(), preEvents.begin(), preEvents.end());
        }

        if (changed && counterKnown_ &&
            rawState_ != stableState_ &&
            stableState_ != RawPresence::Unknown)
        {
            // Candidate excursion bounced back before reaching its stability threshold.
            stats_.suppressedBounces++;
            FilterEvent ev;
            ev.type = FilterEventType::SuppressedBounce;
            ev.timestampMs = sample.timestampMs;
            ev.presence = rawState_;
            ev.eventStateFlags = sample.eventStateFlags;
            ev.eventCounter = counter;
            ev.counterDelta = delta;
            ev.bounceDurationMs = sample.timestampMs - candidateSinceMs_;
            events.push_back(ev);
        }
    }

    if (changed || !counterKnown_)
    {
        rawState_ = nextState;
        candidateSinceMs_ = sample.timestampMs;
        stats_.rawTransitions++;

        FilterEvent ev;
        ev.type = FilterEventType::RawTransition;
        ev.timestampMs = sample.timestampMs;
        ev.presence = rawState_;
        ev.mute = (nextState == RawPresence::Present) && sample.mute;
        ev.eventStateFlags = sample.eventStateFlags;
        ev.eventCounter = counter;
        ev.counterDelta = counterKnown_ ? delta : 0;
        events.push_back(ev);

        if (nextState == RawPresence::Empty)
        {
            currentAtr_.clear();
            currentMute_ = false;
            currentUnpowered_ = false;
            // Keep acceptedAwaitingAtr_ across short raw bounces; clear only on StableEmptyReady,
            // CounterDiscontinuity, resetForReconnect(), or once DelayedAtrAvailable fires.
        }
    }

    lastEventFlags_ = sample.eventStateFlags;

    if (nextState == RawPresence::Present)
    {
        currentUnpowered_ = sample.unpowered;

        if (sample.mute != currentMute_)
        {
            FilterEvent ev;
            ev.type = FilterEventType::RawMuteChanged;
            ev.timestampMs = sample.timestampMs;
            ev.presence = nextState;
            ev.mute = sample.mute;
            ev.unpowered = sample.unpowered;
            ev.eventStateFlags = sample.eventStateFlags;
            ev.eventCounter = counter;
            ev.counterDelta = counterKnown_ ? delta : 0;
            events.push_back(ev);
        }

        if (sample.mute)
        {
            currentMute_ = true;
            currentAtr_.clear();
        }
        else
        {
            currentMute_ = false;
            if (isValidAtrLength(sample.atr.size()))
            {
                currentAtr_ = sample.atr;
                if (acceptedAwaitingAtr_ &&
                    stableState_ == RawPresence::Present &&
                    !ambiguous)
                {
                    acceptedAwaitingAtr_ = false;
                    stats_.eventsWithAtr++;
                    if (stats_.eventsWithoutAtr > 0)
                        stats_.eventsWithoutAtr--;

                    FilterEvent ev;
                    ev.type = FilterEventType::DelayedAtrAvailable;
                    ev.timestampMs = sample.timestampMs;
                    ev.presence = nextState;
                    ev.eventStateFlags = sample.eventStateFlags;
                    ev.eventCounter = counter;
                    ev.counterDelta = counterKnown_ ? delta : 0;
                    ev.acceptedEventNumber = stats_.acceptedEvents;
                    ev.atr = currentAtr_;
                    ev.atrHex = formatAtrHex(currentAtr_);
                    ev.profileName = matchAtrProfile(ev.atrHex);
                    events.push_back(ev);
                }
            }
            else if (changed || !counterKnown_)
            {
                // Avoid leaking a previous card's ATR if the new presence reports no valid ATR.
                currentAtr_.clear();
            }
        }
    }

    lastCounter_ = counter;
    counterKnown_ = true;

    auto timedEvents = tick(sample.timestampMs);
    events.insert(events.end(), timedEvents.begin(), timedEvents.end());
    return events;
}

std::vector<FilterEvent> CardEventFilter::tick(std::int64_t nowMs)
{
    std::vector<FilterEvent> events;

    if (!counterKnown_ || rawState_ == RawPresence::Unknown || rawState_ == stableState_)
        return events;

    const std::int64_t elapsed = nowMs - candidateSinceMs_;

    if (rawState_ == RawPresence::Empty && elapsed >= config_.removalThresholdMs)
    {
        stableState_ = RawPresence::Empty;
        armed_ = true;
        acceptedAwaitingAtr_ = false;
        currentAtr_.clear();

        FilterEvent ev;
        ev.type = FilterEventType::StableEmptyReady;
        ev.timestampMs = nowMs;
        ev.presence = RawPresence::Empty;
        ev.eventCounter = lastCounter_;
        events.push_back(ev);
    }
    else if (rawState_ == RawPresence::Present && elapsed >= config_.presentThresholdMs)
    {
        stableState_ = RawPresence::Present;

        if (armed_)
        {
            armed_ = false;
            stats_.acceptedEvents++;

            FilterEvent ev;
            ev.type = FilterEventType::CardAccepted;
            ev.timestampMs = nowMs;
            ev.presence = RawPresence::Present;
            ev.mute = currentMute_;
            ev.unpowered = currentUnpowered_;
            ev.eventStateFlags = lastEventFlags_;
            ev.eventCounter = lastCounter_;
            ev.acceptedEventNumber = stats_.acceptedEvents;

            if (!currentAtr_.empty() && !currentMute_)
            {
                ev.atr = currentAtr_;
                ev.atrHex = formatAtrHex(currentAtr_);
                ev.profileName = matchAtrProfile(ev.atrHex);
                stats_.eventsWithAtr++;
                acceptedAwaitingAtr_ = false;
            }
            else
            {
                stats_.eventsWithoutAtr++;
                if (currentMute_)
                    stats_.muteEvents++;
                acceptedAwaitingAtr_ = true;
            }

            events.push_back(ev);
        }
        else
        {
            FilterEvent ev;
            ev.type = FilterEventType::PresentNotRearmed;
            ev.timestampMs = nowMs;
            ev.presence = RawPresence::Present;
            ev.mute = currentMute_;
            ev.eventCounter = lastCounter_;
            events.push_back(ev);
        }
    }

    return events;
}

void CardEventFilter::recordReaderDisconnect()
{
    stats_.readerDisconnects++;
}

void CardEventFilter::recordServiceInterruption()
{
    stats_.serviceInterruptions++;
}

void CardEventFilter::recordRecovery()
{
    stats_.recoveries++;
}

}  // namespace smartcard
