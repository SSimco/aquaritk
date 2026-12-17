import aqr;
import std;

aqr::element folders() {
    return aqr::column(
               aqr::label("Inbox"),
               aqr::label("Sent"),
               aqr::label("Archive")
    )
        .spacing(4);
}

aqr::element message() {
    return aqr::label("Select a message to read it.").wrap();
}

int main(int, char**) {
    // --8<-- [start:factories]
    const auto narrow = [] {
        return folders();
    };

    const auto wide = [] {
        return aqr::row(
                   folders(),
                   message()
        )
            .spacing(24);
    };

    const auto mail =
        aqr::adaptive(narrow)
            .at_least(560, wide);
    // --8<-- [end:factories]

    // --8<-- [start:one_content]
    const aqr::signal notes = std::string();

    const auto card = aqr::adaptive([notes](aqr::read_only_signal<aqr::adaptive_range> range) {
        const auto direction = [range] {
            return range().index == 0 ? aqr::flow_direction::column : aqr::flow_direction::row;
        };

        const auto details =
            aqr::flow(
                aqr::label("Ada Lindqvist"),
                aqr::label("ada@example.com")
            )
                .spacing(12)
                .direction(direction);

        return aqr::column(
                   details,
                   aqr::text_area(notes).placeholder("Notes")
        )
            .spacing(8);
    });

    const auto contact = card.at_least(400);
    // --8<-- [end:one_content]

    const auto content =
        aqr::column(
            mail,
            contact
        )
            .spacing(24)
            .padding(aqr::insets::uniform(16));

    const auto shown =
        aqr::window(content)
            .title("Adaptive layout")
            .size(aqr::size{640, 400});
    return aqr::run(shown);
}
