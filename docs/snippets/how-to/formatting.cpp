import aqr;
import std;

int main(int, char**) {
    // --8<-- [start:locale]
    const aqr::signal region = std::string("System");
    const auto regions = std::vector<std::string>{"System", "en-US", "de-DE", "fr-FR", "ja-JP"};
    const auto region_choice = aqr::select(region, regions);

    const aqr::effect follow_region([region] {
        if (region() == "System") {
            aqr::use_system_locale("en-US");
        } else {
            aqr::set_locale(region());
        }
    });
    // --8<-- [end:locale]

    // --8<-- [start:numbers]
    const auto total = [] {
        return aqr::format_number(1234567.891, aqr::current_locale(), 2);
    };

    const auto price = [] {
        return aqr::format_currency(19.99L, "EUR", aqr::current_locale());
    };
    // --8<-- [end:numbers]

    // --8<-- [start:dates]
    using namespace std::chrono_literals;

    const auto release = std::chrono::year_month_day{2026y / std::chrono::December / 17};

    const auto short_date = [release] {
        return aqr::format_date(release, aqr::current_locale());
    };

    const auto long_date = [release] {
        return aqr::format_date(release, aqr::current_locale(), aqr::date_style::long_date);
    };

    const auto meeting = [] {
        return aqr::format_time(14h + 30min, aqr::current_locale());
    };

    const auto now = [] {
        const auto local = aqr::to_local(std::chrono::system_clock::now());
        const auto midnight = std::chrono::floor<std::chrono::days>(local);
        const auto minutes = std::chrono::floor<std::chrono::minutes>(local - midnight);
        return aqr::format_time(minutes, aqr::current_locale());
    };
    // --8<-- [end:dates]

    const auto content =
        aqr::column(
            region_choice,
            aqr::label(total),
            aqr::label(price),
            aqr::label(short_date),
            aqr::label(long_date),
            aqr::label(meeting),
            aqr::label(now)
        )
            .spacing(8)
            .padding(aqr::insets::uniform(16));

    const auto shown =
        aqr::window(content)
            .title("Formatting")
            .size(aqr::size{360, 320});
    return aqr::run(shown);
}
