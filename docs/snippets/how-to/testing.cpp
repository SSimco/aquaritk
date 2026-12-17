import aqr;
import std;

// --8<-- [start:check]
int failures = 0;

void check(bool passed, std::string_view what) {
    if (!passed) {
        std::println(std::cerr, "FAILED: {}", what);
        ++failures;
    }
}
// --8<-- [end:check]

// --8<-- [start:model]
void test_total() {
    const aqr::signal prices = std::vector<int>{};
    const aqr::computed<int> total([prices] {
        return std::ranges::fold_left(prices(), 0, std::plus{});
    });

    prices.set({3, 4});
    aqr::flush_updates();

    check(total() == 7, "the total adds the prices");
}
// --8<-- [end:model]

// --8<-- [start:view]
aqr::element counter_view(const aqr::signal<int>& count, const aqr::text_button& add) {
    return aqr::column(
               aqr::label([count] { return std::format("Count: {}", count()); }),
               add
    )
        .spacing(8);
}

void test_counter_view() {
    const aqr::signal count = 0;
    const auto add = aqr::button("Add").on_click([count] {
        count.set(count() + 1);
    });
    const auto view = counter_view(count, add);

    add.click();
    add.click();
    aqr::flush_updates();

    check(count() == 2, "each click adds one");
    check(view.describe() == R"(column(8)[label("Count: 2"), button("Add")])", "the label shows the count");
}
// --8<-- [end:view]

// --8<-- [start:size]
void test_layout() {
    const auto view =
        aqr::label("Hello")
            .padding(aqr::insets::uniform(10));

    const auto size = view.measure(1);
    check(size.width > 20 && size.height > 20, "the padding adds to the size");
}
// --8<-- [end:size]

// --8<-- [start:menu]
void test_menu() {
    const aqr::signal wrap = false;
    const auto item = aqr::menu_check("Wrap lines", wrap);

    item.click();
    check(wrap(), "the menu item turns wrapping on");
}
// --8<-- [end:menu]

// --8<-- [start:main]
int main() {
    test_total();
    test_counter_view();
    test_layout();
    test_menu();
    return failures == 0 ? 0 : 1;
}
// --8<-- [end:main]
