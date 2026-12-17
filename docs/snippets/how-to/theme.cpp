import aqr;
import std;

// --8<-- [start:material]
aqr::theme material_theme(bool dark) {
    auto theme = dark ? aqr::dark_theme() : aqr::light_theme();
    theme.colors.accent = aqr::rgb(dark ? 0xd0bcff : 0x6750a4);
    theme.colors.background = aqr::rgb(dark ? 0x141218 : 0xfef7ff);
    theme.colors.surface = theme.colors.background;
    theme.colors.text = aqr::rgb(dark ? 0xe6e0e9 : 0x1d1b20);
    theme.corner_radius = 12;
    return theme;
}
// --8<-- [end:material]

int main(int, char**) {
    const aqr::signal dark = false;

    // --8<-- [start:style]
    const auto accent_text = [] {
        return aqr::label_style{.text = {.fill = aqr::current_theme().colors.accent}};
    };

    const auto note =
        aqr::label("Accent text")
            .style(accent_text);
    // --8<-- [end:style]

    // --8<-- [start:themed]
    const auto surface = [] {
        const auto colors = aqr::current_theme().colors;
        return aqr::decoration_style{.corner_radius = 12, .background = colors.surface};
    };

    const auto preview_content =
        aqr::column(
            aqr::label("Always dark"),
            aqr::button("Button")
        )
            .spacing(8)
            .padding(aqr::insets::uniform(12));

    const auto panel =
        aqr::decorated(preview_content)
            .style(surface);

    const auto preview = aqr::themed(material_theme(true), panel);
    // --8<-- [end:themed]

    const auto content =
        aqr::column(
            aqr::toggle_switch(dark).text("Dark mode"),
            note,
            preview
        )
            .spacing(12)
            .padding(aqr::insets::uniform(16));

    // --8<-- [start:window]
    const auto window_theme = [dark] {
        return material_theme(dark());
    };

    const auto shown =
        aqr::window(content)
            .title("Theme")
            .theme(window_theme);
    // --8<-- [end:window]
    return aqr::run(shown);
}
