#include "fs/name.hpp"

namespace {

/**
 * Checks one character of a name. ASCII only: a UTF-8 character such as
 * 'č' takes several bytes, so the 8 + 3 limits would count bytes, not
 * characters, and the same name could arrive in different byte forms
 * (precomposed vs combining accent).
 *
 * @param c character to check
 * @return true for an ASCII letter, digit, '_' or '-'
 */
bool is_name_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
        || (c >= '0' && c <= '9') || c == '_' || c == '-';
}

/**
 * Checks the base or the extension of a name.
 *
 * @param part       the base or the extension, without the dot
 * @param max_length NAME_BASE_MAX or NAME_EXT_MAX
 * @return true if not empty, not too long and made of name characters
 */
bool is_valid_part(std::string_view part, std::size_t max_length) {
    if (part.empty() || part.size() > max_length) {
        return false;
    }
    for (const char c : part) {
        if (!is_name_char(c)) {
            return false;
        }
    }
    return true;
}

}  // namespace

bool is_valid_name(std::string_view name) {
    const std::size_t dot = name.find('.');
    if (dot == std::string_view::npos) {
        return is_valid_part(name, NAME_BASE_MAX);
    }
    // A second dot fails the extension check, since '.' is not a name char.
    return is_valid_part(name.substr(0, dot), NAME_BASE_MAX)
        && is_valid_part(name.substr(dot + 1), NAME_EXT_MAX);
}

std::vector<std::string_view> split_path(std::string_view path) {
    std::vector<std::string_view> components;
    std::size_t begin = 0;
    while (begin <= path.size()) {
        std::size_t end = path.find('/', begin);
        if (end == std::string_view::npos) {
            end = path.size();
        }
        if (end > begin) {
            components.push_back(path.substr(begin, end - begin));
        }
        begin = end + 1;
    }
    return components;
}
