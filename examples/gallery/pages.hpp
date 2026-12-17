#pragma once

aqr::element state_page();
aqr::element layout_page();
aqr::element collections_page();
aqr::element controls_page();
aqr::element text_page();
aqr::element graphics_page();
enum class theme_preset {
    standard,
    ocean,
    forest,
    ember,
    paper,
    high_contrast,
};

aqr::theme preset_theme(theme_preset preset, bool dark);
aqr::element theming_page(aqr::signal<theme_preset> preset, aqr::signal<bool> dark);
aqr::element input_page();

inline aqr::element gallery_section(std::string title, aqr::element content) {
    return aqr::group_box(std::move(title), std::move(content));
}

inline aqr::element gallery_page(std::vector<aqr::element> sections) {
    return aqr::scroll_view(aqr::column(std::move(sections)).spacing(16).padding(aqr::insets::uniform(16))).direction(aqr::scroll_direction::vertical);
}

inline aqr::element gallery_surface(aqr::element content) {
    return aqr::decorated(std::move(content)).padding(aqr::insets::uniform(12)).style([] {
        return aqr::decoration_style{.corner_radius = 8, .background = aqr::current_theme().colors.background};
    });
}
