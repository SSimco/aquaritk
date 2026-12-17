import aqr;
import std;

int main(int, char**) {
    // --8<-- [start:state]
    const aqr::signal added = 0;

    const auto content =
        aqr::column(
            aqr::label([added] { return std::format("{} tasks added", added()); }),
            aqr::button("Add a task").on_click([added] { added += 1; })
        )
            .spacing(8)
            .padding(aqr::insets::uniform(16));
    // --8<-- [end:state]

    const auto shown =
        aqr::window(content)
            .title("Tasks")
            .size(aqr::size{420, 480});
    return aqr::run(shown);
}
