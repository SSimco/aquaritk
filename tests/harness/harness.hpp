#pragma once

#include <catch2/catch_test_macros.hpp>

namespace aqr::test {

namespace detail {
bool aborts_in_child(void (*action)(void*), void* context);
}

template <class Func>
bool aborts(Func action) {
    return detail::aborts_in_child([](void* context) { (*static_cast<Func*>(context))(); }, &action);
}

}

#define AQR_INTERNAL_ABORTS(macro_name, disposition, ...)                                                                                                  \
    do {                                                                                                                                                   \
        Catch::AssertionHandler catchAssertionHandler(macro_name##_catch_sr, CATCH_INTERNAL_LINEINFO, CATCH_INTERNAL_STRINGIFY(__VA_ARGS__), disposition); \
        try {                                                                                                                                              \
            if (::aqr::test::aborts([&] { __VA_ARGS__; })) {                                                                                               \
                catchAssertionHandler.handleMessage(Catch::ResultWas::Ok, "aborted");                                                                      \
            } else {                                                                                                                                       \
                catchAssertionHandler.handleMessage(Catch::ResultWas::ExplicitFailure, "did not abort");                                                   \
            }                                                                                                                                              \
        } catch (...) {                                                                                                                                    \
            catchAssertionHandler.handleUnexpectedInflightException();                                                                                     \
        }                                                                                                                                                  \
        catchAssertionHandler.complete();                                                                                                                  \
    } while (false)

#define CHECK_ABORTS(...) AQR_INTERNAL_ABORTS("CHECK_ABORTS", Catch::ResultDisposition::ContinueOnFailure, __VA_ARGS__)
#define REQUIRE_ABORTS(...) AQR_INTERNAL_ABORTS("REQUIRE_ABORTS", Catch::ResultDisposition::Normal, __VA_ARGS__)
