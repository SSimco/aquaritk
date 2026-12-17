import aqr;
import std;

int main(int, char**) {
    // --8<-- [start:label]
    const auto heading =
        aqr::label("Release notes")
            .style(aqr::label_style{.text = {.size = 20, .weight = aqr::font_weight::bold}});

    const auto summary =
        aqr::label("This version opens files faster, remembers the window size, and fixes a crash on exit.")
            .wrap()
            .max_lines(2)
            .overflow(aqr::text_overflow::ellipsis)
            .selectable();
    // --8<-- [end:label]

    // --8<-- [start:spans]
    const auto spans =
        aqr::label(
            aqr::text("Saved").bold(),
            " to ",
            aqr::text("notes.txt").family("monospace"),
            ". ",
            aqr::text("2 warnings").fill(aqr::rgb(0xc04000)),
            ", see the ",
            aqr::link("manual", "https://example.com/manual"),
            "."
        )
            .wrap();
    // --8<-- [end:spans]

    // --8<-- [start:markup]
    const aqr::signal clicks = 0;

    const aqr::markup_actions actions{
        {"count", [clicks] { clicks.set(clicks() + 1); }},
    };

    const auto formatted =
        aqr::label([clicks, actions] {
            const auto source = std::format(
                "**Bold**, *italic*, `code` and a [link](#count) clicked {} times.",
                clicks()
            );
            return aqr::markup(source, actions);
        })
            .wrap();
    // --8<-- [end:markup]

    // --8<-- [start:text_area]
    const aqr::signal notes = std::string();

    const auto editor =
        aqr::text_area(notes)
            .placeholder("Write your notes")
            .style(aqr::text_area_style{.min_rows = 3, .max_rows = 6});

    const auto count = aqr::label([notes] {
        return std::format("{} characters", notes().size());
    });
    // --8<-- [end:text_area]

    // --8<-- [start:rich_text_area]
    const aqr::signal letter = aqr::styled_text{.text = "Dear reader,"};
    const aqr::rich_text_controller format;

    const aqr::binding<bool> bold_on(
        [format] { return format.bold(); },
        [format](bool) { format.toggle_bold(); }
    );

    const auto bold = aqr::toggle_switch(bold_on).text("Bold");

    const auto clear = aqr::button("Clear formatting").on_click([format] {
        format.clear_formatting();
    });

    const auto rich_editor =
        aqr::rich_text_area(letter)
            .controller(format);

    const auto preview = aqr::label([letter] {
        return letter().to_rich_text();
    });
    // --8<-- [end:rich_text_area]

    const auto toolbar =
        aqr::row(
            bold,
            clear
        )
            .spacing(12);

    const auto content =
        aqr::column(
            heading,
            summary,
            spans,
            formatted,
            editor,
            count,
            toolbar,
            rich_editor,
            preview
        )
            .spacing(12)
            .padding(aqr::insets::uniform(16));

    const auto shown =
        aqr::window(content)
            .title("Text")
            .size(aqr::size{480, 640});
    return aqr::run(shown);
}
