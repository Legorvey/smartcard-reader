#include "atr_profile.hpp"

#include <iomanip>
#include <sstream>

namespace smartcard {

bool isValidAtrLength(std::size_t len)
{
    return len > 0 && len <= kMaxAtrLength;
}

std::string formatAtrHex(const std::vector<std::uint8_t>& atr)
{
    std::ostringstream oss;
    oss << std::uppercase << std::hex << std::setfill('0');
    for (std::size_t i = 0; i < atr.size(); ++i)
    {
        if (i > 0)
            oss << ' ';
        oss << std::setw(2) << static_cast<unsigned int>(atr[i]);
    }
    return oss.str();
}

// Built-in sample ATR profiles observed during testing.
// ATR matching checks byte equality only and is not unique card identification or authentication.
std::string matchAtrProfile(const std::string& atrHex)
{
    if (atrHex == "3B 88 80 01 4A 43 4F 50 42 4D 42 32 60")
        return "Matches tested e-money ATR";
    if (atrHex == "3B 88 80 01 57 69 4C 4C 20 21 06 29 19")
        return "Matches tested e-KTP ATR";
    return "Unknown ATR";
}

}  // namespace smartcard
