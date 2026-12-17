import aqr;
import std;

int main(int, char**) {
    // --8<-- [start:size]
    const aqr::signal current = aqr::size{};

    const auto size_text = [current] {
        return std::format("{:.0f} × {:.0f}", current().width, current().height);
    };
    // --8<-- [end:size]

    // --8<-- [start:monitors]
    const aqr::signal fullscreen = false;
    const aqr::signal screen = std::string();
    const aqr::signal showing_on = std::vector<std::string>();

    const auto screen_names = [] {
        std::vector<std::string> names;

        for (const auto& monitor : aqr::monitors()) {
            names.push_back(monitor.name);
        }

        return names;
    };

    const auto showing_text = [showing_on] {
        std::string text = "Showing on:";

        for (const auto& name : showing_on()) {
            text += " " + name;
        }

        return text;
    };

    const auto screen_choice =
        aqr::select(screen, screen_names);
    // --8<-- [end:monitors]

    const auto content =
        aqr::column(
            aqr::label(size_text),
            aqr::label(showing_text),
            screen_choice,
            aqr::checkbox(fullscreen).text("Full screen")
        )
            .spacing(8)
            .padding(aqr::insets::uniform(16));

    // --8<-- [start:window]
    const auto shown =
        aqr::window(content)
            .title("Window size")
            .size(aqr::size{480, 360})
            .min_size(aqr::size{360, 240})
            .max_size(aqr::size{1200, 900})
            .current_size(current)
            .current_monitors(showing_on)
            .fullscreen(fullscreen)
            .fullscreen_monitor(screen)
            .hide_cursor(fullscreen)
            .app_id("org.example.WindowSize")
            .session_name("main");
    // --8<-- [end:window]
    return aqr::run(shown);
}
