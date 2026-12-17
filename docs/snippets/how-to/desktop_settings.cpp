import aqr;
import std;

int main(int, char**) {
    // --8<-- [start:read]
    const auto& desktop = aqr::system_preferences();

    const auto summary = aqr::label([&desktop] {
        const auto scheme = desktop.dark() ? "dark" : "light or no preference";
        return std::format(
            "Scheme: {}\nHigh contrast: {}\nReduced motion: {}\nText scale: {}",
            scheme,
            desktop.high_contrast(),
            desktop.reduced_motion(),
            desktop.text_scale()
        );
    });
    // --8<-- [end:read]

    // --8<-- [start:react]
    const auto frame = [&desktop] {
        return aqr::decoration_style{
            .corner_radius = 6,
            .border_width = desktop.high_contrast() ? 2.0f : 1.0f,
        };
    };

    const auto padded = summary.padding(aqr::insets::uniform(12));

    const auto card =
        aqr::decorated(padded)
            .style(frame);
    // --8<-- [end:react]

    // --8<-- [start:theme]
    const auto brand_theme = [&desktop] {
        aqr::theme base = desktop.dark() ? aqr::dark_theme() : aqr::light_theme();
        base.corner_radius = 10;
        return aqr::with_system_preferences(base);
    };
    // --8<-- [end:theme]

    const auto content =
        aqr::column(card)
            .padding(aqr::insets::uniform(16));

    const auto shown =
        aqr::window(content)
            .title("Desktop settings")
            .theme(brand_theme)
            .size(aqr::size{360, 220});
    return aqr::run(shown);
}
