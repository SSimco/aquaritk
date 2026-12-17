import aqr;
import std;

aqr::svg_document tray_logo() {
    constexpr std::string_view text =
        R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><circle cx="12" cy="12" r="10" fill="#2a7de1"/><path d="M7 12l3 3 7-7" fill="none" stroke="#fff" stroke-width="2.5" stroke-linecap="round" stroke-linejoin="round"/></svg>)";
    return aqr::svg_document::parse(text).value_or(aqr::svg_document{});
}

int main(int, char**) {
    const aqr::signal shown = true;
    const aqr::signal paused = false;
    const aqr::signal in_tray = false;
    const aqr::signal interval = 5;

    const auto status = [=] { return std::format("{}, every {} minutes", paused() ? "Paused" : "Syncing", interval()); };

    const auto urgency = [paused] {
        return paused() ? aqr::tray_status::needs_attention : aqr::tray_status::active;
    };
    const auto toggle_text = [shown] {
        return std::string(shown() ? "Hide window" : "Show window");
    };

    const auto tray =
        aqr::tray_icon(tray_logo())
            .title("Tray example")
            .tooltip(status)
            .status(urgency)
            .available(in_tray)
            .on_activate([=] { shown.set(!aqr::untracked(shown)); })
            .menu(
                aqr::menu(
                    aqr::menu_item(toggle_text)
                        .on_click([=] { shown.set(!aqr::untracked(shown)); }),
                    aqr::menu_check("Pause syncing", paused),
                    aqr::submenu(
                        "Interval",
                        aqr::menu_radio("Every minute", interval, 1),
                        aqr::menu_radio("Every 5 minutes", interval, 5),
                        aqr::menu_radio("Every hour", interval, 60)
                    ),
                    aqr::menu_separator(),
                    aqr::menu_item("Quit")
                        .shortcut(aqr::shortcut{.key = aqr::key::q, .modifiers = {.control = true}})
                        .on_click(aqr::quit)
                )
            );

    const auto window = aqr::window_when(shown, [=] {
        return aqr::window(
            aqr::column(
                aqr::label(status),
                aqr::label([=] {
                    return std::string(in_tray() ? "The tray shows the icon." : "No tray shows the icon.");
                }),
                aqr::checkbox(paused).text("Pause syncing"),
                aqr::button("Quit")
                    .on_click(aqr::quit)
            )
                .spacing(8)
        )
            .title("Tray example")
            .size(aqr::size{360, 160})
            .on_closed([=] {
                if (!aqr::untracked(in_tray)) {
                    aqr::quit();
                }
            });
    });

    return aqr::run(tray, window);
}
