import aqr;
import std;

// --8<-- [start:model]
struct task {
    std::string title;
    bool done = false;

    bool operator==(const task&) const = default;
};
// --8<-- [end:model]

// --8<-- [start:row]
aqr::element task_row(aqr::list_model<task> tasks, aqr::signal<task> item) {
    const auto done = aqr::binding<bool>(
        [item] { return item().done; },
        [item](bool value) { item.update([value](task& t) { t.done = value; }); }
    );
    const auto remove = [tasks, item] {
        for (const auto& [index, entry] : std::views::enumerate(tasks.items())) {
            if (entry.same_source(item)) {
                tasks.erase(static_cast<std::size_t>(index));
                return;
            }
        }
    };
    const auto title = aqr::checkbox(done).text([item] { return item().title; });
    const auto line =
        aqr::row(
            aqr::layout_item(title).stretch(1),
            aqr::button("Remove").on_click(remove)
        )
            .spacing(8);
    return line;
}
// --8<-- [end:row]

int main(int, char**) {
    // --8<-- [start:list]
    const aqr::list_model<task> tasks({{"Read the tutorial"}, {"Build something"}});
    const aqr::signal draft = std::string();

    const auto add = [tasks, draft] {
        if (!draft().empty()) {
            tasks.push_back({draft()});
            draft.set({});
        }
    };

    const auto entry =
        aqr::row(
            aqr::layout_item(
                aqr::text_input(draft)
                    .placeholder("What needs doing?")
                    .on_submit([add](const std::string&) { add(); })
            )
                .stretch(1),
            aqr::button("Add").on_click(add)
        )
            .spacing(8);

    const auto make_row = [tasks](aqr::signal<task> item) { return task_row(tasks, item); };

    const auto remaining = aqr::label([tasks] {
        const auto values = tasks();
        const auto left = std::ranges::count(values, false, &task::done);
        return std::format("{} of {} left", left, values.size());
    });

    const auto content =
        aqr::column(
            entry,
            aqr::list(tasks, make_row).spacing(4),
            remaining
        )
            .spacing(8)
            .padding(aqr::insets::uniform(16));
    // --8<-- [end:list]

    const auto shown =
        aqr::window(content)
            .title("Tasks")
            .size(aqr::size{420, 480});
    return aqr::run(shown);
}
