#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace smartcard {

constexpr std::size_t kMaxAtrLength = 33;

bool isValidAtrLength(std::size_t len);
std::string formatAtrHex(const std::vector<std::uint8_t>& atr);
std::string matchAtrProfile(const std::string& atrHex);

}  // namespace smartcard
