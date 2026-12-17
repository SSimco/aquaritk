add_subdirectory(core)
add_subdirectory(i18n)
add_subdirectory(a11y)
add_subdirectory(platform)
add_subdirectory(text)
add_subdirectory(image)
add_subdirectory(gfx)
add_subdirectory(gui)
add_subdirectory(layout)
add_subdirectory(widgets)
add_subdirectory(controls)
add_subdirectory(inspect)
if(AQR_WITH_SERVO)
    add_subdirectory(web/servo)
endif()

aqr_add_module(aqr
    INTERFACES aqr.cppm
    PUBLIC aqr::core aqr::i18n aqr::platform aqr::gfx aqr::text aqr::image aqr::a11y aqr::layout aqr::gui aqr::widgets aqr::controls)
