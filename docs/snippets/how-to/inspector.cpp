import aqr;
import aqr.inspect;
import std;

// --8<-- [start:category]
constexpr aqr::log_category app_log{"myapp"};
constexpr aqr::log_category sync_log{"myapp.sync"};
// --8<-- [end:category]

int main(int, char**) {
    // --8<-- [start:enable]
    aqr::enable_inspector();
    // --8<-- [end:enable]

    // --8<-- [start:filter]
    if (const auto set = aqr::set_log_filter("myapp=info,myapp.sync=debug"); !set) {
        std::println(std::cerr, "Bad log filter: {}", set.error());
    }
    // --8<-- [end:filter]

    // --8<-- [start:log]
    const aqr::signal count = 0;

    const auto add = aqr::button("Add").on_click([count] {
        count.set(count() + 1);
        aqr::log_debug(sync_log, "Count is now {}", count());
    });

    aqr::log_info(app_log, "Starting with {} items", count());
    // --8<-- [end:log]

    const auto content =
        aqr::column(
            aqr::label("Press Ctrl+Shift+I to open the inspector."),
            add,
            aqr::label([count] { return std::format("Count: {}", count()); })
        )
            .spacing(12)
            .padding(aqr::insets::uniform(16));

    const auto shown =
        aqr::window(content)
            .title("Inspect me")
            .size(aqr::size{360, 200});
    return aqr::run(shown);
}
