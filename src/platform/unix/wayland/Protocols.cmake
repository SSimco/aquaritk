set(protocol_sources)
set(protocol_files)
foreach(protocol IN ITEMS
        stable/viewporter/viewporter.xml
        stable/xdg-shell/xdg-shell.xml
        staging/cursor-shape/cursor-shape-v1.xml
        staging/fractional-scale/fractional-scale-v1.xml
        staging/xdg-activation/xdg-activation-v1.xml
        staging/xdg-dialog/xdg-dialog-v1.xml
        staging/xdg-session-management/xdg-session-management-v1.xml
        staging/xdg-toplevel-drag/xdg-toplevel-drag-v1.xml
        staging/xdg-toplevel-icon/xdg-toplevel-icon-v1.xml
        staging/xdg-toplevel-tag/xdg-toplevel-tag-v1.xml
        unstable/tablet/tablet-unstable-v2.xml
        unstable/xdg-decoration/xdg-decoration-unstable-v1.xml
        unstable/xdg-foreign/xdg-foreign-unstable-v2.xml
        unstable/pointer-gestures/pointer-gestures-unstable-v1.xml
        unstable/primary-selection/primary-selection-unstable-v1.xml
        unstable/text-input/text-input-unstable-v3.xml
        unstable/xdg-output/xdg-output-unstable-v1.xml)
    list(APPEND protocol_files "${AQR_WAYLAND_PROTOCOLS_DIR}/${protocol}")
endforeach()
list(APPEND protocol_files "${CMAKE_CURRENT_LIST_DIR}/protocols/wlr-layer-shell-unstable-v1.xml")

foreach(protocol_xml IN LISTS protocol_files)
    cmake_path(GET protocol_xml STEM protocol_name)
    set(protocol_header "${CMAKE_CURRENT_BINARY_DIR}/${protocol_name}-client-protocol.h")
    set(protocol_code "${CMAKE_CURRENT_BINARY_DIR}/${protocol_name}-protocol.c")
    add_custom_command(
        OUTPUT "${protocol_header}" "${protocol_code}"
        COMMAND "${AQR_WAYLAND_SCANNER}" client-header "${protocol_xml}" "${protocol_header}"
        COMMAND "${AQR_WAYLAND_SCANNER}" private-code "${protocol_xml}" "${protocol_code}"
        DEPENDS "${protocol_xml}"
        VERBATIM)
    list(APPEND protocol_sources "${protocol_header}" "${protocol_code}")
endforeach()
target_sources(aqr_platform PRIVATE ${protocol_sources})
