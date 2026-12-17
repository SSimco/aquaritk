if(WIN32)
    set(font_selection_source directwrite/selection.cpp)
    set(font_selection_library dwrite)
elseif(UNIX)
    set(font_selection_source fontconfig/selection.cpp)
    set(font_selection_library PkgConfig::Fontconfig)
endif()

aqr_add_module(text
    INTERFACES
        text.cppm
        font.cppm
        bidi.cppm
        shaper.cppm
        paragraph.cppm
        segment.cppm
    PRIVATE_INTERFACES
        font_selection.cppm
    SOURCES
        bidi.cpp
        font.cpp
        ${font_selection_source}
        segment.cpp
        sentence_break.cpp
    PUBLIC
        aqr::core
    PRIVATE
        aqr_deps::harfbuzz
        aqr_deps::freetype
        ${font_selection_library}
        aqr_deps::unibreak
        "$<BUILD_INTERFACE:SheenBidi::SheenBidi>"
)
