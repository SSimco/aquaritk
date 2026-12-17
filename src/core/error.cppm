export module aqr.core:error;

import std;

namespace aqr::detail {

export [[noreturn]] void fail(std::string_view message, std::source_location where = std::source_location::current()) {
    std::println(std::cerr, "{}:{}: {}", where.file_name(), where.line(), message);
    std::abort();
}

export void require(bool condition, std::string_view message, std::source_location where = std::source_location::current()) {
    if (!condition) {
        fail(message, where);
    }
}

}
