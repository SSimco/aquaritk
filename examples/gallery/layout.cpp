import aqr;
import std;

#include "pages.hpp"

using namespace aqr;

namespace {

element form_section() {
    const signal name = std::string();
    const signal email = std::string();
    const list_model<std::string> people({"Ada <ada@example.com>"});
    const auto field = [](std::string text, signal<std::string> value, std::string placeholder) {
        return grid_row(
            cell(label(std::move(text))).vertical_alignment(cross_alignment::baseline),
            cell(text_input(value).placeholder(std::move(placeholder))).column_stretch(1).vertical_alignment(cross_alignment::baseline)
        );
    };
    return column(
        grid(
            field("Name", name, "Ada Lovelace"),
            field("Email", email, "ada@example.com"),
            cell(row(
                     button("Clear").on_click([=] {
                         name.set("");
                         email.set("");
                     }),
                     button("Add").on_click([=] {
                         if (name().empty()) {
                             return;
                         }

                         people.push_back(std::format("{} <{}>", name(), email()));
                         name.set("");
                         email.set("");
                     })
                 )
                     .spacing(8)
                     .alignment(main_alignment::end))
                .row(2)
                .column_span(2)
        )
            .column_spacing(12)
            .row_spacing(8),
        column(each(people, [](signal<std::string> person) { return label([person] { return person(); }); })).spacing(4)
    )
        .spacing(12);
}

element flow_section() {
    const list_model<std::string> tags({"Breakfast", "Quick meals", "Pasta", "Soups", "Salads", "Baking", "Vegetarian", "Desserts"});
    const signal draft = std::string();
    const signal alignment = main_alignment::start;
    const auto chip = [tags](signal<std::string> tag) {
        return button([tag] { return tag() + " ×"; }).tooltip("Remove this tag").on_click([tags, tag] {
            for (const auto& [index, entry] : std::views::enumerate(tags.items())) {
                if (entry.same_source(tag)) {
                    tags.erase(static_cast<std::size_t>(index));
                    return;
                }
            }
        });
    };
    return column(
        label("The tags wrap onto new lines as the window narrows. Add a tag, or click one to remove it.").wrap(),
        flow(
            text_input(draft).placeholder("New tag, then Enter").width(200).on_submit([=](const std::string& text) {
                if (!text.empty()) {
                    tags.push_back(text);
                    draft.set({});
                }
            }),
            select(
                alignment, std::vector{main_alignment::start, main_alignment::center, main_alignment::end, main_alignment::space_between},
                [](main_alignment value) {
                    switch (value) {
                    case main_alignment::center:
                        return std::string("Centered lines");
                    case main_alignment::end:
                        return std::string("Lines at the end");
                    case main_alignment::space_between:
                        return std::string("Spread lines");
                    default:
                        return std::string("Lines at the start");
                    }
                }
            )
        )
            .spacing(8),
        flow(each(tags, chip)).alignment(alignment).horizontal_spacing(6).vertical_spacing(6)
    )
        .spacing(12);
}

struct pin {
    std::string name;
    float x;
    float y;
};

element placement_section() {
    const std::array pins{pin{"Office", 18, 30}, pin{"Café", 46, 62}, pin{"Park", 72, 24}, pin{"Station", 84, 74}};
    const signal chosen = std::string();
    const animated<float> opened = 0.f;
    const auto map = draw(size{}, [](canvas& target, rect bounds, const theme& theme) {
        target.fill_rounded_rect(bounds, theme.corner_radius, theme.colors.control);

        for (float x = bounds.x + 40; x < bounds.x + bounds.width; x += 40) {
            target.draw_line({x, bounds.y}, {x, bounds.y + bounds.height}, 1, theme.colors.border);
        }

        for (float y = bounds.y + 40; y < bounds.y + bounds.height; y += 40) {
            target.draw_line({bounds.x, y}, {bounds.x + bounds.width, y}, 1, theme.colors.border);
        }
    });
    std::vector<at> layers{at(map).alignment(cross_alignment::stretch)};

    for (const auto& [name, x, y] : pins) {
        layers.emplace_back(at(button(name).on_click([chosen, name] { chosen.set(name); })).x(percent(x)).y(percent(y)));
    }

    layers.emplace_back(
        at(label([chosen] { return chosen().empty() ? std::string("4 places") : chosen(); }).padding(insets::uniform(8)))
            .x([](const placement& at) { return at.parent.width - 120; })
            .y(8)
    );
    const auto details =
        gallery_surface(group_box(
            "Details",
            column(
                label([chosen] { return std::format("{} is open today from 8 to 18.", chosen()); }).wrap(),
                button("Close").on_click([chosen] { chosen.set({}); })
            )
                .spacing(8)
        ));
    layers.emplace_back(
        at(details)
            .x([opened](const placement& at) { return at.parent.width - (220 * opened()); })
            .y(48)
            .width(212)
    );
    return column(
        label("The places sit at percentages of the map, so they keep their spots as it resizes. Choose one to slide in its details from the right edge.").wrap(),
        decorated(stack(std::move(layers)).height(240).with_effect([chosen, opened] { opened.animate_to(chosen().empty() ? 0.f : 1.f, spring{.response = std::chrono::milliseconds(300), .damping_ratio = 0.9f}); }))
            .style(decoration_style{.corner_radius = 8})
    )
        .spacing(8);
}

element splitter_section() {
    const signal<float> sidebar = 160;
    const signal<float> log_height = 60;
    const signal selected = std::string("Graphics");
    const signal<std::optional<split_pane>> folded{std::nullopt};
    std::vector<element> buttons;

    for (const std::string section : {"Graphics", "Audio", "Input", "Network"}) {
        buttons.emplace_back(button(section).on_click([selected, section] { selected.set(section); }));
    }

    const auto list = column(std::move(buttons)).spacing(4).alignment(main_alignment::start).min_width(100).padding(insets::uniform(8));
    const auto details = label([=] { return std::format("Settings for {}", selected()); }).wrap().min_width(120).padding(insets::uniform(8));
    const auto log = label([=] { return std::format("Sidebar {:.0f}{}, log {:.0f}", sidebar(), folded() ? " (collapsed)" : "", log_height()); })
                         .min_height(32)
                         .padding(insets::uniform(8));
    return split_column(split_row(list, details).position(sidebar).collapsible(split_pane::start).collapsed(folded), log)
        .position(log_height)
        .fixed_pane(split_pane::end)
        .height(240);
}

element adaptive_section() {
    constexpr int wide_card_width = 640;
    const signal notes = std::string();
    return column(
        label(std::format("Resize the window or drag the sidebar divider. The initials move beside the contact details when the card is at least {} logical pixels wide.", wide_card_width)).wrap(),
        adaptive([notes](read_only_signal<adaptive_range> range) {
            return column(
                label([range] { return range().index == 0 ? "Compact layout" : "Wide layout"; }).wrap(),
                flow(
                    label("AL").style(label_style{.text = {.size = 40, .weight = font_weight::bold}}),
                    column(label("Ada Lindqvist").style(label_style{.text = {.size = 20, .weight = font_weight::bold}}), label("Data analyst"), label("ada@example.com"))
                        .spacing(4)
                )
                    .spacing(16)
                    .direction([range] { return range().index == 0 ? flow_direction::column : flow_direction::row; }),
                text_area(notes).placeholder("Notes keep their text and caret while the card changes")
            )
                .spacing(12);
        })
            .at_least(wide_card_width)
    )
        .spacing(12);
}

element group_box_section() {
    const signal wifi = true;
    const signal muted = false;
    const signal volume = 60;
    const auto volume_label = label("Volume");
    return row(
        group_box("Network", checkbox(wifi).text("Wi-Fi")),
        group_box(
            [=] { return muted() ? std::string("Sound (muted)") : std::string("Sound"); },
            column(row(volume_label, slider(volume, 0, 100).labelled_by(volume_label)).spacing(8), checkbox(muted).text("Mute")).spacing(8)
        ),
        group_box("Square", label("A style without corners")).style(group_box_style{.corner_radius = 0, .padding = insets::uniform(8)})
    )
        .spacing(16);
}

element scroll_section() {
    constexpr float card_width = 120;
    constexpr float card_gap = 12;
    const list_model<std::string> messages({"Welcome to the channel.", "Scroll with the wheel, the touchpad or the scroll bar."});
    const auto log = scroll_view(column(each(messages, [](signal<std::string> message) { return label([message] { return message(); }).wrap(); })).spacing(6))
                         .direction(scroll_direction::vertical)
                         .height(140);
    std::vector<element> cards;

    for (int index = 0; index < 12; ++index) {
        const auto shade = to_rgb({.h = static_cast<float>(index) / 12, .s = 0.5f, .v = 0.85f});
        cards.push_back(column(
            draw(size{card_width, 72}, [shade](canvas& target, rect bounds, const theme& theme) { target.fill_rounded_rect(bounds, theme.corner_radius, shade); }),
            label(std::format("Photo {}", index + 1))
        )
                .spacing(4));
    }

    const auto strip = scroll_view(row(std::move(cards)).spacing(card_gap)).direction(scroll_direction::horizontal);
    const auto step = [strip](float cards) {
        const auto at = strip.scroll_offset();
        strip.scroll_to(at.x + (cards * (card_width + card_gap)), at.y);
    };
    return column(
        flow(
            button("Add 10 messages").on_click([messages] {
                for (int count = 0; count < 10; ++count) {
                    messages.push_back(std::format("Message {}", messages.size() + 1));
                }
            }),
            button("First").on_click([log] { log.scroll_to(0); }),
            button("Latest").on_click([log] { log.scroll_to(std::numeric_limits<float>::max()); })
        )
            .spacing(8),
        log,
        row(button("‹").tooltip("Previous photos").on_click([step] { step(-3); }), layout_item(strip).stretch(1), button("›").tooltip("Next photos").on_click([step] { step(3); }))
            .spacing(8)
            .cross_alignment(cross_alignment::center)
    )
        .spacing(8);
}

}

element layout_page() {
    return gallery_page({
        gallery_section("Grid with baseline alignment", form_section()),
        gallery_section("Flow", flow_section()),
        gallery_section("Explicit placement", placement_section()),
        gallery_section("Splitters", splitter_section()),
        gallery_section("Adaptive layouts", adaptive_section()),
        gallery_section("Group boxes", group_box_section()),
        gallery_section("Scroll view", scroll_section()),
    });
}
