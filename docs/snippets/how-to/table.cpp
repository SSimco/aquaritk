import aqr;
import std;

// --8<-- [start:data]
struct book {
    int id;
    std::string title;
    std::string author;
    int year;

    bool operator==(const book&) const = default;
};
// --8<-- [end:data]

std::vector<book> library() {
    return {
        {1, "The Left Hand of Darkness", "Ursula K. Le Guin", 1969},
        {2, "Kindred", "Octavia E. Butler", 1979},
        {3, "Hyperion", "Dan Simmons", 1989},
        {4, "The Dispossessed", "Ursula K. Le Guin", 1974},
        {5, "Parable of the Sower", "Octavia E. Butler", 1993},
    };
}

int main(int, char**) {
    const aqr::signal books = library();
    const aqr::signal status = std::string("Double-click a book to open it.");

    // --8<-- [start:sort]
    const aqr::signal<std::optional<aqr::table_sort>> order(std::nullopt);

    const auto sorted = [books, order] {
        auto rows = books();
        const auto by = order();

        if (!by) {
            return rows;
        }

        const auto less = [column = by->column](const book& left, const book& right) {
            switch (column) {
            case 0:
                return left.title < right.title;
            case 1:
                return left.author < right.author;
            default:
                return left.year < right.year;
            }
        };

        std::ranges::stable_sort(rows, [&](const book& left, const book& right) {
            return by->order == aqr::sort_order::ascending ? less(left, right) : less(right, left);
        });
        return rows;
    };
    // --8<-- [end:sort]

    // --8<-- [start:columns]
    const auto title = aqr::table_column<book>("Title", [](aqr::signal<book> item) {
        return aqr::label([item] { return item().title; });
    });

    const auto author = aqr::table_column<book>("Author", [](aqr::signal<book> item) {
        return aqr::label([item] { return item().author; });
    });

    const auto year = aqr::table_column<book>("Year", [](aqr::signal<book> item) {
        return aqr::label([item] { return std::format("{}", item().year); });
    });
    // --8<-- [end:columns]

    // --8<-- [start:table]
    const aqr::signal selected = std::vector<int>{};

    const auto open = [books, status](int id) {
        const auto values = books();
        const auto found = std::ranges::find(values, id, &book::id);

        if (found != values.end()) {
            status.set("Opened " + found->title);
        }
    };

    const auto shelf =
        aqr::table(
            sorted,
            [](const book& value) { return value.id; },
            title.stretch(1),
            author.width(180),
            year.width(70).alignment(aqr::cross_alignment::end)
        )
            .sort(order)
            .selection(selected)
            .on_activate(open);
    // --8<-- [end:table]

    // --8<-- [start:grid]
    const auto tile = [](aqr::signal<book> item, aqr::signal<aqr::grid_item_state> state) {
        return aqr::label([item] { return item().title; })
            .wrap()
            .style([state] {
                const auto colors = aqr::current_theme().colors;
                const aqr::color text = state().selected ? colors.selected_text : colors.text;
                return aqr::label_style{.text = {.fill = text}};
            })
            .padding(aqr::insets::uniform(8));
    };

    const auto covers =
        aqr::grid_view(books, &book::id, tile)
            .style(aqr::grid_view_style{.item_width = 140})
            .selection(selected)
            .type_ahead([](const book& value) { return value.title; });
    // --8<-- [end:grid]

    const auto content =
        aqr::column(
            aqr::column(shelf).height(200),
            aqr::label([status] { return status(); }),
            aqr::column(covers).height(160)
        )
            .spacing(8)
            .padding(aqr::insets::uniform(16));

    const auto shown =
        aqr::window(content)
            .title("Books")
            .size(aqr::size{560, 460});
    return aqr::run(shown);
}
