module;

#include <stdlib.h>

export module aqr.core:environment;

import std;

export namespace aqr::detail {

std::optional<std::string> environment_variable(const char* name) {
#ifdef _WIN32
    char* value = nullptr;
    std::size_t length = 0;

    if (_dupenv_s(&value, &length, name) != 0 || value == nullptr) {
        return std::nullopt;
    }

    std::string result(value, length > 0 ? length - 1 : 0);
    std::free(value);
    return result;
#else
    if (const char* value = std::getenv(name)) {
        return std::string(value);
    }

    return std::nullopt;
#endif
}

} // namespace aqr::detail
