#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace smartcard {

// Protocol-neutral PC/SC state flag bitmasks (verified against <winscard.h> in pcsc_backend.cpp).
constexpr std::uint32_t kStateUnaware = 0x0000u;
constexpr std::uint32_t kStateIgnore = 0x0001u;
constexpr std::uint32_t kStateChanged = 0x0002u;
constexpr std::uint32_t kStateUnknown = 0x0004u;
constexpr std::uint32_t kStateUnavailable = 0x0008u;
constexpr std::uint32_t kStateEmpty = 0x0010u;
constexpr std::uint32_t kStatePresent = 0x0020u;
constexpr std::uint32_t kStateMute = 0x0200u;
constexpr std::uint32_t kStateUnpowered = 0x0400u;

enum class PcscStatus {
    Ok,
    Timeout,
    Cancelled,
    NoReaders,
    ReaderUnavailable,
    ServiceUnavailable,
    Error
};

struct PcscResult {
    PcscStatus status = PcscStatus::Ok;
    long rawCode = 0;
    std::string message;
};

struct PcscReaderState {
    std::string readerName;
    std::uint32_t currentState = kStateUnaware;
    std::uint32_t eventState = 0;
    std::vector<std::uint8_t> atr;
};

using StopCheck = std::function<bool()>;

class IPcscBackend {
public:
    virtual ~IPcscBackend() = default;

    virtual PcscResult establishContext() = 0;
    virtual PcscResult releaseContext() = 0;
    virtual PcscResult listReaders(std::vector<std::string>& outReaders) = 0;
    virtual PcscResult getStatusChange(std::uint32_t timeoutMs, PcscReaderState& state) = 0;

    virtual std::int64_t nowMs() const = 0;
    virtual void sleepMs(std::int64_t durationMs, const StopCheck& shouldStop) = 0;
};

// Factory implemented in src/pcsc_backend.cpp (only TU linking libpcsclite).
std::unique_ptr<IPcscBackend> createRealPcscBackend();

}  // namespace smartcard
