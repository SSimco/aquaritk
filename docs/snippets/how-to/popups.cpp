import aqr;
import std;

int main(int, char**) {
    // --8<-- [start:tooltips]
    const auto save =
        aqr::button("Save")
            .tooltip("Save the document (Ctrl+S)");

    const auto details =
        aqr::column(
            aqr::label("Last synced 2 minutes ago"),
            aqr::label("3 changes waiting")
        )
            .spacing(4)
            .padding(aqr::insets::uniform(8));

    const auto status =
        aqr::label("Synced")
            .tooltip(details);
    // --8<-- [end:tooltips]

    // --8<-- [start:popup]
    const aqr::signal filters_open = false;
    const aqr::signal show_done = true;
    const aqr::signal show_archived = false;

    const auto close = [filters_open] {
        filters_open.set(false);
    };

    const auto panel =
        aqr::column(
            aqr::checkbox(show_done).text("Show done"),
            aqr::checkbox(show_archived).text("Show archived"),
            aqr::button("Done").on_click(close)
        )
            .spacing(8)
            .padding(aqr::insets::uniform(12));

    const auto toggle = [filters_open] {
        filters_open.set(!filters_open());
    };

    const auto tooltip_enabled = [filters_open] {
        return !filters_open();
    };

    const auto filters =
        aqr::button("Filters")
            .on_click(toggle)
            .tooltip("Choose which tasks to show", tooltip_enabled)
            .popup(filters_open, panel, aqr::popup_side::end);
    // --8<-- [end:popup]

    // --8<-- [start:options]
    const aqr::signal query = std::string();
    const aqr::signal suggestions_open = false;

    const auto suggestion = [query] {
        return "Search for \"" + query() + "\"";
    };

    const auto suggestions =
        aqr::column(
            aqr::label(suggestion),
            aqr::label("Search in all folders")
        )
            .spacing(6)
            .padding(aqr::insets::uniform(10));

    const auto typed = [suggestions_open](const std::string& text) {
        suggestions_open.set(!text.empty());
    };

    const auto search =
        aqr::text_input(query)
            .placeholder("Search")
            .on_change(typed)
            .popup(aqr::popup_options{
                .open = suggestions_open,
                .content = suggestions,
                .click = aqr::outside_click::passes,
                .takes_keys = false,
            });
    // --8<-- [end:options]

    const auto toolbar =
        aqr::row(
            save,
            filters,
            search
        )
            .spacing(8);

    const auto content =
        aqr::column(
            toolbar,
            status
        )
            .spacing(16)
            .padding(aqr::insets::uniform(16));

    const auto shown =
        aqr::window(content)
            .title("Tooltips and popups")
            .size(aqr::size{560, 320});
    return aqr::run(shown);
}
