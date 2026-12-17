import aqr;
import std;

int main(int, char**) {
    using namespace std::chrono_literals;

    aqr::signal color = std::string("Green");
    aqr::signal toppings = std::vector<std::string>{"Cheese"};
    aqr::signal day = 2026y / std::chrono::November / 3d;
    aqr::signal time = std::chrono::minutes{9 * 60 + 30};
    aqr::signal twelve_hours = false;
    aqr::signal decimal_comma = false;
    aqr::signal week_from_sunday = false;
    aqr::signal city = std::string("Paris");
    aqr::signal quantity = 2;
    aqr::signal weight = 1.5;
    aqr::signal price = 12500.0;
    aqr::signal<std::optional<int>> limit{std::nullopt};
    aqr::signal<std::optional<std::chrono::year_month_day>> deadline{std::nullopt};
    aqr::signal accent = aqr::rgb(0x2f6fed);
    const std::vector<std::string> cities = {"Amsterdam", "Berlin", "Lisbon", "Madrid", "Malaga", "Paris", "Prague", "Rome", "Vienna"};

    std::vector<int> numbers(30);
    std::iota(numbers.begin(), numbers.end(), 1);

    const auto summary = [](const std::vector<std::string>& chosen) {
        if (chosen.empty()) {
            return std::string("No toppings");
        }

        if (chosen.size() == 1) {
            return chosen.front();
        }

        return std::format("{} toppings", chosen.size());
    };

    const auto content =
        aqr::column()
            .spacing(12)
            .children({
                aqr::select(color, std::vector<std::string>{"Red", "Green", "Blue", "Yellow"})
                    .accessible_name("Color")
                    .option_disabled([](const std::string& name) { return name == "Yellow"; }),
                aqr::combobox(city, cities, [](const std::string& name) { return name; })
                    .accessible_name("City")
                    .search([](std::string_view text, const std::string& name) {
                        const auto lower = [](std::string_view value) {
                            return value | std::views::transform([](char letter) { return static_cast<char>(std::tolower(static_cast<unsigned char>(letter))); }) |
                                   std::ranges::to<std::string>();
                        };
                        return lower(name).contains(lower(text));
                    }),
                aqr::select(5, numbers).accessible_name("Number"),
                aqr::multi_select(toppings, std::vector<std::string>{"Cheese", "Mushrooms", "Olives", "Peppers", "Onions"}, summary).accessible_name("Toppings"),
                aqr::date_picker(day).accessible_name("Delivery date").disabled_days([](const std::chrono::year_month_day& date) {
                    const std::chrono::weekday weekday{std::chrono::sys_days{date}};
                    return weekday == std::chrono::Saturday || weekday == std::chrono::Sunday;
                }),
                aqr::date_picker(deadline)
                    .format("%d/%m/%Y")
                    .placeholder("Deadline, as dd/mm/yyyy")
                    .accessible_name("Deadline")
                    .accessible_description("Day, month, and four-digit year"),
                aqr::time_picker(time).accessible_name("Delivery time"),
                aqr::color_picker(accent)
                    .accessible_name("Accent color")
                    .alpha()
                    .palette({aqr::rgb(0xcf222e), aqr::rgb(0xe16f24), aqr::rgb(0xbf8700), aqr::rgb(0x1a7f37), aqr::rgb(0x2f6fed), aqr::rgb(0x8250df), aqr::rgb(0x6e7781), aqr::rgb(0x1f2328)}),
                aqr::number_input(quantity).accessible_name("Quantity").min(-50).max(99).step_buttons(),
                aqr::number_input(weight).accessible_name("Weight").accessible_description("Kilograms").min(0.0).step(0.25).precision(2).suffix("kg"),
                aqr::number_input(price).accessible_name("Price").accessible_description("Dollars").min(0.0).step(100.0).precision(2).prefix("$").grouping(),
                aqr::number_input(limit).accessible_name("Limit").min(0).placeholder("No limit"),
                aqr::checkbox(twelve_hours).text("12-hour clock"),
                aqr::checkbox(week_from_sunday).text("Weeks from Sunday"),
                aqr::checkbox(decimal_comma).text("Decimal comma"),
                aqr::label([=] {
                    return std::format("{}, {}, {} toppings, {:%F}, {:%H:%M}, {} at {} kg", color(), city(), toppings().size(), day(), time(), quantity(), weight());
                }).wrap(),
            });
    const auto shown =
        aqr::window(content)
            .title("Fields")
            .size(aqr::size{480, 480});
    const aqr::effect conventions([=] {
        aqr::set_locale(aqr::locale{
            .first_weekday = week_from_sunday() ? std::chrono::Sunday : std::chrono::Monday,
            .hour_cycle = twelve_hours() ? aqr::hour_cycle::h12 : aqr::hour_cycle::h24,
            .decimal_separator = decimal_comma() ? "," : ".",
            .group_separator = decimal_comma() ? "." : ",",
        });
    });
    return aqr::run(shown);
}
