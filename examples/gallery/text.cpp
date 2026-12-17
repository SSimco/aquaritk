import aqr;
import std;

#include "pages.hpp"

using namespace aqr;

namespace {

image sample_pixels() {
    return image::from_rgba(2, 2, {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 0, 255});
}

element labels_section() {
    const signal width = 240;
    const signal justified = false;
    const std::string story =
        "Labels keep their text on one line unless it has line breaks. With wrap(), a label's lines wrap to fit the width it's given, and its height follows. "
        "Words longer than the width, such as Donaudampfschifffahrtsgesellschaft, split between characters.";
    return column(
        label("First line\nSecond line\n\nAfter an empty line"),
        group_box("Hover or use Tab to scroll", label("This label scrolls to show the full text when it does not fit.").overflow(text_overflow::ellipsis).marquee()).width(240),
        row(label("Width"), slider(width, 80, 480), checkbox(justified).text("Justify")).spacing(8),
        group_box(std::string(), label(story).wrap().alignment([justified] { return justified() ? text_alignment::justify : text_alignment::start; }))
            .width([width] { return static_cast<float>(width()); }),
        group_box(
            "Right to left, cut at the end",
            label("שלום עולם, זוהי שורה ארוכה שאינה נכנסת ברוחב")
                .overflow(text_overflow::ellipsis)
        )
            .width([width] { return static_cast<float>(width()); })
    )
        .spacing(12);
}

element fonts_section() {
    const signal weight = 400;
    const signal italic = false;
    const auto weighted = [](std::string name, font_weight value) {
        return label(std::move(name)).style([value] { return label_style{.text = {.size = 18, .weight = value}}; });
    };
    return column(
        flow(
            weighted("Thin", font_weight::thin),
            weighted("Light", font_weight::light),
            weighted("Normal", font_weight::normal),
            weighted("Medium", font_weight::medium),
            weighted("Semi-bold", font_weight::semi_bold),
            weighted("Bold", font_weight::bold),
            weighted("Black", font_weight::black)
        )
            .spacing(12),
        row(label("Weight"), slider(weight, 100, 900).steps(80), checkbox(italic).text("Italic")).spacing(8),
        label([weight] { return std::format("The quick brown fox, at weight {}", weight()); }).style([=] {
            return label_style{.text = {.size = 24, .weight = font_weight{weight()}, .italic = italic()}};
        })
    )
        .spacing(8);
}

element spans_section() {
    const auto star = svg_document::parse(R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><path d="M12 2l3 7h7l-5.5 4.5 2 7.5-6.5-4.5-6.5 4.5 2-7.5L2 9h7z"/></svg>)");
    return label(
        text("Spans").scale(1.5f).bold(),
        " can be ",
        text("bold").bold(),
        ", ",
        text("italic").italic(),
        ", ",
        text("smaller").scale(0.8f),
        ", ",
        text("colored").fill({0.8f, 0.2f, 0.2f, 1}),
        ", ",
        text("highlighted").background({1, 0.9f, 0.4f, 1}),
        ", ",
        text("underlined").underline(),
        " or ",
        text("struck through").strikethrough(),
        ", and ",
        link("links", "https://example.com").italic(),
        " take them too. ",
        star ? inline_icon(*star).fill({0.9f, 0.6f, 0, 1}) : text("*"),
        " Icons and ",
        inline_picture(sample_pixels(), {32, 32}).alignment(inline_alignment::baseline),
        " pictures sit in the text."
    )
        .wrap();
}

element markup_section() {
    const signal clicks = 0;
    const signal source = std::string(
        "**Markup** turns *plain strings* into rich text, for text that translators write.\n"
        "It has __underline__, ~~strikethrough~~, `code`, and ***both*** at once.\n"
        "Links open a [web page](https://example.com) or call an [action](#count).\n"
        "Images use names: ![Color sample](sample) and ![Status icon](status). An absent one shows its description: ![Image is absent](missing).\n"
        "Markers that don't pair up, like 2 * 3 or snake_case, stay as they are, and \\*escapes\\* work too."
    );
    const markup_actions actions{{"count", [clicks] { clicks.set(clicks() + 1); }}};
    const markup_images images{
        {"sample", inline_picture(sample_pixels(), {32, 32})},
        {"status", inline_icon(sample_pixels()).fill([] { return current_theme().colors.accent; })},
    };
    return column(
        text_area(source).wrap().style(text_area_style{.min_rows = 4, .max_rows = 8}),
        label([=] { return markup(source(), actions, images); }).wrap().selectable(),
        label([clicks] { return markup(std::format("The action ran **{}** times.", clicks())); })
    )
        .spacing(8);
}

element rich_text_editor_section() {
    const signal note = styled_text{
        .text = "Select text and press Ctrl+B, Ctrl+I or Ctrl+U, or use the buttons.",
        .ranges = {{.start = 0, .end = 6, .style = {.weight = font_weight::bold}}},
    };
    const rich_text_controller format;
    const auto toggle = [format](std::string name, bool (rich_text_controller::*read)() const, void (rich_text_controller::*flip)() const) {
        return toggle_switch(binding<bool>([=] { return (format.*read)(); }, [=](bool) { (format.*flip)(); })).text(std::move(name));
    };
    return column(
        row(
            toggle("Bold", &rich_text_controller::bold, &rich_text_controller::toggle_bold),
            toggle("Italic", &rich_text_controller::italic, &rich_text_controller::toggle_italic),
            toggle("Underline", &rich_text_controller::underline, &rich_text_controller::toggle_underline),
            toggle("Strikethrough", &rich_text_controller::strikethrough, &rich_text_controller::toggle_strikethrough)
        )
            .spacing(12),
        row(
            button("Larger").on_click([format] { format.set_scale(1.5f); }),
            button("Red").on_click([format] { format.set_fill(color{0.8f, 0.1f, 0.1f, 1}); }),
            button("Highlight").on_click([format] { format.set_background(color{1, 0.9f, 0.4f, 1}); }),
            button("Clear").on_click([format] { format.clear_formatting(); })
        )
            .spacing(8),
        rich_text_area(note).controller(format),
        label("Shown in a label:"),
        label([note] { return note().to_rich_text(); }).wrap()
    )
        .spacing(12);
}

}

element text_page() {
    return gallery_page({
        gallery_section("Labels and wrapping", labels_section()),
        gallery_section("Font weights", fonts_section()),
        gallery_section("Rich text spans", spans_section()),
        gallery_section("Markup", markup_section()),
        gallery_section("Rich text editor", rich_text_editor_section()),
    });
}
