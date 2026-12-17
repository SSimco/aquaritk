import aqr;
import std;

int main(int, char**) {
    aqr::signal log = std::string("Nothing yet");
    aqr::signal wrap = true;
    aqr::signal zoom = 100;
    aqr::signal text = std::string("Ctrl+Z here undoes typing, not the menu's Undo");

    const auto command = [=](const std::string& name, aqr::shortcut keys) {
        return aqr::menu_item(name).shortcut(keys).on_click([=] { log.set(name); });
    };
    const auto ctrl = [](aqr::key value, bool shift = false) {
        return aqr::shortcut{.key = value, .modifiers = {.shift = shift, .control = true}};
    };

    const auto bar = aqr::menu_bar(
        aqr::menu_bar_item(
            "File",
            command("New", ctrl(aqr::key::n)),
            command("Open", ctrl(aqr::key::o)),
            aqr::submenu(
                "Open recent",
                command("notes.txt", ctrl(aqr::key::digit_1)),
                command("todo.txt", ctrl(aqr::key::digit_2))
            ),
            aqr::menu_separator(),
            command("Quit", ctrl(aqr::key::q))
        ),
        aqr::menu_bar_item(
            "Edit",
            command("Undo", ctrl(aqr::key::z)),
            command("Redo", ctrl(aqr::key::z, true)),
            aqr::menu_separator(),
            command("Find", ctrl(aqr::key::f))
        ),
        aqr::menu_bar_item(
            "View",
            aqr::menu_check("Wrap lines", wrap).shortcut(ctrl(aqr::key::w)),
            // Shift+= types plus on a US layout, which reports plus without Shift.
            command("Zoom in", ctrl(aqr::key::plus)),
            command("Zoom out", ctrl(aqr::key::minus)),
            aqr::menu_separator(),
            aqr::menu_radio("75%", zoom, 75),
            aqr::menu_radio("100%", zoom, 100).shortcut(ctrl(aqr::key::digit_0)),
            aqr::menu_radio("150%", zoom, 150),
            aqr::menu_separator(),
            command("Reload", {.key = aqr::key::f5})
        )
    );

    const auto content =
        aqr::column()
            .spacing(8)
            .children({
                aqr::text_input(text),
                aqr::label([=] { return std::format("Last command: {}, wrap {}, zoom {}%", log(), wrap() ? "on" : "off", zoom()); }),
                aqr::label("F10 opens the first menu, and Left and Right move between them."),
            });
    return aqr::run(aqr::window(content).menu_bar(bar).title("Menu bar").size(aqr::size{520, 300}));
}
