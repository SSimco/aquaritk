#if defined(__unix__)
#include <stdlib.h>
#endif

import aqr;
import std;

#include "pages.hpp"

using namespace aqr;
using namespace std::chrono_literals;

namespace {

element temperature_section() {
    // --8<-- [start:temperature]
    const signal celsius = 20.0f;
    const auto converted = [celsius](float scale, float offset) {
        return binding<float>(
            [=] { return (celsius() * scale) + offset; },
            [=](float value) { celsius.set((value - offset) / scale); }
        );
    };
    // --8<-- [end:temperature]
    const auto water = [celsius] {
        const float value = celsius();
        return value <= 0 ? "Water freezes." : value < 100 ? "Water is liquid."
                                                           : "Water boils.";
    };
    return column(
        label("One signal holds the temperature. The Fahrenheit and Kelvin fields and the slider are bindings that convert as they read and write it, so changing any of them updates the others.")
            .wrap(),
        flow(
            number_input(celsius).precision(1).step_buttons().suffix(" \u00b0C"),
            number_input(converted(1.8f, 32)).precision(1).step_buttons().suffix(" \u00b0F"),
            number_input(converted(1, 273.15f)).min(0.0f).precision(2).suffix(" K")
        )
            .spacing(8),
        slider(celsius, -40.0f, 120.0f),
        label(water),
        when([celsius] { return celsius() >= 100; }, [](animated<float> shown) { return layer(label("Careful, it's hot.").style(label_style{.text = {.weight = font_weight::bold}})).opacity(shown).height_factor(shown); }).transition(tween{.duration = 200ms})
    )
        .spacing(8);
}

enum class view_layout {
    list,
    icons,
    grid,
};

element files_view(view_layout layout) {
    static const auto file = svg_document::parse(
        R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="#000" stroke-width="2"><path d="M6 3h8l4 4v14H6z"/></svg>)"
    )
                                 .value_or(svg_document{});
    std::vector<element> items;

    for (const auto* name : {"Notes", "Images", "Reports", "Archive"}) {
        if (layout == view_layout::icons) {
            items.push_back(column(icon(file).style(icon_style{.size = 32}), label(name)).spacing(4));
        } else {
            items.push_back(label(name));
        }
    }

    switch (layout) {
    case view_layout::list:
        return column(items).spacing(4);
    case view_layout::icons:
        return flow(items).spacing(16);
    case view_layout::grid:
        return grid(grid_row(items[0], items[1]), grid_row(items[2], items[3])).spacing(12);
    }

    return {};
}

element dynamic_section() {
    const signal layout = view_layout::list;
    const signal opened = 0;
    return column(
        row(
            button("List").on_click([layout] { layout.set(view_layout::list); }),
            button("Icons").on_click([layout] { layout.set(view_layout::icons); }),
            button("Grid").on_click([layout] { layout.set(view_layout::grid); })
        )
            .spacing(8),
        dynamic(layout, [opened](view_layout selected) {
            opened += 1;
            return files_view(selected);
        }),
        label([opened] { return std::format("Views created: {}", opened()); })
    ).spacing(8);
}

struct todo {
    std::string title;
    bool done = false;
};

element derived_section() {
    const list_model<todo> todos({{"Build"}, {"Test"}});
    const auto remaining = [todos] { return std::ranges::count(todos(), false, &todo::done); };
    return column(
        label([remaining] { return std::format("{} left", remaining()); }),
        row(
            button("Add").on_click([todos] { todos.push_back({std::format("Task {}", todos.size() + 1)}); }),
            checkbox(binding(
                         [=] { return !todos().empty() && remaining() == 0; },
                         [todos](bool done) {
                             for (const auto& item : todos.items()) {
                                 item.update([done](todo& value) { value.done = done; });
                             }
                         }
                     ))
                .text("All done")
                .indeterminate([=] {
                    const auto left = remaining();
                    return left > 0 && std::cmp_less(left, todos().size());
                })
        )
            .spacing(8),
        column(each(
                   todos,
                   [](signal<todo> item) {
                       return checkbox(binding([item] { return item().done; }, [item](bool done) { item.update([done](todo& value) { value.done = done; }); }))
                           .text([item] { return item().title; });
                   }
               ))
            .spacing(4)
    )
        .spacing(8);
}

struct home {};

struct details {
    int number;
};

element navigation_section() {
    const navigation_manager manager(
        home{},
        [](home, const auto& manager) -> element {
            const signal count = 0;
            return column(
                label("Home. The count stays when you come back."),
                button([count] { return std::format("Count: {}", count()); }).on_click([count] { count += 1; }),
                button("Open details").on_click([manager] { manager.navigate(details{1}); })
            )
                .spacing(8);
        },
        [](details route, const auto& manager) -> element {
            return column(
                label(std::format("Details page {}", route.number)),
                text_input(std::string()).placeholder("Write a note"),
                button("Open the next page").on_click([manager, route] { manager.navigate(details{route.number + 1}); })
            )
                .spacing(8);
        }
    );
    return column(
        label("Open a details page and type a note. Then open the next page and press Back to see your note again.").wrap(),
        row(
            button("Back")
                .disabled([manager] { return !manager.can_go_back(); })
                .on_click([manager] { manager.back(); }),
            label([manager] { return std::format("History: {}", manager.history_size()); })
        )
            .spacing(8),
        column(navigation(manager).transition(navigation_transition::slide)).height(140)
    )
        .spacing(8);
}

element timers_section() {
    const signal now = std::chrono::system_clock::now();
    const signal status = std::string("No reminder set");
    const auto pending = std::make_shared<timer>();
    return column(
        label([now] {
            return std::format("Time: {:%H:%M:%S}", to_local(now()));
        })
            .with_timer(1s, [now] { now.set(std::chrono::system_clock::now()); }),
        row(
            button("Remind me in 3 seconds").on_click([=] {
                status.set("Waiting…");
                *pending = after(3s, [status] { status.set("Time's up!"); });
            }),
            button("Cancel").on_click([=] {
                if (pending->running()) {
                    pending->stop();
                    status.set("Cancelled");
                }
            }),
            label([status] { return status(); })
        )
            .spacing(8)
    )
        .spacing(8);
}

bool is_prime(int n) {
    if (n < 2) {
        return false;
    }

    for (int divisor = 2; divisor * divisor <= n; ++divisor) {
        if (n % divisor == 0) {
            return false;
        }
    }

    return true;
}

std::string load_average() {
#if defined(__unix__)
    std::array<double, 3> averages{};

    if (getloadavg(averages.data(), static_cast<int>(averages.size())) == static_cast<int>(averages.size())) {
        return std::format("{:.2f} {:.2f} {:.2f}", averages[0], averages[1], averages[2]);
    }
#endif

    return "unavailable";
}

element background_section() {
    constexpr int limit = 20'000'000;
    const signal status = std::string("Not counted yet");
    const signal running = false;
    const signal progress = 0.0f;
    const signal load = std::string("reading…");
    const auto ui = ui_scheduler();
    const auto write_status = ui.writer(status);
    const auto write_running = ui.writer(running);
    const auto write_progress = ui.writer(progress);
    const auto write_load = ui.writer(load);
    const auto worker = std::make_shared<task>();
    return column(
        label([load] { return "Load average: " + load(); }).with_task([write_load](std::stop_token stop) {
            do {
                write_load.set(load_average());
            } while (sleep_for(2s, stop));
        }),
        row(
            button([running] { return std::string(running() ? "Cancel" : "Count primes"); }).on_click([=] {
                if (running()) {
                    worker->stop();
                    return;
                }

                running.set(true);
                *worker = start_task([=](std::stop_token stop) {
                    int found = 0;

                    for (int n = 2; n < limit; ++n) {
                        if (n % 100'000 == 0) {
                            if (stop.stop_requested()) {
                                write_status.set(std::format("Cancelled after finding {} primes", found));
                                write_running.set(false);
                                return;
                            }

                            write_progress.set(static_cast<float>(n) / limit);
                        }

                        if (is_prime(n)) {
                            ++found;
                        }
                    }

                    write_status.set(std::format("There are {} primes below {}", found, limit));
                    write_progress.set(1);
                    write_running.set(false);
                });
            }),
            progress_indicator(progress).shape(progress_shape::circle).indeterminate(true).visible(running)
        )
            .spacing(8),
        progress_indicator(progress),
        label([status] { return status(); })
    )
        .spacing(8);
}

}

element state_page() {
    return gallery_page({
        gallery_section("Signals and bindings", temperature_section()),
        gallery_section("Dynamic content", dynamic_section()),
        gallery_section("Lists and derived values", derived_section()),
        gallery_section("Navigation with kept page state", navigation_section()),
        gallery_section("Timers", timers_section()),
        gallery_section("Background work", background_section()),
    });
}
