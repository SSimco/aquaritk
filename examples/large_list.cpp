import aqr;
import std;

constexpr std::size_t entry_count = 500'000;

struct Entry {
    std::string title;
    std::size_t updates = 0;

    bool operator==(const Entry&) const = default;
};

int main(int, char**) {
    std::vector<Entry> initial;
    initial.reserve(entry_count);

    for (std::size_t index = 0; index < entry_count; ++index) {
        initial.push_back({std::format("Entry {}", index + 1)});
    }

    // --8<-- [start:model]
    const aqr::list_model items(std::move(initial));
    const auto entries =
        aqr::list(items, [](aqr::signal<Entry> item) {
            return aqr::label([item] {
                const auto& value = item();
                return std::format("{}: {} updates", value.title, value.updates);
            });
        }).spacing(2);
    // --8<-- [end:model]

    const auto content =
        aqr::column()
            .spacing(8)
            .children({
                aqr::label([items] { return std::format("{} entries", items.size()); }),
                aqr::row()
                    .spacing(8)
                    .children({
                        aqr::button("First")
                            .on_click([entries] { entries.scroll_to_index(0); }),
                        aqr::button("Middle")
                            .on_click([items, entries] { entries.scroll_to_index(items.size() / 2); }),
                        aqr::button("Last")
                            .on_click([items, entries] { entries.scroll_to_index(items.size() - 1); }),
                    }),
                aqr::row()
                    .spacing(8)
                    .children({
                        aqr::button("Add item")
                            .on_click([items, entries] {
                                items.push_back({std::format("Entry {}", items.size() + 1)});
                                entries.scroll_to_index(items.size() - 1);
                            }),
                        aqr::button("Update first")
                            .on_click([items] {
                                if (!items.empty()) {
                                    items.update(0, [](Entry& value) { ++value.updates; });
                                }
                            }),
                        aqr::button("Update last")
                            .on_click([items] {
                                if (!items.empty()) {
                                    items.update(items.size() - 1, [](Entry& value) { ++value.updates; });
                                }
                            }),
                        aqr::button("Move last to first")
                            .on_click([items] {
                                if (items.size() > 1) {
                                    items.move(items.size() - 1, 0);
                                }
                            }),
                    }),
                aqr::label([items] {
                    if (items.empty()) {
                        return std::string("No last entry.");
                    }

                    const auto last = items.at(items.size() - 1);
                    const auto& value = last();
                    return std::format("Last entry: {}: {} updates", value.title, value.updates);
                }),
                entries,
            });
    const auto shown =
        aqr::window(content)
            .title("Large list")
            .size(aqr::size{900, 700});
    return aqr::run(shown);
}
