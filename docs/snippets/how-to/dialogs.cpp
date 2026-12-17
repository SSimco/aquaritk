import aqr;
import std;

int main(int, char**) {
    const aqr::signal text = std::string("Some notes");
    const aqr::signal saved = std::string("Some notes");
    const aqr::signal status = std::string("Not saved yet");

    // --8<-- [start:save]
    const auto pending_save = std::make_shared<aqr::file_dialog>();
    const auto save_as = [=] {
        const aqr::save_file_options options{
            .filters = {{.name = "Text files", .patterns = {"*.txt"}}},
            .name = "notes.txt",
        };
        *pending_save = aqr::save_file(options, [=](aqr::file_dialog_result result) {
            if (!result) {
                status.set("Saving isn't available on this desktop");
                return;
            }

            if (result->empty()) {
                return;
            }

            std::ofstream file(result->front());
            file << text();

            if (file) {
                saved.set(text());
                status.set("Saved to " + result->front().string());
            } else {
                status.set("Couldn't write the file");
            }
        });
    };
    // --8<-- [end:save]

    // --8<-- [start:confirm]
    const aqr::signal confirming = false;
    const auto pending_close = std::make_shared<std::optional<aqr::close_request>>();

    const auto finish = [=](bool discard) {
        if (discard && *pending_close) {
            (*pending_close)->accept();
        }

        pending_close->reset();
        confirming.set(false);
    };

    const auto confirm = aqr::dialog(confirming, [=] {
        const auto buttons =
            aqr::row(
                aqr::button("Discard").on_click([=] { finish(true); }),
                aqr::button("Cancel").on_click([=] { finish(false); })
            )
                .spacing(8);

        const auto question =
            aqr::column(
                aqr::label("Discard your unsaved changes?"),
                buttons
            )
                .spacing(12)
                .padding(aqr::insets::uniform(16));

        return aqr::window(question)
            .title("Unsaved changes")
            .on_closed([=] { pending_close->reset(); });
    });
    // --8<-- [end:confirm]

    const auto toolbar =
        aqr::row(
            aqr::button("Save as…").on_click(save_as),
            aqr::label([status] { return status(); })
        )
            .spacing(8);

    const auto content =
        aqr::column(
            aqr::text_input(text),
            toolbar,
            confirm
        )
            .spacing(8)
            .padding(aqr::insets::uniform(16));

    // --8<-- [start:window]
    const auto shown =
        aqr::window(content)
            .title("Notes")
            .size(aqr::size{420, 160})
            .on_close_request([=](aqr::close_request request) {
                if (text() == saved()) {
                    request.accept();
                    return;
                }

                *pending_close = request;
                confirming.set(true);
            });
    // --8<-- [end:window]

    return aqr::run(shown);
}
