option(AQR_WARNINGS "Compile AquariTK's own targets with extra warnings (/W4, or -Wall -Wextra)" OFF)
option(AQR_WARNINGS_AS_ERRORS "Treat warnings in AquariTK's own targets as errors" OFF)

# The options are private to each target, so projects that consume AquariTK keep their own 
# warning settings, and third-party code is not affected.
#
# Pass API_USER for targets that use AquariTK the way an application does.
function(aqr_target_warnings target)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "API_USER" "" "")

    if(AQR_WARNINGS)
        if(MSVC)
            # Headers outside the project (the Windows SDK, vcpkg) are external.
            target_compile_options(${target} PRIVATE /W4 /external:anglebrackets /external:W0)

            if(ARG_API_USER)
                target_compile_options(${target} PRIVATE /wd4244)
            endif()
        else()
            target_compile_options(${target} PRIVATE -Wall -Wextra)
        endif()
    endif()

    if(AQR_WARNINGS_AS_ERRORS)
        set_target_properties(${target} PROPERTIES COMPILE_WARNING_AS_ERROR ON)
    endif()
endfunction()
