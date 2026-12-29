#include "reader_monitor.hpp"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>

namespace {

constexpr const char* kVersionString = "Smart Card Reader Monitor v0.8";

volatile std::sig_atomic_t g_stopSignal = 0;

void handleStopSignal(int sig)
{
    g_stopSignal = sig;
}

const char* signalName(int sig)
{
    switch (sig)
    {
        case SIGINT:
            return "SIGINT";
        case SIGTERM:
            return "SIGTERM";
        case SIGHUP:
            return "SIGHUP";
        default:
            return "UNKNOWN";
    }
}

class DualLogger {
public:
    bool openFile(const std::string& path)
    {
        file_.open(path, std::ios::out | std::ios::trunc);
        if (!file_.is_open())
            return false;
        enabled_ = true;
        return true;
    }

    void writeLine(const std::string& line)
    {
        std::cout << line << '\n' << std::flush;
        if (enabled_)
        {
            file_ << line << '\n';
            flushAndCheck();
        }
    }

    void writeRaw(const std::string& text)
    {
        std::cout << text << std::flush;
        if (enabled_)
        {
            file_ << text;
            flushAndCheck();
        }
    }

private:
    void flushAndCheck()
    {
        file_.flush();
        if (!file_)
        {
            std::cerr << "[WARN] Log file write failed; continuing with stdout only\n";
            enabled_ = false;
        }
    }

    std::ofstream file_;
    bool enabled_ = false;
};

struct CliOptions {
    smartcard::MonitorConfig monitor;
    std::string logFile;
    bool verbose = false;
    bool debug = false;
    bool showHelp = false;
    bool showVersion = false;
};

void printUsage(std::ostream& os, const char* prog)
{
    os << kVersionString << "\n"
       << "Usage: " << prog << " [options]\n\n"
       << "Options:\n"
       << "  --present-ms <ms>     Stable card-present threshold (default: 500, 0..60000)\n"
       << "  --removal-ms <ms>     Stable card-empty rearm threshold (default: 2000, 0..60000)\n"
       << "  --poll-ms <ms>        PC/SC status poll timeout (default: 100, 10..5000)\n"
       << "  --retry-ms <ms>       Initial reconnect retry delay (default: 1000, 100..60000; cap max(5000, retry-ms))\n"
       << "  --reader-match <str>  Substring selecting reader, or 'auto' (default: 5122CL)\n"
       << "  --log-file <path>     Write identical flushed output and summary to log file\n"
       << "  -v, --verbose         Show raw PC/SC transitions, bounces, mute, discontinuities\n"
       << "  --debug               Implies --verbose and adds low-level PC/SC debug logs\n"
       << "  --version             Print version and exit\n"
       << "  -h, --help            Print this help and exit\n";
}

bool parseIntRange(const char* text, std::int64_t minVal, std::int64_t maxVal, std::int64_t& out)
{
    if (text == nullptr || *text == '\0')
        return false;
    errno = 0;
    char* end = nullptr;
    const long long val = std::strtoll(text, &end, 10);
    if (errno == ERANGE || end == text || *end != '\0')
        return false;
    if (val < minVal || val > maxVal)
        return false;
    out = static_cast<std::int64_t>(val);
    return true;
}

bool isValueOption(const std::string& arg)
{
    return arg == "--present-ms" || arg == "--removal-ms" ||
           arg == "--poll-ms" || arg == "--retry-ms" ||
           arg == "--reader-match" || arg == "--log-file";
}

bool parseArgs(int argc, char* argv[], CliOptions& opts, std::string& error)
{
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        if (arg == "-h" || arg == "--help")
        {
            opts.showHelp = true;
            return true;
        }
        if (arg == "--version")
        {
            opts.showVersion = true;
            return true;
        }
        if (arg == "-v" || arg == "--verbose")
        {
            opts.verbose = true;
            continue;
        }
        if (arg == "--debug")
        {
            opts.verbose = true;
            opts.debug = true;
            continue;
        }

        if (!isValueOption(arg))
        {
            error = "Unknown option: " + arg;
            return false;
        }

        if (i + 1 >= argc)
        {
            error = "Missing value for option: " + arg;
            return false;
        }

        const char* val = argv[++i];
        std::int64_t parsed = 0;

        if (arg == "--present-ms")
        {
            if (!parseIntRange(val, 0, 60000, parsed))
            {
                error = "Invalid --present-ms (expected 0..60000): " + std::string(val);
                return false;
            }
            opts.monitor.filter.presentThresholdMs = parsed;
        }
        else if (arg == "--removal-ms")
        {
            if (!parseIntRange(val, 0, 60000, parsed))
            {
                error = "Invalid --removal-ms (expected 0..60000): " + std::string(val);
                return false;
            }
            opts.monitor.filter.removalThresholdMs = parsed;
        }
        else if (arg == "--poll-ms")
        {
            if (!parseIntRange(val, 10, 5000, parsed))
            {
                error = "Invalid --poll-ms (expected 10..5000): " + std::string(val);
                return false;
            }
            opts.monitor.pollMs = static_cast<std::uint32_t>(parsed);
        }
        else if (arg == "--retry-ms")
        {
            if (!parseIntRange(val, 100, 60000, parsed))
            {
                error = "Invalid --retry-ms (expected 100..60000): " + std::string(val);
                return false;
            }
            opts.monitor.initialRetryMs = parsed;
            opts.monitor.maxRetryMs = std::max<std::int64_t>(5000, parsed);
        }
        else if (arg == "--reader-match")
        {
            if (*val == '\0')
            {
                error = "Invalid --reader-match (must be non-empty)";
                return false;
            }
            opts.monitor.readerMatch = val;
        }
        else if (arg == "--log-file")
        {
            if (*val == '\0')
            {
                error = "Invalid --log-file (must be non-empty)";
                return false;
            }
            opts.logFile = val;
        }
    }
    return true;
}

std::string formatTimePrefix(std::int64_t ms)
{
    std::ostringstream oss;
    oss << '[' << std::fixed << std::setprecision(3) << (static_cast<double>(ms) / 1000.0) << "s] ";
    return oss.str();
}

std::string formatHexFlags(std::uint32_t flags)
{
    std::ostringstream oss;
    oss << "0x" << std::uppercase << std::hex << flags;
    return oss.str();
}

void installSignalHandlers()
{
    struct sigaction sa{};
    sa.sa_handler = handleStopSignal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;  // Intentionally no SA_RESTART so blocking calls can interrupt cleanly.
    sigaction(SIGINT, &sa, nullptr);
    sigaction(SIGTERM, &sa, nullptr);
    sigaction(SIGHUP, &sa, nullptr);

    struct sigaction ign{};
    ign.sa_handler = SIG_IGN;
    sigemptyset(&ign.sa_mask);
    ign.sa_flags = 0;
    sigaction(SIGPIPE, &ign, nullptr);
}

}  // namespace

int main(int argc, char* argv[])
{
    // Line-buffered stdout ensures immediate output in SSH, redirected logs, and journald.
    std::setvbuf(stdout, nullptr, _IOLBF, 0);

    const char* progName = (argc > 0 && argv[0] != nullptr) ? argv[0] : "smartcard-reader";

    CliOptions opts;
    std::string parseError;
    if (!parseArgs(argc, argv, opts, parseError))
    {
        std::cerr << "[ERROR] " << parseError << "\n\n";
        printUsage(std::cerr, progName);
        return 2;
    }

    if (opts.showVersion)
    {
        std::cout << kVersionString << '\n';
        return 0;
    }

    if (opts.showHelp)
    {
        printUsage(std::cout, progName);
        return 0;
    }

    try
    {
        DualLogger logger;
        if (!opts.logFile.empty() && !logger.openFile(opts.logFile))
        {
            std::cerr << "[ERROR] Cannot open log file: " << opts.logFile << '\n';
            return 2;
        }

        installSignalHandlers();

        std::unique_ptr<smartcard::IPcscBackend> backend = smartcard::createRealPcscBackend();

        {
            std::ostringstream header;
            header << kVersionString << " - Card Information Monitor\n"
                   << "Thresholds: present=" << opts.monitor.filter.presentThresholdMs
                   << "ms removal=" << opts.monitor.filter.removalThresholdMs
                   << "ms poll=" << opts.monitor.pollMs
                   << "ms retry=" << opts.monitor.initialRetryMs << "ms"
                   << " reader=" << opts.monitor.readerMatch
                   << " mode=" << (opts.debug ? "debug" : (opts.verbose ? "verbose" : "default"));
            if (!opts.logFile.empty())
                header << " log=" << opts.logFile;
            header << "\nPress Ctrl+C or send SIGTERM/SIGHUP to stop\n\n";
            logger.writeRaw(header.str());
        }

        auto logLine = [&](const std::string& tag, const std::string& msg) {
            logger.writeLine(formatTimePrefix(backend->nowMs()) + tag + ' ' + msg);
        };

        smartcard::MonitorCallbacks callbacks;
        callbacks.onInfo = [&](const std::string& msg) {
            logLine("[OK]", msg);
        };
        callbacks.onWarn = [&](const std::string& msg) {
            logLine("[WARN]", msg);
        };
        callbacks.onDebug = [&](const std::string& msg) {
            if (opts.debug)
                logLine("[DEBUG]", msg);
        };
        callbacks.onFilterEvent = [&](const smartcard::FilterEvent& ev) {
            const std::string prefix = formatTimePrefix(ev.timestampMs);
            switch (ev.type)
            {
                case smartcard::FilterEventType::RawTransition:
                    if (opts.verbose)
                    {
                        std::ostringstream oss;
                        oss << prefix << "[RAW] "
                            << (ev.presence == smartcard::RawPresence::Present ? "CARD_PRESENT" : "CARD_EMPTY")
                            << " (counter=" << ev.eventCounter << ", delta=" << ev.counterDelta
                            << ", flags=" << formatHexFlags(ev.eventStateFlags) << ")";
                        logger.writeLine(oss.str());
                    }
                    break;

                case smartcard::FilterEventType::RawMuteChanged:
                    if (opts.verbose)
                    {
                        logger.writeLine(prefix + "[MUTE] " +
                                         (ev.mute ? "Card reported MUTE" : "Card exited MUTE"));
                    }
                    break;

                case smartcard::FilterEventType::SuppressedBounce:
                    if (opts.verbose)
                    {
                        std::ostringstream oss;
                        oss << prefix << "[BOUNCE] Suppressed short "
                            << (ev.presence == smartcard::RawPresence::Present ? "PRESENT" : "EMPTY")
                            << " (" << ev.bounceDurationMs << " ms)";
                        logger.writeLine(oss.str());
                    }
                    break;

                case smartcard::FilterEventType::CounterDiscontinuity:
                    if (opts.verbose)
                    {
                        std::ostringstream oss;
                        oss << prefix << "[AMBIGUOUS] Counter discontinuity"
                            << " (counter=" << ev.eventCounter << ", delta=" << ev.counterDelta << ")";
                        logger.writeLine(oss.str());
                    }
                    break;

                case smartcard::FilterEventType::StableEmptyReady:
                    logger.writeLine(prefix + "[READY] Remove-settled; ready for next card");
                    break;

                case smartcard::FilterEventType::CardAccepted:
                {
                    std::ostringstream oss;
                    oss << prefix << "[EVENT " << ev.acceptedEventNumber << "] CARD DETECTED\n";
                    if (!ev.atr.empty())
                    {
                        oss << prefix << "[INFO] ATR (" << ev.atr.size() << " bytes): " << ev.atrHex << '\n';
                        oss << prefix << "[PROFILE] " << ev.profileName << '\n';
                    }
                    else if (ev.mute)
                    {
                        oss << prefix << "[WARN] ATR unavailable (card reported MUTE; flags="
                            << formatHexFlags(ev.eventStateFlags) << ")\n";
                    }
                    else if (ev.unpowered)
                    {
                        oss << prefix << "[WARN] ATR unavailable (card reported UNPOWERED; flags="
                            << formatHexFlags(ev.eventStateFlags) << ")\n";
                    }
                    else
                    {
                        oss << prefix << "[WARN] ATR unavailable (empty ATR from reader; flags="
                            << formatHexFlags(ev.eventStateFlags) << ")\n";
                    }
                    logger.writeRaw(oss.str());
                    break;
                }

                case smartcard::FilterEventType::PresentNotRearmed:
                    logger.writeLine(prefix + "[WAIT] Card already present; remove card to arm");
                    break;

                case smartcard::FilterEventType::DelayedAtrAvailable:
                {
                    std::ostringstream oss;
                    oss << prefix << "[EVENT " << ev.acceptedEventNumber << "] DELAYED ATR\n";
                    oss << prefix << "[INFO] ATR (" << ev.atr.size() << " bytes): " << ev.atrHex << '\n';
                    oss << prefix << "[PROFILE] " << ev.profileName << '\n';
                    logger.writeRaw(oss.str());
                    break;
                }
            }
        };

        smartcard::ReaderMonitor monitor(*backend, opts.monitor, std::move(callbacks));
        monitor.run([]() { return g_stopSignal == 0; });

        if (g_stopSignal != 0)
        {
            logger.writeLine(std::string("[INFO] Stop requested by ") +
                             signalName(static_cast<int>(g_stopSignal)));
        }

        const auto& s = monitor.stats();
        std::ostringstream summary;
        summary << "\n--- Session Summary ---\n"
                << "Accepted presence events : " << s.acceptedEvents << '\n'
                << "Events with ATR          : " << s.eventsWithAtr << '\n'
                << "Events without ATR       : " << s.eventsWithoutAtr << '\n'
                << "Mute events              : " << s.muteEvents << '\n'
                << "Raw transitions          : " << s.rawTransitions << '\n'
                << "Suppressed bounces       : " << s.suppressedBounces << '\n'
                << "Counter discontinuities  : " << s.counterDiscontinuities << '\n'
                << "Reader disconnects       : " << s.readerDisconnects << '\n'
                << "PC/SC interruptions      : " << s.serviceInterruptions << '\n'
                << "Recoveries               : " << s.recoveries << '\n';
        logger.writeRaw(summary.str());

        if (!monitor.contextAcquired())
        {
            logger.writeLine("[OK] Clean shutdown (no active PC/SC context)");
            return 0;
        }
        if (monitor.contextReleasedCleanly())
        {
            logger.writeLine("[OK] PC/SC context released");
            return 0;
        }

        logger.writeLine("[WARN] PC/SC context release reported an error");
        return 1;
    }
    catch (const std::exception& e)
    {
        std::cerr << "[ERROR] Fatal exception: " << e.what() << '\n';
        return 1;
    }
}
