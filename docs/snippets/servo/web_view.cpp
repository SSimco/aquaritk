import aqr;
import aqr.web.servo;
import std;

int main(int, char**) {
    // --8<-- [start:engine]
    const auto engine = aqr::create_servo_engine();

    if (!engine) {
        std::println(std::cerr, "Can't start the web engine: {}", engine.error());
        return 1;
    }
    // --8<-- [end:engine]

    // --8<-- [start:view]
    const aqr::web_view_controller page;

    const auto view =
        aqr::web_view(*engine)
            .controller(page)
            .source("https://example.com");
    // --8<-- [end:view]

    // --8<-- [start:toolbar]
    const auto back =
        aqr::button("Back")
            .disabled([page] { return !page.can_go_back(); })
            .on_click([page] { page.back(); });

    const auto reload = aqr::button("Reload").on_click([page] {
        page.reload();
    });

    const auto title = aqr::label([page] {
        return page.loading() ? std::string("Loading…") : page.title();
    });
    // --8<-- [end:toolbar]

    // --8<-- [start:script]
    const aqr::signal heading = std::string();

    const auto read_heading = aqr::button("Read heading").on_click([page, heading] {
        page.evaluate("document.querySelector('h1')?.textContent", [heading](aqr::script_result result) {
            heading.set(result ? *result : "Error: " + result.error());
        });
    });
    // --8<-- [end:script]

    const auto toolbar =
        aqr::row(
            back,
            reload,
            read_heading,
            title
        )
            .spacing(8)
            .cross_alignment(aqr::cross_alignment::center);

    const auto content =
        aqr::column(
            toolbar,
            aqr::layout_item(view).stretch(1),
            aqr::label([heading] { return heading(); })
        )
            .spacing(8)
            .padding(aqr::insets::uniform(8));

    const auto shown =
        aqr::window(content)
            .title("Browser")
            .size(aqr::size{860, 600});
    return aqr::run(shown);
}
