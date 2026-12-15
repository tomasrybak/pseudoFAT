#include "shell/size_parser.hpp"

#include <cctype>
#include <charconv>
#include <limits>

namespace {

/**
 * Binary size units.
 */
constexpr int64_t KB = 1024;
constexpr int64_t MB = 1024 * KB;
constexpr int64_t GB = 1024 * MB;

/**
 * Converts a unit suffix to bytes, case-insensitive.
 *
 * @param unit suffix after the digits: "", "KB", "MB" or "GB"
 * @return bytes per unit (no suffix means MB), or 0 for an unknown unit
 */
int64_t unit_multiplier(std::string unit) {
    for (char& c : unit) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    if (unit.empty() || unit == "MB") {
        return MB;
    }
    if (unit == "KB") {
        return KB;
    }
    if (unit == "GB") {
        return GB;
    }
    return 0;
}

} // namespace

std::optional<int64_t> parse_size(const std::string& text) {
    std::size_t digits = 0;
    while (digits < text.size() &&
           std::isdigit(static_cast<unsigned char>(text[digits]))) {
        digits++;
    }
    if (digits == 0) {
        return std::nullopt;
    }

    const int64_t multiplier = unit_multiplier(text.substr(digits));
    if (multiplier == 0) {
        return std::nullopt;
    }

    constexpr int64_t max = std::numeric_limits<int64_t>::max();
    int64_t number = 0;
    const std::errc ec =
        std::from_chars(text.data(), text.data() + digits, number).ec;
    if (ec == std::errc::result_out_of_range || number > max / multiplier) {
        return max;
    }
    return number * multiplier;
}
