import aqr;
import std;

// --8<-- [start:routes]
struct inbox {};

struct message {
    int number;
};
// --8<-- [end:routes]

int main(int, char**) {
    // --8<-- [start:manager]
    const auto inbox_page = [](inbox, const auto& manager) -> aqr::element {
        const auto open = [manager] {
            manager.navigate(message{1});
        };

        return aqr::column(
                   aqr::label("Inbox"),
                   aqr::button("Open the first message").on_click(open)
        )
            .spacing(8);
    };

    const auto message_page = [](message route, const auto& manager) -> aqr::element {
        const auto next = [manager, route] {
            manager.navigate(message{route.number + 1});
        };

        return aqr::column(
                   aqr::label(std::format("Message {}", route.number)),
                   aqr::text_input(std::string()).placeholder("Write a reply"),
                   aqr::button("Open the next message").on_click(next)
        )
            .spacing(8);
    };

    const aqr::navigation_manager manager(inbox{}, inbox_page, message_page);
    // --8<-- [end:manager]

    // --8<-- [start:back]
    const auto back =
        aqr::button("Back")
            .disabled([manager] { return !manager.can_go_back(); })
            .on_click([manager] { manager.back(); });
    // --8<-- [end:back]

    // --8<-- [start:view]
    const auto pages =
        aqr::navigation(manager)
            .transition(aqr::navigation_transition::slide);
    // --8<-- [end:view]

    const auto content =
        aqr::column(
            back,
            pages
        )
            .spacing(12)
            .padding(aqr::insets::uniform(16));

    const auto shown =
        aqr::window(content)
            .title("Mail")
            .size(aqr::size{420, 260});
    return aqr::run(shown);
}
