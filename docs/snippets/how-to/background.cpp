import aqr;
import std;

using namespace std::chrono_literals;

bool is_prime(int n) {
    for (int d = 2; d * d <= n; ++d) {
        if (n % d == 0) {
            return false;
        }
    }

    return n >= 2;
}

std::string available_space() {
    std::error_code error;
    const auto folder = std::filesystem::temp_directory_path(error);
    const auto info = std::filesystem::space(folder, error);

    if (error) {
        return "unknown";
    }

    return std::format("{} MB", info.available / 1'000'000);
}

int main(int, char**) {
    constexpr int limit = 10'000'000;
    const aqr::signal status = std::string("Not counted yet");
    const aqr::signal progress = 0.0f;
    const aqr::signal free_space = std::string("checking…");

    // --8<-- [start:writers]
    const auto ui = aqr::ui_scheduler();
    const auto write_status = ui.writer(status);
    const auto write_progress = ui.writer(progress);
    // --8<-- [end:writers]

    // --8<-- [start:start-task]
    const auto worker = std::make_shared<aqr::task>();

    const auto count_primes = [=](std::stop_token stop) {
        int found = 0;

        for (int n = 2; n < limit; ++n) {
            if (n % 100'000 == 0) {
                if (stop.stop_requested()) {
                    return;
                }

                write_progress.set(static_cast<float>(n) / limit);
            }

            if (is_prime(n)) {
                ++found;
            }
        }

        write_status.set(std::format("There are {} primes below {}", found, limit));
        write_progress.set(1);
    };

    const auto count = aqr::button("Count primes").on_click([=] {
        *worker = aqr::start_task(count_primes);
    });

    const auto cancel = aqr::button("Cancel").on_click([=] {
        worker->stop();
        status.set("Cancelled");
    });
    // --8<-- [end:start-task]

    // --8<-- [start:with-task]
    const auto write_space = ui.writer(free_space);

    const auto check_space = [write_space](std::stop_token stop) {
        do {
            write_space.set(available_space());
        } while (aqr::sleep_for(2s, stop));
    };

    const auto space =
        aqr::label([free_space] { return "Free disk space: " + free_space(); })
            .with_task(check_space);
    // --8<-- [end:with-task]

    // --8<-- [start:with-timer]
    const aqr::signal now = std::chrono::system_clock::now();

    const auto clock =
        aqr::label([now] { return std::format("{:%H:%M:%S}", aqr::to_local(now())); })
            .with_timer(1s, [now] { now.set(std::chrono::system_clock::now()); });
    // --8<-- [end:with-timer]

    // --8<-- [start:after]
    const aqr::signal reminder = std::string("No reminder set");
    const auto pending = std::make_shared<aqr::timer>();

    const auto remind = aqr::button("Remind me in 3 seconds").on_click([=] {
        reminder.set("Waiting…");
        *pending = aqr::after(3s, [reminder] { reminder.set("Time's up!"); });
    });
    // --8<-- [end:after]

    const auto buttons = aqr::row(count, cancel).spacing(8);
    const auto reminder_row =
        aqr::row(
            remind,
            aqr::label([reminder] { return reminder(); })
        )
            .spacing(8);

    const auto content =
        aqr::column(
            buttons,
            aqr::progress_indicator(progress),
            aqr::label([status] { return status(); }),
            space,
            clock,
            reminder_row
        )
            .spacing(8)
            .padding(aqr::insets::uniform(16));

    const auto shown =
        aqr::window(content)
            .title("Background work")
            .size(aqr::size{420, 260});
    return aqr::run(shown);
}
