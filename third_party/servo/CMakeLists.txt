find_program(AQR_SERVO_CARGO NAMES cargo HINTS "$ENV{CARGO_HOME}/bin" "$ENV{HOME}/.cargo/bin" "$ENV{USERPROFILE}/.cargo/bin" REQUIRED)

set(servo_cargo_dir "${CMAKE_CURRENT_BINARY_DIR}/cargo")
set(servo_link_libs "${CMAKE_CURRENT_BINARY_DIR}/servo-link-libs.rsp")

if(MSVC)
    # Stylo's build script runs Python. Name it, so that the Microsoft Store alias is not used.
    find_package(Python3 COMPONENTS Interpreter REQUIRED)

    # The prebuilt SpiderMonkey uses the release runtime, so debug runtime builds cannot link it.
    if(CMAKE_BUILD_TYPE STREQUAL "Debug")
        message(FATAL_ERROR "The Servo backend on Windows needs a Release or RelWithDebInfo build.")
    endif()

    set(servo_archive "${servo_cargo_dir}/release/aqr_servo_bridge.lib")
    set(servo_resources "${CMAKE_CURRENT_BINARY_DIR}/servo-resources.obj")

    # link.exe has no partial link, so the archive is used as Cargo writes it.
    add_custom_command(
        OUTPUT "${servo_archive}" "${servo_resources}" "${servo_link_libs}"
        COMMAND "${CMAKE_COMMAND}" -E env "PYTHON3=${Python3_EXECUTABLE}"
            "${CMAKE_COMMAND}"
            "-DCARGO=${AQR_SERVO_CARGO}"
            "-DCARGO_TARGET_DIR=${servo_cargo_dir}"
            "-DCARGO_ARCHIVE=${servo_archive}"
            "-DARCHIVER=${CMAKE_AR}"
            -DMSVC_ARCHIVER=ON
            "-DRESOURCE_OBJECT=${servo_resources}"
            "-DLINK_LIBS=${servo_link_libs}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/Build.cmake"
        DEPENDS Cargo.toml Cargo.lock bridge.rs accessibility.rs Build.cmake
        USES_TERMINAL
        VERBATIM
    )
    add_custom_target(aqr_servo_archive DEPENDS "${servo_archive}" "${servo_resources}" "${servo_link_libs}")
    add_library(aqr_deps::servo STATIC IMPORTED GLOBAL)
    set_target_properties(aqr_deps::servo PROPERTIES
        IMPORTED_LOCATION "${servo_archive}"
        INTERFACE_LINK_DEPENDS "${servo_link_libs}"
    )
    target_link_libraries(aqr_deps::servo INTERFACE "${servo_resources}")
    target_link_options(aqr_deps::servo INTERFACE "LINKER:@${servo_link_libs}")
    add_dependencies(aqr_deps::servo aqr_servo_archive)
    set_target_properties(aqr_deps::servo PROPERTIES
        AQR_SERVO_LINK_LIBS "${servo_link_libs}"
        AQR_SERVO_RESOURCES "${servo_resources}")
    return()
endif()

set(servo_cargo_archive "${servo_cargo_dir}/release/libaqr_servo_bridge.a")
set(servo_archive "${CMAKE_CURRENT_BINARY_DIR}/libaqr_servo_bridge.a")
set(servo_object "${CMAKE_CURRENT_BINARY_DIR}/servo-bridge.o")
set(servo_resources "${CMAKE_CURRENT_BINARY_DIR}/servo-resources.o")

# SpiderMonkey and Servo bundle native symbols that also exist in system libraries.
# The final linker can discard localized definitions if their COMDAT groups are retained.
add_custom_command(
    OUTPUT "${servo_archive}" "${servo_link_libs}"
    BYPRODUCTS "${servo_cargo_archive}" "${servo_object}" "${servo_resources}"
    COMMAND "${CMAKE_COMMAND}"
        "-DCARGO=${AQR_SERVO_CARGO}"
        "-DCARGO_TARGET_DIR=${servo_cargo_dir}"
        "-DCARGO_ARCHIVE=${servo_cargo_archive}"
        "-DARCHIVER=${CMAKE_AR}"
        "-DRESOURCE_OBJECT=${servo_resources}"
        "-DLINK_LIBS=${servo_link_libs}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/Build.cmake"
    COMMAND "${CMAKE_LINKER}" -r --force-group-allocation --undefined=aqr_servo_start -o "${servo_object}" "${servo_resources}" "${servo_cargo_archive}"
    COMMAND "${CMAKE_OBJCOPY}" --wildcard "--keep-global-symbol=aqr_servo_*" "${servo_object}"
    COMMAND "${CMAKE_AR}" rcs "${servo_archive}" "${servo_object}"
    DEPENDS Cargo.toml Cargo.lock bridge.rs accessibility.rs Build.cmake
    USES_TERMINAL
    VERBATIM
)
add_custom_target(aqr_servo_archive DEPENDS "${servo_archive}" "${servo_link_libs}")
add_library(aqr_deps::servo STATIC IMPORTED GLOBAL)
set_target_properties(aqr_deps::servo PROPERTIES
    IMPORTED_LOCATION "${servo_archive}"
    INTERFACE_LINK_DEPENDS "${servo_link_libs}"
)
target_link_libraries(aqr_deps::servo INTERFACE "-Wl,@\"${servo_link_libs}\"")
add_dependencies(aqr_deps::servo aqr_servo_archive)
set_target_properties(aqr_deps::servo PROPERTIES AQR_SERVO_LINK_LIBS "${servo_link_libs}")
