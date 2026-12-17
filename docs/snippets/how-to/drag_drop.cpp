import aqr;
import std;

std::string as_text(const std::vector<std::byte>& bytes) {
    return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

int main(int, char**) {
    const aqr::signal status = std::string("Drag the note, or drop files or text on the right.");

    // --8<-- [start:files]
    const aqr::signal hint = std::string("Drop files here");

    const auto take_files = [hint, status](const aqr::file_drop_event& event) {
        if (event.phase == aqr::drop_phase::enter || event.phase == aqr::drop_phase::move) {
            hint.set("Release to open");
            return true;
        }

        if (event.phase == aqr::drop_phase::drop && !event.paths.empty()) {
            status.set(std::format("Opened {}", event.paths.front().string()));
        }

        hint.set("Drop files here");
        return true;
    };

    const auto file_zone =
        aqr::group_box("Files", aqr::label([hint] { return hint(); }))
            .on_file_drop(take_files);
    // --8<-- [end:files]

    // --8<-- [start:drop]
    const auto take_text = [status](const aqr::drop_event& event) -> std::optional<aqr::drop_answer> {
        if (!std::ranges::contains(event.mime_types, aqr::text_mime_type)) {
            return std::nullopt;
        }

        if (event.phase != aqr::drop_phase::drop) {
            return aqr::drop_answer{.actions = aqr::drop_action::copy};
        }

        event.request(aqr::text_mime_type, [status](std::optional<std::vector<std::byte>> bytes) {
            if (bytes) {
                status.set("Dropped: " + as_text(*bytes));
            }
        });
        return aqr::drop_answer{};
    };

    const auto text_zone =
        aqr::group_box("Text", aqr::label("Drop text here"))
            .on_drop(take_text);
    // --8<-- [end:drop]

    // --8<-- [start:drag]
    const aqr::signal note = std::string("A note to drag");

    const auto finished = [status](aqr::drag_result result) {
        const bool taken = result.action != aqr::drop_action::none;
        status.set(taken ? "The note was dropped." : "The drag was cancelled.");
    };

    const auto start_drag = [note, finished](aqr::point) -> std::optional<aqr::drag_request> {
        return aqr::drag_request{
            .formats = {aqr::text_clipboard_format(note())},
            .actions = aqr::drop_action::copy,
            .on_finished = finished,
        };
    };

    const auto source =
        aqr::label([note] { return note(); })
            .padding(aqr::insets::uniform(8))
            .on_drag_start(start_drag);
    // --8<-- [end:drag]

    const auto targets =
        aqr::column(
            file_zone,
            text_zone
        )
            .spacing(12);

    const auto zones =
        aqr::row(
            source,
            targets
        )
            .spacing(24);

    const auto content =
        aqr::column(
            aqr::label([status] { return status(); }).wrap(),
            zones
        )
            .spacing(12)
            .padding(aqr::insets::uniform(16));

    const auto shown =
        aqr::window(content)
            .title("Drag and drop")
            .size(aqr::size{480, 300});
    return aqr::run(shown);
}
