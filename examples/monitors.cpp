import aqr;
import std;

std::string describe(const aqr::monitor& shown) {
    std::string text = std::format(
        "{}: {}, {}x{} pixels at {:.2f}x, {:.0f} Hz, {:.0f}x{:.0f} mm", shown.name, shown.description, shown.pixel_width,
        shown.pixel_height, shown.scale, shown.refresh_rate, shown.physical_size.width, shown.physical_size.height
    );

    if (shown.position) {
        text += std::format(", at {:.0f}, {:.0f}", shown.position->x, shown.position->y);
    }

    return text;
}

int main(int, char**) {
    const aqr::signal fullscreen = false;
    const aqr::signal chosen = std::string();
    const aqr::signal current = std::vector<std::string>{};

    const auto listed = aqr::each(
        [] { return aqr::monitors(); }, [](const aqr::monitor& shown) { return shown.name; },
        [](aqr::signal<aqr::monitor> shown) { return aqr::label([shown] { return describe(shown()); }); }
    );
    const auto names = [] {
        std::vector<std::string> found = {""};

        for (const auto& shown : aqr::monitors()) {
            found.push_back(shown.name);
        }

        return found;
    };

    const auto content =
        aqr::column()
            .spacing(12)
            .children({
                aqr::column(listed).spacing(4),
                aqr::label([current] {
                    const auto& on = current();
                    return on.empty() ? std::string("The window isn't shown on a monitor yet") : std::format("The window is on {}", on);
                }),
                aqr::row(
                    aqr::select(chosen, names, [](const std::string& name) { return name.empty() ? std::string("Any monitor") : name; }),
                    aqr::checkbox(fullscreen).text("Fullscreen")
                )
                    .spacing(12)
                    .alignment(aqr::main_alignment::start),
            });
    return aqr::run(
        aqr::window(content)
            .title("Monitors")
            .size(aqr::size{560, 260})
            .fullscreen(fullscreen)
            .fullscreen_monitor(chosen)
            .current_monitors(current)
    );
}
