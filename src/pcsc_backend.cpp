#include "pcsc_interface.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <memory>
#include <thread>
#include <winscard.h>

namespace smartcard {

// Guarantee protocol-neutral constants match the PC/SC SDK headers exactly.
static_assert(kStateUnaware == SCARD_STATE_UNAWARE, "kStateUnaware mismatch");
static_assert(kStateIgnore == SCARD_STATE_IGNORE, "kStateIgnore mismatch");
static_assert(kStateChanged == SCARD_STATE_CHANGED, "kStateChanged mismatch");
static_assert(kStateUnknown == SCARD_STATE_UNKNOWN, "kStateUnknown mismatch");
static_assert(kStateUnavailable == SCARD_STATE_UNAVAILABLE, "kStateUnavailable mismatch");
static_assert(kStateEmpty == SCARD_STATE_EMPTY, "kStateEmpty mismatch");
static_assert(kStatePresent == SCARD_STATE_PRESENT, "kStatePresent mismatch");
static_assert(kStateMute == SCARD_STATE_MUTE, "kStateMute mismatch");
static_assert(kStateUnpowered == SCARD_STATE_UNPOWERED, "kStateUnpowered mismatch");

namespace {

PcscResult mapResult(LONG code)
{
    PcscResult out;
    out.rawCode = static_cast<long>(code);
    if (code == SCARD_S_SUCCESS)
    {
        out.status = PcscStatus::Ok;
        out.message = "OK";
        return out;
    }

    out.message = pcsc_stringify_error(code);
    switch (code)
    {
        case SCARD_E_TIMEOUT:
            out.status = PcscStatus::Timeout;
            break;
        case SCARD_E_CANCELLED:
            out.status = PcscStatus::Cancelled;
            break;
        case SCARD_E_NO_READERS_AVAILABLE:
            out.status = PcscStatus::NoReaders;
            break;
        case SCARD_E_UNKNOWN_READER:
        case SCARD_E_READER_UNAVAILABLE:
            out.status = PcscStatus::ReaderUnavailable;
            break;
        case SCARD_E_NO_SERVICE:
        case SCARD_E_SERVICE_STOPPED:
        case SCARD_E_INVALID_HANDLE:
        case SCARD_F_COMM_ERROR:
        case SCARD_F_INTERNAL_ERROR:
            out.status = PcscStatus::ServiceUnavailable;
            break;
        default:
            out.status = PcscStatus::Error;
            break;
    }
    return out;
}

class RealPcscBackend final : public IPcscBackend {
public:
    RealPcscBackend()
        : start_(std::chrono::steady_clock::now())
    {
    }

    RealPcscBackend(const RealPcscBackend&) = delete;
    RealPcscBackend& operator=(const RealPcscBackend&) = delete;
    RealPcscBackend(RealPcscBackend&&) = delete;
    RealPcscBackend& operator=(RealPcscBackend&&) = delete;

    ~RealPcscBackend() override
    {
        if (hasContext_)
            SCardReleaseContext(context_);
    }

    PcscResult establishContext() override
    {
        if (hasContext_)
        {
            SCardReleaseContext(context_);
            hasContext_ = false;
        }

        const LONG rc = SCardEstablishContext(
            SCARD_SCOPE_SYSTEM,
            nullptr,
            nullptr,
            &context_
        );
        if (rc == SCARD_S_SUCCESS)
            hasContext_ = true;
        return mapResult(rc);
    }

    PcscResult releaseContext() override
    {
        if (!hasContext_)
            return PcscResult{PcscStatus::Ok, SCARD_S_SUCCESS, "OK"};

        const LONG rc = SCardReleaseContext(context_);
        hasContext_ = false;
        context_ = 0;
        return mapResult(rc);
    }

    PcscResult listReaders(std::vector<std::string>& outReaders) override
    {
        outReaders.clear();
        if (!hasContext_)
            return mapResult(SCARD_E_INVALID_HANDLE);

        DWORD length = 0;
        LONG rc = SCardListReaders(context_, nullptr, nullptr, &length);
        if (rc != SCARD_S_SUCCESS)
            return mapResult(rc);

        if (length == 0)
            return mapResult(SCARD_E_NO_READERS_AVAILABLE);

        // Reserve two trailing NUL bytes so malformed replies cannot cause heap over-read.
        std::vector<char> buffer(static_cast<std::size_t>(length) + 2, '\0');
        DWORD filledLength = length;
        rc = SCardListReaders(context_, nullptr, buffer.data(), &filledLength);
        if (rc != SCARD_S_SUCCESS)
            return mapResult(rc);

        const std::size_t actual =
            std::min<std::size_t>(static_cast<std::size_t>(filledLength), buffer.size() - 2);
        const char* p = buffer.data();
        const char* const end = buffer.data() + actual;
        while (p < end && *p != '\0')
        {
            const std::size_t nameLen = ::strnlen(p, static_cast<std::size_t>(end - p));
            if (nameLen == 0)
                break;
            outReaders.emplace_back(p, nameLen);
            p += nameLen + 1;
        }

        if (outReaders.empty())
            return mapResult(SCARD_E_NO_READERS_AVAILABLE);

        return mapResult(SCARD_S_SUCCESS);
    }

    PcscResult getStatusChange(std::uint32_t timeoutMs, PcscReaderState& state) override
    {
        if (!hasContext_)
            return mapResult(SCARD_E_INVALID_HANDLE);

        SCARD_READERSTATE raw{};
        raw.szReader = state.readerName.c_str();
        raw.dwCurrentState = static_cast<DWORD>(state.currentState);

        const LONG rc = SCardGetStatusChange(
            context_,
            static_cast<DWORD>(timeoutMs),
            &raw,
            1
        );

        if (rc == SCARD_S_SUCCESS)
        {
            state.eventState = static_cast<std::uint32_t>(raw.dwEventState);
            state.atr.clear();
            if (raw.cbAtr > 0 && raw.cbAtr <= sizeof(raw.rgbAtr))
            {
                state.atr.assign(raw.rgbAtr, raw.rgbAtr + raw.cbAtr);
            }
        }
        return mapResult(rc);
    }

    std::int64_t nowMs() const override
    {
        const auto elapsed = std::chrono::steady_clock::now() - start_;
        return std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count();
    }

    void sleepMs(std::int64_t durationMs, const StopCheck& shouldStop) override
    {
        constexpr std::int64_t kChunkMs = 50;
        std::int64_t remaining = durationMs;
        while (remaining > 0)
        {
            if (shouldStop && shouldStop())
                return;
            const std::int64_t step = std::min(remaining, kChunkMs);
            std::this_thread::sleep_for(std::chrono::milliseconds(step));
            remaining -= step;
        }
    }

private:
    std::chrono::steady_clock::time_point start_;
    SCARDCONTEXT context_ = 0;
    bool hasContext_ = false;
};

}  // namespace

std::unique_ptr<IPcscBackend> createRealPcscBackend()
{
    return std::make_unique<RealPcscBackend>();
}

}  // namespace smartcard
