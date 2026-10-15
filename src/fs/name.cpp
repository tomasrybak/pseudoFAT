#include "fs/name.hpp"

namespace {

// ASCII only: a UTF-8 character such as 'č' takes several bytes, so the
// 8 + 3 limits would count bytes, not characters, and the same name could
// arrive in different byte forms (precomposed vs combining accent).
bool is_name_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
        || (c >= '0' && c <= '9') || c == '_' || c == '-';
}

bool is_valid_part(std::string_view part, std::size_t max_length) {
    if (part.empty() || part.size() > max_length) {
        return false;
    }
    for (char c : part) {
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
