aqr_add_module(core
    INTERFACES
        core.cppm
        geometry.cppm
        locale.cppm
        color.cppm
        path.cppm
        signal.cppm
        animation.cppm
        handle.cppm
        callback.cppm
        function.cppm
        error.cppm
        log.cppm
        utf8.cppm
        timer.cppm
        scheduler.cppm
        environment.cppm
    PRIVATE_INTERFACES
        locale_data.cppm
    SOURCES
        locale.cpp
)

set(aqr_locale_keys)
if(NOT AQR_LOCALES STREQUAL "")
    foreach(aqr_locale IN LISTS AQR_LOCALES)
        string(REPLACE "_" "-" aqr_locale "${aqr_locale}")
        string(TOLOWER "${aqr_locale}" aqr_locale)
        if(NOT aqr_locale MATCHES "^[a-z]+(-[a-z0-9]+)*$")
            message(FATAL_ERROR "Invalid locale tag in AQR_LOCALES: '${aqr_locale}'")
        endif()
        list(APPEND aqr_locale_keys "${aqr_locale}")
    endforeach()
    list(APPEND aqr_locale_keys en-us)
    list(SORT aqr_locale_keys)
    list(REMOVE_DUPLICATES aqr_locale_keys)
    list(TRANSFORM aqr_locale_keys PREPEND "\"")
    list(TRANSFORM aqr_locale_keys APPEND "\"")

    # GCC emits unused constexpr data at -O0, including the unfiltered table.
    set_property(SOURCE locale_data.cppm APPEND PROPERTY COMPILE_OPTIONS
        "$<$<AND:$<CXX_COMPILER_ID:GNU>,$<NOT:$<CONFIG:Release,RelWithDebInfo,MinSizeRel>>>:-Og>")
endif()
list(LENGTH aqr_locale_keys aqr_locale_count)
list(JOIN aqr_locale_keys ", " aqr_locale_literals)
file(CONFIGURE OUTPUT aqr_locale_config.hpp CONTENT [=[
#define AQR_LOCALE_COUNT @aqr_locale_count@
#define AQR_LOCALE_KEYS @aqr_locale_literals@
]=] @ONLY)
target_include_directories(aqr_core PRIVATE "$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>")

if(MINGW)
    target_link_libraries(aqr_core PUBLIC stdc++exp winpthread)
endif()
