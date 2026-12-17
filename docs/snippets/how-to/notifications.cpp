import aqr;
import std;

int main(int, char**) {
    const aqr::signal status = std::string("No notification sent");

    // --8<-- [start:app-actions]
    const auto downloads = std::filesystem::path("Downloads");

    aqr::handle_app_action("download.open", [status, downloads](const std::string& file) {
        aqr::open_path(downloads / file, [status](aqr::open_result result) {
            status.set(result ? "Opened the file" : "Couldn't open the file");
        });
    });
    aqr::handle_app_action("download.show", [downloads](const std::string& file) {
        aqr::show_in_folder(downloads / file);
    });
    // --8<-- [end:app-actions]

    // --8<-- [start:notification]
    const auto finished = [](const std::string& file) {
        return aqr::notification("Download finished")
            .body(file + " is ready.")
            .icon_name("folder-download")
            .on_activate({.name = "download.open", .parameter = file})
            .action("Show in folder", {.name = "download.show", .parameter = file});
    };
    // --8<-- [end:notification]

    // --8<-- [start:notify]
    const auto sent = std::make_shared<aqr::notification_handle>();

    const auto send = aqr::button("Notify").on_click([=] {
        if (auto shown = aqr::notify(finished("report.pdf"))) {
            *sent = *shown;
            status.set("Sent");
        } else {
            status.set("Notifications are unavailable");
        }
    });

    const auto withdraw = aqr::button("Withdraw").on_click([sent] { sent->close(); });
    // --8<-- [end:notify]

    const auto content =
        aqr::column(
            aqr::row(send, withdraw).spacing(8),
            aqr::label([status] { return status(); })
        )
            .spacing(8)
            .padding(aqr::insets::uniform(16));

    const auto shown =
        aqr::window(content)
            .title("Notifications")
            .size(aqr::size{360, 120})
            .app_id("org.aqr.notifications");
    return aqr::run(shown);
}
