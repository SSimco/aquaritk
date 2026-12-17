import aqr;
import std;

using namespace std::chrono_literals;

struct task {
    std::string title;
    bool done = false;

    bool operator==(const task&) const = default;
};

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

int main(int, char**) {
    const aqr::list_model<task> tasks({{"Read the tutorial"}, {"Build something"}});
    const aqr::signal draft = std::string();
    // --8<-- [start:dark-signal]
    const aqr::signal dark = false;
    // --8<-- [end:dark-signal]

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

    // --8<-- [start:empty]
    const auto empty_note =
        aqr::when(
            [tasks] { return tasks.empty(); },
            [](aqr::animated<float> shown) {
                return aqr::layer(aqr::label("All done. Add a task above."))
                    .opacity(shown);
            }
        )
            .transition(aqr::tween{.duration = 200ms});
    // --8<-- [end:empty]

    // --8<-- [start:content]
    const auto footer =
        aqr::row(
            aqr::layout_item(remaining).stretch(1),
            aqr::toggle_switch(dark).text("Dark mode")
        )
            .spacing(8);

    const auto content =
        aqr::column(
            entry,
            empty_note,
            aqr::list(tasks, make_row).spacing(4),
            footer
        )
            .spacing(8)
            .padding(aqr::insets::uniform(16));
    // --8<-- [end:content]

    // --8<-- [start:window]
    const auto shown =
        aqr::window(content)
            .title([tasks] { return std::format("Tasks ({})", tasks.size()); })
            .size(aqr::size{420, 480})
            .theme([dark] { return dark() ? aqr::dark_theme() : aqr::light_theme(); });
    return aqr::run(shown);
    // --8<-- [end:window]
}
