import aqr;
import std;

#include "pages.hpp"

using namespace aqr;

namespace {

struct task {
    std::string title;
};

element list_section() {
    const list_model<task> tasks({{"Build"}, {"Test"}});
    const signal next = 3;
    const auto entries = each(tasks, [tasks](signal<task> item) {
        const signal count = 0;
        return row(
            label([item, count] { return std::format("{}: {}", item().title, count()); }),
            button("Add one").on_click([count] { count += 1; }),
            button("Remove").on_click([tasks, item] {
                for (const auto& [index, entry] : std::views::enumerate(tasks.items())) {
                    if (entry.same_source(item)) {
                        tasks.erase(static_cast<std::size_t>(index));
                        return;
                    }
                }
            })
        )
            .spacing(8);
    });
    return column(
        flow(
            button("Add task").on_click([tasks, next] {
                tasks.push_back({std::format("Task {}", untracked(next))});
                next += 1;
            }),
            button("Insert first").on_click([tasks, next] {
                tasks.insert(0, {std::format("Task {}", untracked(next))});
                next += 1;
            }),
            button("Move last to first").on_click([tasks] {
                if (tasks.size() > 1) {
                    tasks.move(tasks.size() - 1, 0);
                }
            }),
            button("Rename first").on_click([tasks] {
                if (!tasks.empty()) {
                    tasks.update(0, [](task& value) { value.title += '!'; });
                }
            })
        )
            .spacing(8),
        label("Each task keeps its count when it moves or its title changes."),
        column(entries).spacing(4)
    )
        .spacing(8);
}

struct person {
    int id;
    std::string name;
    std::string email;
    int age;
    bool active;

    bool operator==(const person&) const = default;
};

std::vector<person> generated_people(int count) {
    constexpr std::array first{"Ada", "Grace", "Alan", "Edsger", "Barbara", "Donald", "Frances", "Ken"};
    constexpr std::array last{"Lovelace", "Hopper", "Turing", "Dijkstra", "Liskov", "Knuth", "Allen", "Thompson"};
    std::vector<person> people;

    for (int id = 0; id < count; ++id) {
        const auto name = std::format("{} {}", first.at(static_cast<std::size_t>(id) % first.size()), last.at(static_cast<std::size_t>(id / 8) % last.size()));
        people.push_back({id, name, std::format("person{}@example.com", id), 20 + (id * 7) % 50, id % 3 != 0});
    }

    return people;
}

element table_section() {
    const signal people = generated_people(500);
    const signal<std::optional<table_sort>> order(std::nullopt);
    const signal selected = std::vector<int>{};
    const signal opened = std::string("Double-click a row, or press Enter, to open it.");
    const signal columns = std::vector<std::size_t>{0, 1, 2, 3};
    const signal show_email = true;

    const auto sorted = [people, order] {
        auto rows = people();

        if (const auto by = order()) {
            const auto less = [column = by->column](const person& left, const person& right) {
                switch (column) {
                case 0:
                    return left.name < right.name;
                case 1:
                    return left.email < right.email;
                default:
                    return left.age < right.age;
                }
            };
            std::ranges::stable_sort(rows, [&](const person& left, const person& right) { return by->order == sort_order::ascending ? less(left, right) : less(right, left); });
        }

        return rows;
    };
    const auto set_active = [people](int id, bool active) {
        people.update([&](std::vector<person>& values) {
            if (const auto found = std::ranges::find(values, id, &person::id); found != values.end()) {
                found->active = active;
            }
        });
    };
    const auto remove_selected = [people, selected] {
        const auto removed = selected();
        people.update([&](std::vector<person>& values) { std::erase_if(values, [&](const person& value) { return std::ranges::contains(removed, value.id); }); });
        selected.set({});
    };
    const auto sort_menu = [order](std::size_t column) {
        return menu(
            menu_item("Sort ascending").on_click([order, column] { order.set(table_sort{.column = column, .order = sort_order::ascending}); }),
            menu_item("Sort descending").on_click([order, column] { order.set(table_sort{.column = column, .order = sort_order::descending}); }),
            menu_separator(),
            menu_item("Unsorted").on_click([order] { order.set(std::nullopt); })
        );
    };

    const auto contacts =
        table(
            sorted, [](const person& value) { return value.id; },
            table_column<person>("Name", [](signal<person> item) { return label([item] { return item().name; }); }).width(160).header_menu(sort_menu(0)),
            table_column<person>("Email", [](signal<person> item) { return label([item] { return item().email; }); }).stretch(1).visible(show_email).header_menu(sort_menu(1)),
            table_column<person>("Age", [](signal<person> item) { return label([item] { return std::format("{}", item().age); }); })
                .width(70)
                .header_menu(sort_menu(2))
                .header_alignment(text_alignment::end)
                .header_tooltip("Age in years"),
            table_column<person>(
                "Active", [set_active](signal<person> item) { return checkbox(binding([item] { return item().active; }, [set_active, item](bool active) { set_active(item().id, active); })); }
            )
                .width(80)
                .sortable(false)
        )
            .selection(selected)
            .sort(order)
            .column_order(columns)
            .context_menu(menu(
                menu_item("Remove").on_click(remove_selected),
                menu_separator(),
                menu_check("Email column", show_email),
                menu_item("Reset column order").on_click([columns] { columns.set({0, 1, 2, 3}); })
            ))
            .on_activate([people, opened](int id) {
                const auto& values = people();

                if (const auto found = std::ranges::find(values, id, &person::id); found != values.end()) {
                    opened.set(std::format("Opened {}", found->name));
                }
            });
    return column(
        column(contacts).height(300),
        row(
            layout_item(label([selected] { return std::format("{} selected", selected().size()); })).stretch(1),
            label([opened] { return opened(); }),
            button("Remove selected").on_click(remove_selected)
        )
            .spacing(8)
            .cross_alignment(cross_alignment::center)
    )
        .spacing(8);
}

struct swatch {
    int id;
    std::string name;
    color fill;

    bool operator==(const swatch&) const = default;
};

std::vector<swatch> generated_swatches(int count) {
    constexpr std::array names{"Coral", "Amber", "Lime", "Jade", "Teal", "Azure", "Indigo", "Violet", "Rose", "Slate"};
    std::vector<swatch> swatches;

    for (int id = 0; id < count; ++id) {
        const float hue = static_cast<float>(id % 36) / 36.0f;
        const float value = 0.55f + (0.4f * static_cast<float>((id / 36) % 4) / 3.0f);
        swatches.push_back({id, std::format("{} {}", names.at(static_cast<std::size_t>(id) % names.size()), id), to_rgb({.h = hue, .s = 0.6f, .v = value})});
    }

    return swatches;
}

element grid_view_section() {
    const signal swatches = generated_swatches(2000);
    const signal selected = std::vector<int>{};
    const signal zoom = 96.0f;
    const auto tile = [zoom](signal<swatch> item, signal<grid_item_state> state) {
        return column(
            draw([zoom] { return size{zoom() * 0.6f, zoom() * 0.6f}; }, [item](canvas& target, rect bounds, const theme& theme) { target.fill_rounded_rect(bounds, theme.corner_radius, item().fill); }),
            label([item] { return item().name; })
                .alignment(text_alignment::center)
                .overflow(text_overflow::ellipsis)
                .style([state] {
                    const auto colors = current_theme().colors;
                    return label_style{.text = {.fill = state().selected ? colors.selected_text : colors.text}};
                })
        )
            .spacing(4)
            .cross_alignment(cross_alignment::center)
            .padding(insets::uniform(6));
    };
    const auto swatch_grid =
        grid_view(swatches, &swatch::id, tile)
            .style([zoom] { return grid_view_style{.item_width = zoom()}; })
            .selection(selected)
            .type_ahead([](const swatch& value) { return value.name; });
    return column(
        column(swatch_grid).height(300),
        row(label("Size"), slider(zoom, 64.0f, 192.0f).width(160), label([selected] { return std::format("{} selected. Type a name to jump to it.", selected().size()); }))
            .spacing(8)
            .cross_alignment(cross_alignment::center)
    )
        .spacing(8);
}

}

element collections_page() {
    return gallery_page({
        gallery_section("Keyed lists", list_section()),
        gallery_section("Table", table_section()),
        gallery_section("Grid view", grid_view_section()),
    });
}
