import aqr;
import std;

int main(int, char**) {
    // --8<-- [start:state]
    const aqr::signal fullscreen = false;
    const aqr::signal actions = aqr::window_actions{};
    // --8<-- [end:state]

    // --8<-- [start:bar]
    const auto app_menu = aqr::menu_button(
        "Menu",
        aqr::menu_item("About"),
        aqr::menu_item("Quit").on_click(aqr::quit)
    );

    const auto fullscreen_button =
        aqr::button("Fullscreen")
            .visible([actions] { return actions().fullscreen; })
            .on_click([fullscreen] { fullscreen.set(!fullscreen()); });

    const auto bar =
        aqr::title_bar("Editor")
            .start(app_menu)
            .end(fullscreen_button);
    // --8<-- [end:bar]

    const auto content = aqr::label("Drag the title bar to move the window.");

    // --8<-- [start:window]
    const auto shown =
        aqr::window(content)
            .title("Editor")
            .decorations(false)
            .title_bar(bar)
            .fullscreen(fullscreen)
            .actions(actions)
            .padding(aqr::insets::uniform(16))
            .size(aqr::size{480, 300});
    // --8<-- [end:window]
    return aqr::run(shown);
}
