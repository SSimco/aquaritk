import aqr;
import std;

aqr::element folder_list() {
    return aqr::column(
               aqr::label("Inbox"),
               aqr::label("Sent"),
               aqr::label("Archive")
    )
        .spacing(4);
}

aqr::element message_list() {
    return aqr::column(
               aqr::label("Lunch on Friday?"),
               aqr::label("Build failed on main"),
               aqr::label("Your order has shipped")
    )
        .spacing(4)
        .padding(aqr::insets::uniform(12));
}

aqr::element preview() {
    return aqr::label("Select a message to read it.")
        .wrap()
        .padding(aqr::insets::uniform(12));
}

int main(int, char**) {
    // --8<-- [start:group]
    const aqr::signal flagged_only = false;

    const auto filters =
        aqr::column(
            aqr::checkbox(flagged_only).text("Flagged only")
        );

    const auto sidebar =
        aqr::column(
            aqr::group_box("Folders", folder_list()),
            aqr::separator(),
            aqr::group_box("Filters", filters)
        )
            .spacing(12)
            .padding(aqr::insets::uniform(12))
            .min_width(160);
    // --8<-- [end:group]

    // --8<-- [start:split]
    const aqr::signal preview_height = 160.0f;

    const auto reading =
        aqr::split_column(message_list(), preview())
            .fixed_pane(aqr::split_pane::end)
            .position(preview_height);
    // --8<-- [end:split]

    // --8<-- [start:collapse]
    const aqr::signal sidebar_width = 220.0f;
    const aqr::signal<std::optional<aqr::split_pane>> hidden{std::nullopt};

    const auto mail =
        aqr::split_row(sidebar, reading)
            .position(sidebar_width)
            .collapsible(aqr::split_pane::start)
            .collapsed(hidden);

    const auto toggle = [hidden] {
        if (hidden()) {
            hidden.set(std::nullopt);
        } else {
            hidden.set(aqr::split_pane::start);
        }
    };

    const auto toggle_text = [hidden] {
        return hidden() ? std::string("Show folders") : std::string("Hide folders");
    };

    const auto toggle_button =
        aqr::button(toggle_text)
            .on_click(toggle);
    // --8<-- [end:collapse]

    const auto toolbar =
        aqr::row(
            toggle_button
        )
            .padding(aqr::insets::uniform(8));

    const auto content =
        aqr::column(
            toolbar,
            aqr::separator(),
            aqr::layout_item(mail).stretch(1)
        );

    const auto shown =
        aqr::window(content)
            .title("Panes")
            .size(aqr::size{720, 480});
    return aqr::run(shown);
}
