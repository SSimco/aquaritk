include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(AQR_INSTALL_CMAKEDIR "${CMAKE_INSTALL_LIBDIR}/cmake/AquariTK")
set(AQR_INSTALL_MODULEDIR "${CMAKE_INSTALL_INCLUDEDIR}/aqr")

get_property(aqr_module_targets GLOBAL PROPERTY AQR_MODULE_TARGETS)

if(TARGET aqr_web_servo)
    get_target_property(servo_archive aqr_deps::servo IMPORTED_LOCATION)
    get_target_property(servo_link_libs aqr_deps::servo AQR_SERVO_LINK_LIBS)
    get_target_property(servo_resources aqr_deps::servo AQR_SERVO_RESOURCES)
    cmake_path(GET servo_archive FILENAME AQR_SERVO_ARCHIVE_NAME)
    install(FILES "${servo_archive}" DESTINATION "${CMAKE_INSTALL_LIBDIR}")
    install(FILES "${servo_link_libs}" DESTINATION "${CMAKE_INSTALL_LIBDIR}" RENAME aqr_servo_link_libs.rsp)
    if(servo_resources)
        cmake_path(GET servo_resources EXTENSION servo_resources_extension)
        install(FILES "${servo_resources}" DESTINATION "${CMAKE_INSTALL_LIBDIR}"
            RENAME "aqr_servo_resources${servo_resources_extension}")
        set(AQR_SERVO_RESOURCES_NAME "aqr_servo_resources${servo_resources_extension}")
    endif()
    set(AQR_PACKAGE_WITH_SERVO ON)
else()
    set(AQR_PACKAGE_WITH_SERVO OFF)
endif()

install(TARGETS ${aqr_module_targets}
    EXPORT AquariTKTargets
    FILE_SET CXX_MODULES DESTINATION "${AQR_INSTALL_MODULEDIR}")

install(FILES "${PROJECT_SOURCE_DIR}/src/platform/unix/wayland/forward.h"
    DESTINATION "${AQR_INSTALL_MODULEDIR}/platform/unix/wayland")
install(FILES "${PROJECT_SOURCE_DIR}/src/platform/unix/x11/forward.h"
    DESTINATION "${AQR_INSTALL_MODULEDIR}/platform/unix/x11")

get_target_property(catalog_compiler_type aqr_catalog_compiler TYPE)
if(catalog_compiler_type STREQUAL "EXECUTABLE")
    install(TARGETS aqr_catalog_compiler EXPORT AquariTKTargets)
endif()

install(EXPORT AquariTKTargets
    NAMESPACE aqr::
    DESTINATION "${AQR_INSTALL_CMAKEDIR}"
    CXX_MODULES_DIRECTORY cxx-modules)

cmake_path(GET AQR_PLATFORM_DEPENDENCIES FILENAME AQR_PLATFORM_DEPENDENCIES_NAME)
configure_package_config_file(
    "${CMAKE_CURRENT_LIST_DIR}/AquariTKConfig.cmake.in"
    "${PROJECT_BINARY_DIR}/AquariTKConfig.cmake"
    INSTALL_DESTINATION "${AQR_INSTALL_CMAKEDIR}")

write_basic_package_version_file(
    "${PROJECT_BINARY_DIR}/AquariTKConfigVersion.cmake"
    COMPATIBILITY SameMinorVersion)

install(FILES
    "${PROJECT_BINARY_DIR}/AquariTKConfig.cmake"
    "${PROJECT_BINARY_DIR}/AquariTKConfigVersion.cmake"
    "${CMAKE_CURRENT_LIST_DIR}/AquariTKFindDependencies.cmake"
    "${CMAKE_CURRENT_LIST_DIR}/AquariTKAddTranslations.cmake"
    "${AQR_PLATFORM_DEPENDENCIES}"
    DESTINATION "${AQR_INSTALL_CMAKEDIR}")
