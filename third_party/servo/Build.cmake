execute_process(
    COMMAND "${CARGO}" rustc --locked --release --color never
        --manifest-path "${CMAKE_CURRENT_LIST_DIR}/Cargo.toml"
        --target-dir "${CARGO_TARGET_DIR}" -- --print=native-static-libs
    ERROR_VARIABLE cargo_output
    ECHO_ERROR_VARIABLE
    COMMAND_ERROR_IS_FATAL ANY
)

if(NOT cargo_output MATCHES "native-static-libs: ([^\r\n]+)")
    message(FATAL_ERROR "rustc did not report the native link dependencies of Servo.")
endif()

file(WRITE "${LINK_LIBS}" "${CMAKE_MATCH_1}\n")

if(MSVC_ARCHIVER)
    set(list_command "${ARCHIVER}" /nologo /list "${CARGO_ARCHIVE}")
else()
    set(list_command "${ARCHIVER}" t "${CARGO_ARCHIVE}")
endif()
execute_process(
    COMMAND ${list_command}
    OUTPUT_VARIABLE archive_members
    COMMAND_ERROR_IS_FATAL ANY
)
string(REGEX MATCHALL "servo_default_resources-[^\r\n]+[.]rcgu[.]o" resource_members "${archive_members}")
list(LENGTH resource_members resource_count)
if(NOT resource_count EQUAL 1)
    message(FATAL_ERROR "Expected one Servo resource object in ${CARGO_ARCHIVE}, found ${resource_count}.")
endif()
if(MSVC_ARCHIVER)
    execute_process(
        COMMAND "${ARCHIVER}" /nologo "/extract:${resource_members}" "/out:${RESOURCE_OBJECT}" "${CARGO_ARCHIVE}"
        COMMAND_ERROR_IS_FATAL ANY
    )
else()
    execute_process(
        COMMAND "${ARCHIVER}" p "${CARGO_ARCHIVE}" "${resource_members}"
        OUTPUT_FILE "${RESOURCE_OBJECT}"
        COMMAND_ERROR_IS_FATAL ANY
    )
endif()
