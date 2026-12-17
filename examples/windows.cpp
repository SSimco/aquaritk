import aqr;
import std;

struct settings {
    aqr::signal<bool> notify = true;
    aqr::signal<bool> dark = false;
};

// --8<-- [start:settings]
aqr::element settings_page(aqr::signal<bool> show, settings shared) {
    return aqr::window_when(show, [=] {
        return aqr::window(
            aqr::column()
                .spacing(8)
                .children(
                    aqr::checkbox(shared.notify).text("Notifications"),
                    aqr::checkbox(shared.dark).text("Dark theme"),
                    aqr::button("Done").on_click([=] { show.set(false); })
                )
        )
            .title([=] { return std::format("Settings ({})", shared.dark() ? "dark" : "light"); })
            .size(aqr::size{500, 500})
            .app_id("org.aqr.windows")
            .session_name("settings")
            .tag("settings");
    });
}
// --8<-- [end:settings]

int main(int, char**) {
    aqr::signal show_settings = false;
    const settings shared;
    const auto content =
        aqr::column()
            .spacing(8)
            .children({
                aqr::label([=] { return std::format("Notifications are {}", shared.notify() ? "on" : "off"); }),
                aqr::checkbox(show_settings).text("Show settings"),
                // --8<-- [start:open]
                settings_page(show_settings, shared),
                // --8<-- [end:open]
            });
    return aqr::run(
        aqr::window(content)
            .title("Windows")
            .size(aqr::size{320, 160})
            .app_id("org.aqr.windows")
            .session_name("main")
            .tag("main window")
            .theme([=] { return shared.dark() ? aqr::dark_theme() : aqr::light_theme(); })
    );
}
