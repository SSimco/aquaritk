import aqr;
import std;

int main(int, char**) {
    // --8<-- [start:input]
    const aqr::signal draft = std::string();
    const aqr::signal last = std::string();

    const auto add = [draft, last] {
        if (!draft().empty()) {
            last.set(draft());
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

    const auto content =
        aqr::column(
            entry,
            aqr::label([last] {
                if (last().empty()) {
                    return std::string("Nothing added yet.");
                }

                return std::format("Added: {}", last());
            })
        )
            .spacing(8)
            .padding(aqr::insets::uniform(16));
    // --8<-- [end:input]

    const auto shown =
        aqr::window(content)
            .title("Tasks")
            .size(aqr::size{420, 480});
    return aqr::run(shown);
}
