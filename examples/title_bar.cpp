import aqr;
import std;

int main(int, char**) {
    aqr::signal fullscreen = false;
    aqr::signal actions = aqr::window_actions{};
    const auto offered = [=] {
        const auto current = actions();
        std::vector<std::string> names;

        if (current.minimize) {
            names.emplace_back("minimize");
        }

        if (current.maximize) {
            names.emplace_back("maximize");
        }

        if (current.fullscreen) {
            names.emplace_back("fullscreen");
        }

        if (current.window_menu) {
            names.emplace_back("window menu");
        }

        return "The compositor offers: " + (names | std::views::join_with(std::string_view(", ")) | std::ranges::to<std::string>());
    };
    const auto content =
        aqr::column()
            .spacing(12)
            .children(aqr::label("The window can be resized from its edges."), aqr::label(offered), aqr::checkbox(fullscreen).text("Fullscreen"));
    return aqr::run(
        aqr::window(content)
            .title_bar(aqr::title_bar("Title bar").start(aqr::menu_button("Menu", aqr::menu_item("About"))))
            .padding(aqr::insets::uniform(16))
            .title("Title bar")
            .app_id("org.aqr.title_bar")
            .decorations(false)
            .fullscreen(fullscreen)
            .actions(actions)
            .size(aqr::size{420, 200})
    );
}
