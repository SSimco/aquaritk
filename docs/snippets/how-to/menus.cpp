import aqr;
import std;

int main(int, char**) {
    const aqr::signal log = std::string("Nothing yet");
    const aqr::signal show_tools = false;
    const aqr::signal draft = std::string("Ctrl+Z here undoes typing, not the menu's Undo");

    // --8<-- [start:bar]
    const aqr::signal wrap = true;
    const aqr::signal zoom = 100;

    const aqr::shortcut ctrl_n{.key = aqr::key::n, .modifiers = {.control = true}};
    const aqr::shortcut ctrl_q{.key = aqr::key::q, .modifiers = {.control = true}};
    const aqr::shortcut ctrl_z{.key = aqr::key::z, .modifiers = {.control = true}};
    const aqr::shortcut ctrl_shift_z{.key = aqr::key::z, .modifiers = {.shift = true, .control = true}};
    const aqr::shortcut ctrl_plus{.key = aqr::key::plus, .modifiers = {.control = true}};

    const auto recent =
        aqr::submenu(
            "Open recent",
            aqr::menu_item("notes.txt").on_click([log] { log.set("Open notes.txt"); }),
            aqr::menu_item("todo.txt").on_click([log] { log.set("Open todo.txt"); })
        );

    const auto file =
        aqr::menu_bar_item(
            "File",
            aqr::menu_item("New").shortcut(ctrl_n).on_click([log] { log.set("New"); }),
            recent,
            aqr::menu_separator(),
            aqr::menu_item("Quit").shortcut(ctrl_q).on_click(aqr::quit)
        );

    const auto edit =
        aqr::menu_bar_item(
            "Edit",
            aqr::menu_item("Undo").shortcut(ctrl_z).on_click([log] { log.set("Undo"); }),
            aqr::menu_item("Redo").shortcut(ctrl_shift_z).on_click([log] { log.set("Redo"); })
        );

    const auto view =
        aqr::menu_bar_item(
            "View",
            aqr::menu_check("Wrap lines", wrap),
            aqr::menu_item("Zoom in").shortcut(ctrl_plus).on_click([zoom] { zoom += 25; }),
            aqr::menu_separator(),
            aqr::menu_radio("75%", zoom, 75),
            aqr::menu_radio("100%", zoom, 100),
            aqr::menu_radio("150%", zoom, 150)
        );

    const auto bar = aqr::menu_bar(file, edit, view);
    // --8<-- [end:bar]

    // --8<-- [start:shortcut]
    const aqr::shortcut ctrl_r{.key = aqr::key::r, .modifiers = {.control = true}};

    const auto note =
        aqr::label([log] { return "Last action: " + log(); })
            .on_shortcut(ctrl_r, [log] { log.set("Reset"); });
    // --8<-- [end:shortcut]

    // --8<-- [start:app-shortcut]
    const auto toggle_tools = [show_tools] { show_tools.set(!aqr::untracked(show_tools)); };

    const auto hint =
        aqr::label("F2 opens the tools window")
            .on_shortcut({.key = aqr::key::f2}, toggle_tools, aqr::shortcut_scope::application);
    // --8<-- [end:app-shortcut]

    // --8<-- [start:context-menu]
    const auto actions =
        aqr::menu(
            aqr::menu_item("Copy").on_click([log] { log.set("Copy"); }),
            aqr::menu_item("Delete").on_click([log] { log.set("Delete"); })
        );

    const auto card =
        aqr::label("Right-click me")
            .padding(aqr::insets::uniform(12))
            .context_menu(actions);
    // --8<-- [end:context-menu]

    // --8<-- [start:menu-button]
    const aqr::signal order = std::string("Name");

    const auto sort =
        aqr::menu_button(
            "Sort",
            aqr::menu_radio("By name", order, std::string("Name")),
            aqr::menu_radio("By date", order, std::string("Date"))
        );
    // --8<-- [end:menu-button]

    const auto tools = aqr::window_when(show_tools, [] {
        return aqr::window(aqr::label("Tools"))
            .title("Tools")
            .size(aqr::size{200, 80});
    });

    const auto content =
        aqr::column(
            aqr::text_input(draft),
            note,
            hint,
            card,
            sort,
            tools
        )
            .spacing(8)
            .padding(aqr::insets::uniform(16));

    // --8<-- [start:attach]
    const auto shown =
        aqr::window(content)
            .menu_bar(bar)
            .title("Menus")
            .size(aqr::size{420, 320});
    return aqr::run(shown);
    // --8<-- [end:attach]
}
