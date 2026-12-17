import aqr;
import std;

aqr::svg_document tray_logo() {
    const auto parsed = aqr::svg_document::parse(R"(
        <svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24">
          <circle cx="12" cy="12" r="10" fill="#2a7de1"/>
        </svg>
    )");
    return parsed.value_or(aqr::svg_document{});
}

int main(int, char**) {
    const aqr::signal shown = true;
    const aqr::signal in_tray = false;

    // --8<-- [start:tray]
    const auto toggle = [shown] {
        shown.set(!shown());
    };

    const auto tray_menu = aqr::menu(
        aqr::menu_item("Show or hide").on_click(toggle),
        aqr::menu_separator(),
        aqr::menu_item("Quit").on_click(aqr::quit)
    );

    const auto tray =
        aqr::tray_icon(tray_logo())
            .title("Sync")
            .tooltip("Everything is up to date")
            .available(in_tray)
            .on_activate(toggle)
            .menu(tray_menu);
    // --8<-- [end:tray]

    // --8<-- [start:window]
    const auto quit_without_tray = [in_tray] {
        if (!in_tray()) {
            aqr::quit();
        }
    };

    const auto window = aqr::window_when(shown, [quit_without_tray] {
        return aqr::window(aqr::label("Close this window. The app keeps running in the tray."))
            .title("Sync")
            .padding(aqr::insets::uniform(16))
            .on_closed(quit_without_tray);
    });
    // --8<-- [end:window]

    // --8<-- [start:run]
    return aqr::run(tray, window);
    // --8<-- [end:run]
}
