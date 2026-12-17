#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include "harness/harness.hpp"

import aqr.widgets;
import aqr.controls;
import std;
import aqr.core;
import aqr.gfx;

#include "widgets_helpers.hpp"

TEST_CASE("widgets.value_factory_types") {
    const auto nullary = aqr::as_value_factory<int>(7);
    const auto binary = aqr::as_value_factory<int, int, int>(7);
    static_assert(std::same_as<decltype(nullary), const std::function<int()>>);
    static_assert(std::same_as<decltype(binary), const std::function<int(int, int)>>);
    static_assert(aqr::contextual_value_source<int, int, int, int>);
    static_assert(aqr::contextual_value_source<std::function<int()>, int, int, int>);
    static_assert(aqr::contextual_value_source<std::function<int(int, int)>, int, int, int>);
    static_assert(aqr::contextual_value_source<std::function<int(int)>, int, int, int>);
    static_assert(!aqr::contextual_value_source<std::function<void()>, int, int, int>);
    static_assert(!aqr::contextual_value_source<std::function<int(int, int)>, int, int>);
    static_assert(!aqr::value_source<std::function<int()>, int, int, int>);
}

TEST_CASE("widgets.fixed_value_factory") {
    auto fixed = aqr::as_value_factory<int, int, int>(7);
    CHECK(fixed(2, 3) == 7);
    CHECK(fixed(4, 5) == 7);
}

TEST_CASE("widgets.mutable_value_factory") {
    auto counter = aqr::as_value_factory<int>([value = 0]() mutable { return ++value; });
    CHECK(counter() == 1);
    CHECK(counter() == 2);

    const auto factory = [value = 4]() mutable { return ++value; };
    auto copied_factory = aqr::as_value_factory<int>(factory);
    CHECK(copied_factory() == 5);
}

TEST_CASE("widgets.value_factory_arguments") {
    auto binary = aqr::as_value_factory<int, int, int>([](int left, int right) { return left + right; });
    CHECK(binary(2, 3) == 5);

    auto referenced = aqr::as_value_factory<int, int&, std::unique_ptr<int>>(
        [](int& value, std::unique_ptr<int> increment) { return value += *increment; }
    );
    int value = 4;
    CHECK(referenced(value, std::make_unique<int>(3)) == 7);
    CHECK(value == 7);
}

TEST_CASE("widgets.value_factory_conversion") {
    char text[] = "copied";
    auto converted = aqr::as_value_factory<std::string, int>(text);
    text[0] = 'X';
    CHECK(converted(1) == "copied");
    CHECK(converted(2) == "copied");
}

TEST_CASE("widgets.value_factory_ownership") {
    auto value = std::make_shared<int>(42);
    const std::weak_ptr<int> lifetime = value;
    auto owned = aqr::as_value_factory<std::shared_ptr<int>>(std::move(value));
    CHECK(!value);
    CHECK(!lifetime.expired());
    CHECK(*owned() == 42);
    CHECK(*owned() == 42);
    owned = {};
    CHECK(lifetime.expired());
}

TEST_CASE("widgets.value_factories") {
    auto constant_factory = aqr::as_value_factory<int, int, int>(11);
    CHECK(constant_factory(2, 3) == 11);
    std::function<int(int, int)> binary = [](int left, int right) { return left + right; };
    auto binary_factory = aqr::as_value_factory<int, int, int>(binary);
    CHECK(binary_factory(4, 5) == 9);
    auto owned_factory = aqr::as_value_factory<std::unique_ptr<int>>([] { return std::make_unique<int>(42); });
    CHECK(*owned_factory() == 42);
}

TEST_CASE("widgets.bound_value_factory_sources") {
    int reads = 0;
    int left = 2;
    int right = 3;
    const auto first = [&] { ++reads; return left; };
    const auto second = [&] { ++reads; return right; };

    auto fixed = aqr::bind_value_factory<int>(7, first, second);
    auto nullary = aqr::bind_value_factory<int>([value = 0]() mutable { return ++value; }, first, second);
    auto unary = aqr::bind_value_factory<int>([](int value) { return value * 2; }, first, second);
    auto binary = aqr::bind_value_factory<int>([](int a, int b) { return a + b; }, first, second);
    static_assert(std::same_as<decltype(binary), std::function<int()>>);
    CHECK(reads == 0);
    CHECK(fixed() == 7);
    CHECK(nullary() == 1);
    CHECK(nullary() == 2);
    CHECK(reads == 0);
    CHECK(unary() == 4);
    CHECK(reads == 1);
    CHECK(binary() == 5);
    CHECK(reads == 3);
    left = 4;
    right = 5;
    CHECK(binary() == 9);
    CHECK(reads == 5);
}

TEST_CASE("widgets.bound_value_factory_arguments") {
    int value = 4;
    auto increment = aqr::bind_value_factory<int>(
        [](int& current, std::unique_ptr<int> amount) { return current += *amount; },
        [&]() -> int& { return value; },
        [] { return std::make_unique<int>(3); }
    );
    CHECK(increment() == 7);
    CHECK(value == 7);
    CHECK(increment() == 10);
    CHECK(value == 10);
}

TEST_CASE("widgets.bound_value_factory_precedence") {
    int reads = 0;
    const auto source = [](int value = 7) { return value; };
    auto bound = aqr::bind_value_factory<int>(source, [&] { ++reads; return 12; });
    CHECK(bound() == 7);
    CHECK(reads == 0);
    auto explicit_argument = aqr::as_value_factory<int, int>(source);
    CHECK(explicit_argument(12) == 12);
}

TEST_CASE("widgets.contextual_value_factory") {
    auto fixed = aqr::as_contextual_value_factory<int, int, int>(7);
    auto nullary = aqr::as_contextual_value_factory<int, int, int>([value = 0]() mutable { return ++value; });
    auto prefix = aqr::as_contextual_value_factory<int, int, int>([value = 0](int next) mutable { return value += next; });
    auto binary = aqr::as_contextual_value_factory<int, int, int>([](int left, int right) { return left + right; });
    static_assert(std::same_as<decltype(prefix), std::function<int(int, int)>>);
    CHECK(fixed(2, 3) == 7);
    CHECK(nullary(2, 3) == 1);
    CHECK(nullary(4, 5) == 2);
    CHECK(prefix(2, 100) == 2);
    CHECK(prefix(3, 100) == 5);
    CHECK(binary(2, 3) == 5);

    const auto optional = [](int first = 7, int second = 10) { return first + second; };
    auto preferred = aqr::as_contextual_value_factory<int, int, int>(optional);
    CHECK(preferred(2, 100) == 12);

    int value = 4;
    auto references = aqr::as_contextual_value_factory<int, int&, std::unique_ptr<int>, int>(
        [](int& current, std::unique_ptr<int> increment) { return current += *increment; }
    );
    CHECK(references(value, std::make_unique<int>(3), 100) == 7);
    CHECK(value == 7);
}

TEST_CASE("widgets.bound_value_factory_ownership") {
    std::function<int()> bound;
    std::weak_ptr<int> source_lifetime;
    std::weak_ptr<int> argument_lifetime;
    {
        const auto source = std::make_shared<int>(4);
        const auto argument = std::make_shared<int>(3);
        source_lifetime = source;
        argument_lifetime = argument;
        bound = aqr::bind_value_factory<int>([source](int value) { return *source + value; }, [argument] { return *argument; });
    }
    CHECK(!source_lifetime.expired());
    CHECK(!argument_lifetime.expired());
    CHECK(bound() == 7);
    bound = {};
    CHECK(source_lifetime.expired());
    CHECK(argument_lifetime.expired());
}

void mouse(aqr::detail::mouse_dispatcher& input, const aqr::element& root, aqr::mouse_event_type type, aqr::point position, aqr::mouse_button button) {
    input.dispatch(root, {.type = type, .position = position, .button = button});
}

void click_at(aqr::detail::mouse_dispatcher& input, const aqr::element& root, aqr::point position, aqr::mouse_button button) {
    mouse(input, root, aqr::mouse_event_type::press, position, button);
    mouse(input, root, aqr::mouse_event_type::release, position, button);
}

TEST_CASE("widgets.mouse_clicks") {
    int clicks = 0;
    aqr::button button = aqr::button("Go").on_click([&] { ++clicks; });
    button.arrange({10, 20, 80, 30});
    aqr::detail::mouse_dispatcher input;
    const aqr::point inside{40, 30};
    const aqr::point outside{100, 60};

    mouse(input, button, aqr::mouse_event_type::release, inside, aqr::mouse_button::left);
    CHECK(clicks == 0);
    click_at(input, button, inside);
    CHECK(clicks == 1);
    mouse(input, button, aqr::mouse_event_type::release, inside, aqr::mouse_button::left);
    CHECK(clicks == 1);

    click_at(input, button, inside, aqr::mouse_button::right);
    click_at(input, button, inside, aqr::mouse_button::middle);
    CHECK(clicks == 1);

    mouse(input, button, aqr::mouse_event_type::press, outside, aqr::mouse_button::left);
    mouse(input, button, aqr::mouse_event_type::release, inside, aqr::mouse_button::left);
    CHECK(clicks == 1);
    mouse(input, button, aqr::mouse_event_type::press, inside, aqr::mouse_button::left);
    mouse(input, button, aqr::mouse_event_type::release, outside, aqr::mouse_button::left);
    CHECK(clicks == 1);

    mouse(input, button, aqr::mouse_event_type::press, inside, aqr::mouse_button::left);
    mouse(input, button, aqr::mouse_event_type::move, outside);
    mouse(input, button, aqr::mouse_event_type::move, inside);
    mouse(input, button, aqr::mouse_event_type::release, inside, aqr::mouse_button::left);
    CHECK(clicks == 2);

    for (const auto type : {aqr::mouse_event_type::leave, aqr::mouse_event_type::cancel}) {
        mouse(input, button, aqr::mouse_event_type::press, inside, aqr::mouse_button::left);
        mouse(input, button, type, inside);
        mouse(input, button, aqr::mouse_event_type::release, inside, aqr::mouse_button::left);
        CHECK(clicks == 2);
    }

    click_at(input, button, {90, 30});
    click_at(input, button, {40, 50});
    CHECK(clicks == 2);
    click_at(input, button, {89.5f, 49.5f});
    click_at(input, button, inside);
    CHECK(clicks == 4);

    aqr::button without_handler = aqr::button("Empty");
    without_handler.arrange({10, 20, 80, 30});
    click_at(input, without_handler, inside);
    CHECK(clicks == 4);
    click_at(input, aqr::element{}, inside);
}

TEST_CASE("widgets.click_handlers") {
    int clicks = 0;
    int double_clicks = 0;
    std::vector<bool> hovers;
    aqr::point clicked;
    const aqr::signal<bool> disabled(false);
    aqr::label target = aqr::label("Game")
                            .on_click([&](const aqr::mouse_event& event) {
                                ++clicks;
                                clicked = event.position;
                            })
                            .on_double_click([&](const aqr::mouse_event&) { ++double_clicks; })
                            .on_hover([&](bool inside) { hovers.push_back(inside); })
                            .disabled(disabled);
    target.arrange({10, 20, 80, 30});
    aqr::detail::mouse_dispatcher input;
    const aqr::point inside{40, 30};

    mouse(input, target, aqr::mouse_event_type::move, inside);
    CHECK(hovers == std::vector{true});
    click_at(input, target, inside);
    CHECK(clicks == 1);
    CHECK(double_clicks == 0);
    CHECK(clicked.x == 30);
    CHECK(clicked.y == 10);
    mouse(input, target, aqr::mouse_event_type::press, inside, aqr::mouse_button::left);
    CHECK(double_clicks == 1);
    CHECK(clicks == 1);
    mouse(input, target, aqr::mouse_event_type::release, inside, aqr::mouse_button::left);
    CHECK(clicks == 2);
    click_at(input, target, inside);
    CHECK(clicks == 3);
    CHECK(double_clicks == 1);

    click_at(input, target, inside, aqr::mouse_button::right);
    CHECK(clicks == 3);
    mouse(input, target, aqr::mouse_event_type::press, {80, 30}, aqr::mouse_button::left);
    mouse(input, target, aqr::mouse_event_type::release, {200, 30}, aqr::mouse_button::left);
    CHECK(clicks == 3);
    CHECK(double_clicks == 1);
    CHECK(hovers == std::vector{true, false});

    mouse(input, target, aqr::mouse_event_type::move, inside);
    disabled.set(true);
    aqr::flush_updates();
    CHECK(hovers == std::vector{true, false, true, false});
    click_at(input, target, inside);
    CHECK(clicks == 3);

    int row_clicks = 0;
    int button_clicks = 0;
    aqr::button control = aqr::button("Play").on_click([&] { ++button_clicks; });
    std::vector<bool> card_hovers;
    aqr::label title = aqr::label("Title");
    aqr::row card = aqr::row(control, title)
                        .spacing(20)
                        .alignment(aqr::main_alignment::start)
                        .on_click([&](const aqr::mouse_event&) { ++row_clicks; })
                        .on_hover([&](bool inside) { card_hovers.push_back(inside); });
    card.arrange({0, 0, 300, 40});
    const aqr::rect control_bounds = aqr::detail::element_access::node_of(control)->bounds();
    const aqr::rect title_bounds = aqr::detail::element_access::node_of(title)->bounds();
    const aqr::point gap{control_bounds.x + control_bounds.width + 10, control_bounds.y + 2};
    aqr::detail::mouse_dispatcher card_input;
    click_at(card_input, card, {control_bounds.x + 2, control_bounds.y + 2});
    CHECK(button_clicks == 1);
    CHECK(row_clicks == 0);
    click_at(card_input, card, {title_bounds.x + 2, title_bounds.y + 2});
    CHECK(button_clicks == 1);
    CHECK(row_clicks == 1);
    click_at(card_input, card, gap);
    click_at(card_input, card, {290, 20});
    CHECK(row_clicks == 3);
    CHECK(aqr::detail::element_access::node_of(card)->hit_test(gap) == aqr::detail::element_access::node_of(card));

    mouse(card_input, card, aqr::mouse_event_type::move, {control_bounds.x + 2, control_bounds.y + 2});
    mouse(card_input, card, aqr::mouse_event_type::move, gap);
    mouse(card_input, card, aqr::mouse_event_type::move, {title_bounds.x + 2, title_bounds.y + 2});
    CHECK(card_hovers == std::vector{true});
    mouse(card_input, card, aqr::mouse_event_type::move, {310, 20});
    CHECK(card_hovers == std::vector{true, false});

    const aqr::signal values = std::vector{1};
    aqr::row listed = aqr::row(aqr::each(values, [](int value) { return value; }, [](aqr::signal<int>) { return aqr::label("Item"); }));
    listed.arrange({0, 0, 300, 40});
    CHECK(aqr::detail::element_access::node_of(listed)->hit_test({290, 20}) == aqr::detail::element_access::node_of(listed));
}

template <class Control>
concept has_text_setter = requires(const Control& control) { control.text("Text"); };

template <class Control, class Source>
concept accepts_button_icon = requires(const Control& control, Source source) { control.icon(source); };

template <class Control, class Source>
concept accepts_style_source = requires(const Control& control, Source source) { control.style(source); };

TEST_CASE("widgets.button_content_types") {
    aqr::button text("Text");
    aqr::button content(aqr::label("Content"));
    using text_type = decltype(text);
    using content_type = decltype(content);
    using icon_factory = std::function<aqr::image_content()>;
    using state_icon_factory = std::function<aqr::image_content(const aqr::widget_state&)>;
    STATIC_REQUIRE((std::same_as<text_type, aqr::text_button>));
    STATIC_REQUIRE((std::same_as<content_type, aqr::content_button>));
    STATIC_REQUIRE((std::same_as<decltype(aqr::button(std::declval<aqr::element>())), content_type>));
    STATIC_REQUIRE_FALSE(has_text_setter<text_type>);
    STATIC_REQUIRE_FALSE(has_text_setter<content_type>);
    STATIC_REQUIRE((accepts_button_icon<text_type, aqr::svg_document>));
    STATIC_REQUIRE((accepts_button_icon<text_type, icon_factory>));
    STATIC_REQUIRE_FALSE((accepts_button_icon<text_type, state_icon_factory>));
    STATIC_REQUIRE_FALSE((accepts_button_icon<content_type, aqr::svg_document>));
    STATIC_REQUIRE_FALSE((accepts_button_icon<content_type, icon_factory>));
    STATIC_REQUIRE_FALSE((accepts_button_icon<content_type, state_icon_factory>));
    STATIC_REQUIRE_FALSE((std::constructible_from<text_type, aqr::element>));
    STATIC_REQUIRE_FALSE((std::constructible_from<content_type, std::string>));
    STATIC_REQUIRE_FALSE((std::convertible_to<content_type, text_type>));
    using theme_style_factory = std::function<aqr::button_style(const aqr::theme&)>;
    using state_style_factory = std::function<aqr::button_style(const aqr::theme&, const aqr::widget_state&)>;
    STATIC_REQUIRE_FALSE((accepts_style_source<text_type, theme_style_factory>));
    STATIC_REQUIRE_FALSE((accepts_style_source<text_type, state_style_factory>));

    using configured_content_type = decltype(std::declval<content_type>()
                                                 .style(aqr::button_style{})
                                                 .on_click(std::function<void()>{})
                                                 .click_on_press()
                                                 .disabled(true)
                                                 .tooltip("Open"));
    STATIC_REQUIRE((std::same_as<configured_content_type, content_type>));
}

TEST_CASE("widgets.observe_state_lifetime") {
    std::optional<aqr::read_only_signal<aqr::widget_state>> saved;
    std::weak_ptr<aqr::detail::node> lifetime;
    {
        const auto button = aqr::button("Play");
        const auto source = button.observe_state();
        saved = source;
        lifetime = aqr::detail::element_access::node_of(button);
        STATIC_REQUIRE((std::same_as<decltype(button.observe_state()), aqr::read_only_signal<aqr::widget_state>>));
        CHECK(source() == aqr::widget_state{});
        button.style([source] {
            const auto theme = aqr::current_theme();
            return aqr::button_style{.background = source().hovered ? theme.colors.accent : theme.colors.control};
        });
        button.measure(1);
    }
    CHECK(lifetime.expired());
    REQUIRE(saved.has_value());
    CHECK((*saved)() == aqr::widget_state{});
}

TEST_CASE("widgets.content_button") {
    int clicks = 0;
    int double_clicks = 0;
    aqr::signal caption = std::string("Mountain Rally");
    aqr::label title = aqr::label(caption);
    aqr::label region = aqr::label("Europe");
    const auto content = aqr::row(title, region).spacing(10).alignment(aqr::main_alignment::start);
    aqr::button card = aqr::button(content).on_click([&] { ++clicks; }).on_double_click([&](const aqr::mouse_event&) { ++double_clicks; });
    CHECK(card.describe().starts_with("button[row(10"));
    const auto padding = aqr::control_metrics{}.control_padding;
    CHECK(card.measure(1).width == content.measure(1).width + padding.start + padding.end);

    card.arrange({0, 0, 300, 40});
    const aqr::rect title_bounds = aqr::detail::element_access::node_of(title)->bounds();
    CHECK(title_bounds.x == padding.start);
    CHECK(title_bounds.y >= padding.top);
    const aqr::point on_title{title_bounds.x + 2, title_bounds.y + 2};
    CHECK(card.hit_test(on_title) == aqr::detail::element_access::node_of(title));
    CHECK(card.hit_test({1, 1}) == aqr::detail::element_access::node_of(card));

    aqr::detail::mouse_dispatcher input;
    click_at(input, card, on_title);
    CHECK(clicks == 1);
    CHECK(double_clicks == 0);
    mouse(input, card, aqr::mouse_event_type::press, on_title, aqr::mouse_button::left);
    CHECK(double_clicks == 1);
    mouse(input, card, aqr::mouse_event_type::release, on_title, aqr::mouse_button::left);
    CHECK(clicks == 2);
    click_at(input, card, {295, 20});
    CHECK(clicks == 3);
    CHECK(double_clicks == 1);

    card.click();
    CHECK(clicks == 4);
    card.disabled(true);
    aqr::flush_updates();
    card.click();
    CHECK(clicks == 4);

    caption.set("Harbor Lights");
    aqr::flush_updates();
    CHECK(card.describe().find("Harbor Lights") != std::string::npos);
}

TEST_CASE("widgets.mouse_tree") {
    int first_clicks = 0;
    int second_clicks = 0;
    int third_clicks = 0;
    aqr::button first = aqr::button("First").on_click([&] { ++first_clicks; });
    aqr::button second = aqr::button("Second").on_click([&] { ++second_clicks; });
    aqr::button third = aqr::button("Third").on_click([&] { ++third_clicks; });
    aqr::label caption = aqr::label("Action");
    const auto first_size = first.measure(2);
    const auto second_size = second.measure(2);
    const auto third_size = third.measure(2);
    const auto caption_size = caption.measure(2);
    const float first_row_height = std::max(first_size.height, second_size.height);
    const float second_row_height = std::max(caption_size.height, third_size.height);
    const aqr::window shown = aqr::window(aqr::column({
                                                          aqr::row(first, second).spacing(8).alignment(aqr::main_alignment::start),
                                                          aqr::row(caption, third).spacing(8).alignment(aqr::main_alignment::start),
                                                      })
                                              .spacing(10)
                                              .alignment(aqr::main_alignment::start))
                                  .padding(aqr::insets::uniform(16))
                                  .size(aqr::size{600, 400});
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 2);
    aqr::paint_window(shown, shown.size(), frame);
    aqr::detail::mouse_dispatcher input;
    const aqr::point first_center{16 + first_size.width / 2, 16 + first_row_height / 2};
    const aqr::point second_center{16 + first_size.width + 8 + second_size.width / 2, 16 + first_row_height / 2};
    const aqr::point third_center{16 + caption_size.width + 8 + third_size.width / 2, 16 + first_row_height + 10 + second_row_height / 2};

    click_at(input, shown.content(), first_center);
    click_at(input, shown.content(), second_center);
    click_at(input, shown.content(), third_center);
    CHECK(first_clicks == 1);
    CHECK(second_clicks == 1);
    CHECK(third_clicks == 1);

    click_at(input, shown.content(), {2, 2});
    click_at(input, shown.content(), {16 + first_size.width + 4, first_center.y});
    click_at(input, shown.content(), {first_center.x, 16 + first_row_height + 5});
    CHECK(first_clicks == 1);
    CHECK(second_clicks == 1);
    CHECK(third_clicks == 1);

    mouse(input, shown.content(), aqr::mouse_event_type::press, first_center, aqr::mouse_button::left);
    mouse(input, shown.content(), aqr::mouse_event_type::move, second_center);
    mouse(input, shown.content(), aqr::mouse_event_type::release, second_center, aqr::mouse_button::left);
    CHECK(first_clicks == 1);
    CHECK(second_clicks == 1);

    mouse(input, shown.content(), aqr::mouse_event_type::press, first_center, aqr::mouse_button::left);
    mouse(input, shown.content(), aqr::mouse_event_type::release, first_center, aqr::mouse_button::right);
    mouse(input, shown.content(), aqr::mouse_event_type::release, first_center, aqr::mouse_button::left);
    CHECK(first_clicks == 2);
    CHECK(second_clicks == 1);
}

TEST_CASE("widgets.mouse_overlap") {
    int first_clicks = 0;
    int last_clicks = 0;
    aqr::button first = aqr::button("Go").on_click([&] { ++first_clicks; });
    aqr::button last = aqr::button("Go").on_click([&] { ++last_clicks; });
    const auto size = first.measure(1);
    aqr::element root = aqr::row({first, last}).spacing(-size.width);
    root.measure(1);
    root.arrange({0, 0, size.width, size.height});
    aqr::detail::mouse_dispatcher input;
    click_at(input, root, {size.width / 2, size.height / 2});
    CHECK(first_clicks == 0);
    CHECK(last_clicks == 1);
}

TEST_CASE("widgets.column_constructors") {
    static_assert(std::constructible_from<aqr::column>);
    static_assert(std::constructible_from<aqr::column, aqr::element>);
    static_assert(std::constructible_from<aqr::column, aqr::text_button, aqr::label, aqr::checkbox>);
    static_assert(!std::constructible_from<aqr::column, int>);
    static_assert(!std::constructible_from<aqr::column, aqr::element, int>);

    CHECK(aqr::column().describe() == "column(0)[]");
    CHECK(aqr::column({}).describe() == "column(0)[]");
    CHECK(aqr::column(aqr::label("Only")).describe() == "column(0)[label(\"Only\")]");

    const auto first = aqr::button("First");
    const auto second = aqr::label("Second");
    auto column = aqr::column(first, second, aqr::checkbox(false)).spacing(4);
    const auto expected = aqr::column({first, second, aqr::checkbox(false)}).spacing(4).describe();
    CHECK(column.describe() == expected);

    aqr::column copied(column);
    copied.spacing(8);
    CHECK(column.describe() == copied.describe());
    const aqr::column& constant = column;
    aqr::column copied_constant(constant);
    copied_constant.spacing(12);
    CHECK(column.describe() == copied_constant.describe());
    const auto before_move = copied.describe();
    aqr::column moved(std::move(copied));
    CHECK(moved.describe() == before_move);
}

TEST_CASE("widgets.row_constructors") {
    static_assert(std::constructible_from<aqr::row>);
    static_assert(std::constructible_from<aqr::row, aqr::element>);
    static_assert(std::constructible_from<aqr::row, aqr::text_button, aqr::label, aqr::checkbox>);
    static_assert(!std::constructible_from<aqr::row, int>);
    static_assert(!std::constructible_from<aqr::row, aqr::element, int>);

    CHECK(aqr::row().describe() == "row(0)[]");
    CHECK(aqr::row({}).describe() == "row(0)[]");
    CHECK(aqr::row(aqr::label("Only")).describe() == "row(0)[label(\"Only\")]");

    const auto first = aqr::button("First");
    const auto second = aqr::label("Second");
    auto row = aqr::row(first, second, aqr::checkbox(false)).spacing(4);
    const auto expected = aqr::row({first, second, aqr::checkbox(false)}).spacing(4).describe();
    CHECK(row.describe() == expected);

    aqr::row copied(row);
    copied.spacing(8);
    CHECK(row.describe() == copied.describe());
    const aqr::row& constant = row;
    aqr::row copied_constant(constant);
    copied_constant.spacing(12);
    CHECK(row.describe() == copied_constant.describe());
    const auto before_move = copied.describe();
    aqr::row moved(std::move(copied));
    CHECK(moved.describe() == before_move);
}

void expect_background(const aqr::text_button& button, aqr::glyph_atlas& atlas, aqr::color expected) {
    aqr::canvas frame(atlas, 1);
    button.paint(frame);
    CHECK(!frame.instances().empty());

    if (frame.instances().empty()) {
        return;
    }

    const auto& drawn = frame.instances().front();
    CHECK(drawn.color[0] == expected.r);
    CHECK(drawn.color[1] == expected.g);
    CHECK(drawn.color[2] == expected.b);
    CHECK(drawn.color[3] == expected.a);
}

void expect_widget_color(const aqr::element& widget, aqr::glyph_atlas& atlas, std::size_t index, aqr::color expected) {
    aqr::canvas frame(atlas, 1);
    widget.paint(frame);
    CHECK(frame.instances().size() > index);

    if (frame.instances().size() <= index) {
        return;
    }

    const auto& drawn = frame.instances()[index];
    CHECK(drawn.color[0] == expected.r);
    CHECK(drawn.color[1] == expected.g);
    CHECK(drawn.color[2] == expected.b);
    CHECK(drawn.color[3] == expected.a);
}

TEMPLATE_TEST_CASE("widgets.container_mount_replaces_children", "", aqr::row, aqr::column) {
    using Container = TestType;

    for (const bool mounted : {false, true}) {
        Container parent;
        aqr::signal source = aqr::light_theme();

        if (mounted) {
            aqr::detail::element_access::mount(parent, source);
        }

        std::array<int, 3> calls{};
        auto token = std::make_shared<int>(0);
        const std::weak_ptr<int> removed_lifetime = token;
        auto replacement = aqr::button("Replacement").style([&]() {
            const auto theme = aqr::current_theme();
            ++calls[2];
            return aqr::resolve_style(aqr::button_style{}, theme);
        });
        aqr::element first = aqr::button("First").style([&]() {
            const auto theme = aqr::current_theme();
            ++calls[0];
            parent.children({replacement});
            CHECK(!removed_lifetime.expired());
            return aqr::resolve_style(aqr::button_style{}, theme);
        });
        aqr::element second = aqr::button("Second").style([&, token = std::move(token)]() {
            const auto theme = aqr::current_theme();
            ++calls[1];
            return aqr::resolve_style(aqr::button_style{}, theme);
        });

        parent.children({std::move(first), std::move(second)});

        if (!mounted) {
            aqr::detail::element_access::mount(parent, source);
        }

        CHECK(calls == std::array{1, 1, 1});
        CHECK(removed_lifetime.expired());
        CHECK(parent.describe().find("Replacement") != std::string::npos);
        CHECK(parent.describe().find("First") == std::string::npos);
        CHECK(parent.describe().find("Second") == std::string::npos);

        source.set(aqr::dark_theme());
        aqr::flush_updates();
        CHECK(calls == std::array{1, 1, 2});
    }
}

struct preparing_node : measured_node {
    std::function<void()> on_prepare;

    void prepare() override { on_prepare(); }
};

TEMPLATE_TEST_CASE("widgets.container_prepare_replaces_children", "", aqr::row, aqr::column) {
    using Container = TestType;

    Container parent;
    std::vector<int> calls;
    auto first = std::make_shared<preparing_node>();
    auto second = std::make_shared<preparing_node>();
    auto replacement = std::make_shared<preparing_node>();
    const std::weak_ptr<preparing_node> removed_lifetime = second;
    first->on_prepare = [&] {
        calls.push_back(1);
        parent.children({aqr::element(replacement)});
        CHECK(!removed_lifetime.expired());
    };
    second->on_prepare = [&] { calls.push_back(2); };
    replacement->on_prepare = [&] { calls.push_back(3); };
    parent.children({aqr::element(std::move(first)), aqr::element(std::move(second))});

    aqr::detail::element_access::prepare(parent);
    CHECK(calls == std::vector{1, 2});
    CHECK(removed_lifetime.expired());

    aqr::detail::element_access::prepare(parent);
    CHECK(calls == std::vector{1, 2, 3});
}

bool same_color(aqr::color left, aqr::color right) {
    return left.r == right.r && left.g == right.g && left.b == right.b && left.a == right.a;
}

void paint_isolated_widget(const aqr::element& widget, const aqr::detail::inherited_values& inherited, aqr::glyph_atlas& atlas) {
    aqr::detail::element_access::mount(widget, inherited);
    aqr::flush_updates();
    aqr::detail::element_access::prepare(widget);
    widget.measure(1);
    widget.arrange({16, 16, 768, 568});
    aqr::canvas frame(atlas, 1);
    widget.paint(frame);
    aqr::detail::element_access::updates(widget)->needs_paint = false;
}

void paint_isolated_widget(const aqr::element& widget, const aqr::signal<aqr::theme>& source, aqr::glyph_atlas& atlas) {
    paint_isolated_widget(widget, aqr::detail::inherited_values{}.with(source), atlas);
}

void paint_isolated_widget(const aqr::element& widget, const aqr::signal<aqr::theme>& source, const aqr::signal<aqr::control_metrics>& metrics, aqr::glyph_atlas& atlas) {
    paint_isolated_widget(widget, aqr::detail::inherited_values{}.with(source).with(metrics), atlas);
}

TEST_CASE("widgets.label_fixed_style_sources") {
    aqr::signal source = aqr::light_theme();
    auto style = aqr::resolve_style(aqr::label_style{}, aqr::default_theme());
    style.text.fill = aqr::rgb(0x123456);
    style.min_width = 240;
    aqr::label fixed = aqr::label(std::string("X")).style(style);
    const std::array controls{fixed};
    const auto initial_size = fixed.measure(1);
    aqr::glyph_atlas atlas;

    for (const auto& control : controls) {
        CHECK(control.measure(1).width == style.min_width);
        paint_isolated_widget(control, source, atlas);
        const auto updates = aqr::detail::element_access::updates(control);
        CHECK(!updates->needs_layout);
        CHECK(!updates->needs_paint);
    }

    source.update([](aqr::theme& theme) {
        theme.colors.text = aqr::rgb(0xabcdef);
        theme.font_size += 12;
    });
    aqr::flush_updates();

    for (const auto& control : controls) {
        const auto updates = aqr::detail::element_access::updates(control);
        CHECK(!updates->needs_layout);
        CHECK(updates->needs_paint);
        const auto size = control.measure(1);
        CHECK(size.width == style.min_width);
        CHECK(size.height == initial_size.height);

        if (aqr::font::find(*style.text.family)) {
            expect_widget_color(control, atlas, 0, *style.text.fill);
        }
    }
}

TEST_CASE("widgets.label_lines") {
    if (!aqr::font::find(aqr::default_theme().font_family)) {
        return;
    }

    const aqr::label single = aqr::label("one two three");
    const aqr::label broken = aqr::label("one\ntwo");
    const float line = single.measure(1).height;
    CHECK(broken.measure(1).height == 2 * line);
    const auto fixed = single.measure_width(1);
    CHECK(fixed.min == fixed.preferred);
    CHECK(single.measure_height(10, 1).preferred == line);

    const aqr::label wrapped = aqr::label("one two three").wrap();
    CHECK(wrapped.describe() == "label(\"one two three\", wraps)");
    const auto width = wrapped.measure_width(1);
    CHECK(width.preferred == fixed.preferred);
    CHECK(width.min > 0);
    CHECK(width.min < width.preferred);
    CHECK(wrapped.measure_height(width.preferred, 1).preferred == line);
    CHECK(wrapped.measure_height(width.min, 1).preferred == 3 * line);

    wrapped.arrange({0, 0, width.min, 3 * line});
    aqr::glyph_atlas atlas;
    aqr::canvas painted(atlas, 1);
    wrapped.paint(painted);
    std::set<int> rows;

    for (const auto& instance : painted.instances()) {
        rows.insert(static_cast<int>((instance.rect[1] + instance.rect[3] / 2) / line));
    }

    CHECK((rows == std::set<int>{0, 1, 2}));
}

std::vector<float> line_starts(const aqr::canvas& frame, float line) {
    std::map<int, float> starts;

    for (const auto& instance : frame.instances()) {
        const int row = static_cast<int>((instance.rect[1] + instance.rect[3] / 2) / line);
        const auto [at, added] = starts.try_emplace(row, instance.rect[0]);

        if (!added) {
            at->second = std::min(at->second, instance.rect[0]);
        }
    }

    return std::views::values(starts) | std::ranges::to<std::vector>();
}

TEST_CASE("widgets.label_alignment") {
    if (!aqr::font::find(aqr::default_theme().font_family)) {
        return;
    }

    const auto painted = [](const aqr::label& text, float width) {
        const auto size = text.measure(1);
        text.arrange({10, 0, width, size.height * 2});
        aqr::glyph_atlas atlas;
        aqr::canvas frame(atlas, 1);
        text.paint(frame);
        return line_starts(frame, text.measure_height(width, 1).preferred / 2);
    };
    const aqr::label start = aqr::label("ab\nabcd");
    const float wide = start.measure(1).width;
    const float between = std::round((aqr::label("ab").measure(1).width + wide) / 2);
    const auto at_start = painted(start, 200);
    CHECK(at_start.size() == 2);
    CHECK(at_start[0] == at_start[1]);
    CHECK(start.describe() == R"(label("ab\nabcd"))");

    const aqr::label centered = aqr::label("ab\nabcd").alignment(aqr::text_alignment::center);
    CHECK(centered.describe() == R"(label("ab\nabcd", aligned center))");
    const auto at_center = painted(centered, 200);
    const aqr::label ended = aqr::label("ab\nabcd").alignment(aqr::text_alignment::end);
    const auto at_end = painted(ended, 200);

    if (at_start.size() != 2 || at_center.size() != 2 || at_end.size() != 2) {
        CHECK(false);
        return;
    }

    CHECK(at_center[1] - at_start[1] == std::round((200 - wide) / 2));
    CHECK(at_end[1] - at_start[1] == std::round(200 - wide));
    CHECK(at_center[0] - at_start[0] > at_center[1] - at_start[1]);
    CHECK(at_end[0] - at_start[0] > at_end[1] - at_start[1]);

    aqr::signal alignment = aqr::text_alignment::center;
    aqr::label_style style;
    style.alignment = aqr::text_alignment::end;
    const aqr::label styled = aqr::label("ab\nabcd").style(style);
    CHECK(painted(styled, 200) == at_end);
    CHECK(styled.describe() == R"(label("ab\nabcd", aligned end))");
    const aqr::label following = aqr::label("ab\nabcd").alignment(alignment);
    CHECK(painted(following, 200) == at_center);
    alignment.set(aqr::text_alignment::start);
    aqr::flush_updates();
    CHECK(painted(following, 200) == at_start);

    const auto narrow = painted(ended, between);
    CHECK(narrow.size() == 2);
    CHECK(narrow[1] == at_start[1]);
    CHECK(narrow[0] > at_start[0]);
}

TEST_CASE("widgets.label_clips_overflow") {
    if (!aqr::font::find(aqr::default_theme().font_family)) {
        return;
    }

    const aqr::label text = aqr::label("overflowing text").padding(aqr::insets{2, 2, 2, 2});
    const auto size = text.measure(1);
    const auto painted = [&](aqr::rect bounds) {
        text.measure(1);
        text.arrange(bounds);
        aqr::glyph_atlas atlas;
        aqr::canvas frame(atlas, 1);
        text.paint(frame);
        return frame;
    };

    const auto fits = painted({5, 5, size.width, size.height});
    CHECK(!fits.instances().empty());
    CHECK(std::ranges::none_of(fits.batches(), [](const auto& batch) { return batch.clip.has_value(); }));

    for (const aqr::rect bounds : {aqr::rect{5, 5, size.width / 2, size.height}, aqr::rect{5, 5, size.width, size.height / 2}}) {
        const auto frame = painted(bounds);
        const auto batches = frame.batches();
        CHECK((!batches.empty() && std::ranges::all_of(batches, [&](const auto& batch) {
            return batch.clip && batch.clip->x == bounds.x && batch.clip->y == bounds.y && batch.clip->width == bounds.width && batch.clip->height == bounds.height;
        })));
    }

    const aqr::label centered = aqr::label("overflowing text").alignment(aqr::text_alignment::center);
    centered.measure(1);
    centered.arrange({0, 0, size.width / 2, size.height});
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    centered.paint(frame);
    CHECK((frame.batches().size() == 1 && frame.batches()[0].clip && frame.batches()[0].clip->width == size.width / 2));
}

std::vector<std::array<float, 4>> label_glyphs(const aqr::label& text, aqr::rect bounds) {
    text.measure(1);
    text.arrange(bounds);
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    text.paint(frame);
    std::vector<std::array<float, 4>> result;

    for (const auto& instance : frame.instances()) {
        if (instance.shape[2] == aqr::detail::kind_glyph) {
            result.push_back(instance.rect);
        }
    }

    std::ranges::sort(result, {}, [](const auto& glyph) { return glyph[0]; });
    INFO(text.describe());
    CHECK(std::ranges::none_of(frame.batches(), [](const auto& batch) { return batch.clip.has_value(); }));
    return result;
}

TEST_CASE("widgets.label_justify") {
    if (!aqr::font::find(aqr::default_theme().font_family)) {
        return;
    }

    const float width = std::ceil(aqr::label("one two three").measure(1).width) + 6;
    const aqr::rect bounds{0, 0, width, 200};
    const auto lines_of = [&](const aqr::label& text) {
        std::map<float, std::vector<std::array<float, 4>>> lines;

        for (const auto& glyph : label_glyphs(text, bounds)) {
            lines[glyph[1] + glyph[3]].push_back(glyph);
        }

        std::vector<std::vector<std::array<float, 4>>> result;

        for (auto& [bottom, glyphs] : lines) {
            result.push_back(std::move(glyphs));
        }

        return result;
    };
    const auto plain = lines_of(aqr::label("one two three four five").wrap());
    const aqr::signal alignment = aqr::text_alignment::justify;
    const aqr::label justified = aqr::label("one two three four five").wrap().alignment(alignment);
    CHECK(justified.describe().contains("justified"));
    const auto stretched = lines_of(justified);
    REQUIRE(plain.size() == 2);
    REQUIRE(stretched.size() == 2);
    REQUIRE(plain[0].size() == stretched[0].size());
    CHECK(std::abs(stretched[0].front()[0] - plain[0].front()[0]) < 0.5f);
    const float moved = stretched[0].back()[0] - plain[0].back()[0];
    CHECK(moved > 5);
    CHECK(moved < 7.5f);
    CHECK(stretched[1] == plain[1]);

    alignment.set(aqr::text_alignment::start);
    aqr::flush_updates();
    CHECK(lines_of(justified) == plain);
    alignment.set(aqr::text_alignment::justify);
    aqr::flush_updates();
    CHECK(lines_of(justified) == stretched);

    aqr::label_style style;
    style.alignment = aqr::text_alignment::justify;
    CHECK(lines_of(aqr::label("one two three four five").wrap().style(style)) == stretched);
}

TEST_CASE("widgets.label_ellipsis") {
    if (!aqr::font::find(aqr::default_theme().font_family)) {
        return;
    }

    const std::string letters = "abcdefghijklmnop";
    const auto full = aqr::label(letters).measure(1);
    const float dots = aqr::label("\u2026").measure(1).width;
    const auto ended = aqr::label(letters).overflow(aqr::text_overflow::ellipsis);
    CHECK(ended.describe() == R"(label("abcdefghijklmnop", ellipsis))");

    const auto width = ended.measure_width(1);
    CHECK(width.min == dots);
    CHECK(width.preferred == full.width);

    CHECK(label_glyphs(ended, {0, 0, full.width, full.height}).size() == letters.size());

    const aqr::rect half{10, 0, std::round(full.width / 2), full.height};
    const auto inside = [&](const auto& glyphs) {
        return std::ranges::all_of(glyphs, [&](const auto& glyph) { return glyph[0] >= half.x - 1 && glyph[0] + glyph[2] <= half.x + half.width + 1; });
    };
    const auto at_end = label_glyphs(ended, half);
    CHECK(at_end.size() > 2);
    CHECK(at_end.size() < letters.size());
    CHECK(inside(at_end));
    const auto at_start = label_glyphs(aqr::label(letters).overflow(aqr::text_overflow::start_ellipsis), half);
    CHECK(at_start.size() > 2);
    CHECK(at_start.size() < letters.size());
    CHECK(inside(at_start));
    const auto in_middle = label_glyphs(aqr::label(letters).overflow(aqr::text_overflow::middle_ellipsis), half);
    CHECK(in_middle.size() > 2);
    CHECK(in_middle.size() < letters.size());
    CHECK(inside(in_middle));

    if (at_end.size() > 2 && at_start.size() > 2 && in_middle.size() > 2) {
        const auto ellipsis = at_end.back();
        CHECK(at_start.front()[2] == ellipsis[2]);
        CHECK(at_start.back()[2] != ellipsis[2]);
        const auto between = std::ranges::find(in_middle, ellipsis[2], [](const auto& glyph) { return glyph[2]; });
        CHECK(between != in_middle.begin());
        CHECK(between != in_middle.end());
        CHECK(between != std::prev(in_middle.end()));
    }

    CHECK(label_glyphs(ended, {0, 0, dots, full.height}).size() == 1);

    aqr::label_style style;
    style.overflow = aqr::text_overflow::start_ellipsis;
    const auto styled = aqr::label(letters).style(style);
    styled.measure(1);
    CHECK(styled.describe() == R"(label("abcdefghijklmnop", start ellipsis))");
    aqr::signal mode = aqr::text_overflow::clip;
    const auto following = aqr::label(letters).overflow(mode);
    CHECK(following.measure_width(1).min == full.width);
    mode.set(aqr::text_overflow::middle_ellipsis);
    aqr::flush_updates();
    CHECK(following.measure_width(1).min == dots);
    CHECK(following.text() == letters);
}

namespace {

struct marquee_fixture {
    aqr::label text;
    aqr::size full;
    aqr::rect bounds;
    aqr::glyph_atlas atlas;
    std::chrono::steady_clock::time_point epoch = std::chrono::steady_clock::now();

    explicit marquee_fixture(aqr::label text) : text(std::move(text)) {
        full = this->text.measure(1);
        bounds = {10, 4, std::round(full.width / 2), full.height};
        this->text.arrange(bounds);
    }

    ~marquee_fixture() { node_of(text)->unmount(); }

    aqr::canvas paint() {
        aqr::flush_updates();
        aqr::canvas frame(atlas, 1);
        text.paint(frame);
        return frame;
    }

    aqr::canvas at(double seconds) {
        aqr::advance_animations(epoch + std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(seconds)));
        return paint();
    }

    void hover() {
        node_of(text)->on_mouse({.type = aqr::mouse_event_type::enter, .position = {bounds.x + 2, bounds.y + 2}});
        paint();
        at(0);
    }

    aqr::a11y::text_line line() const {
        aqr::a11y::node described;
        node_of(text)->describe_accessibility(described);
        REQUIRE(described.text.has_value());
        REQUIRE(described.text->lines.size() == 1);
        CHECK(described.name == text.text());
        CHECK(described.text->value == text.text());
        return described.text->lines.front();
    }
};

std::vector<std::array<float, 4>> marquee_glyphs(const aqr::canvas& frame) {
    std::vector<std::array<float, 4>> result;

    for (const auto& instance : frame.instances()) {
        if (instance.shape[2] == aqr::detail::kind_glyph) {
            result.push_back(instance.rect);
        }
    }

    return result;
}

}

TEST_CASE("widgets.label_marquee_hover") {
    if (!aqr::font::find(aqr::default_theme().font_family)) {
        return;
    }

    marquee_fixture app(aqr::label("abcdefghijklmnop").overflow(aqr::text_overflow::ellipsis).marquee());
    CHECK(app.text.describe() == R"(label("abcdefghijklmnop", ellipsis, marquee))");
    const auto idle = marquee_glyphs(app.paint());
    CHECK(app.line().bounds.width < app.full.width);
    app.hover();
    CHECK(marquee_glyphs(app.at(0.5)) == idle);

    const auto first = app.at(0.75);
    CHECK(!marquee_glyphs(first).empty());
    CHECK(app.line().bounds.width == app.full.width);
    const float start = app.line().bounds.x;
    const auto moved = app.at(1.25);
    CHECK(std::abs(app.line().bounds.x - start + 15) < 0.01f);
    REQUIRE(!moved.batches().empty());
    CHECK(std::ranges::all_of(moved.batches(), [&](const auto& batch) { return batch.clip && same_rect(*batch.clip, app.bounds); }));

    const double travel = (app.full.width - app.bounds.width) / 30.0;
    app.at(0.75 + travel + 0.25);
    const float end = app.line().bounds.x;
    CHECK(std::abs(end + app.full.width - app.bounds.x - app.bounds.width) < 0.01f);
    app.at(0.75 + travel + 0.5);
    CHECK(app.line().bounds.x == end);
    app.at(0.75 + travel + 1.25);
    CHECK(std::abs(app.line().bounds.x - end - 15) < 0.01f);

    node_of(app.text)->on_mouse({.type = aqr::mouse_event_type::leave});
    CHECK(marquee_glyphs(app.paint()) == idle);
    CHECK(app.line().bounds.width < app.full.width);
    CHECK(!aqr::animations_running());
}

TEST_CASE("widgets.label_marquee_keyboard_focus") {
    if (!aqr::font::find(aqr::default_theme().font_family)) {
        return;
    }

    marquee_fixture app(aqr::label("abcdefghijklmnop").overflow(aqr::text_overflow::middle_ellipsis).marquee());
    const auto idle = marquee_glyphs(app.paint());
    CHECK(node_of(app.text)->tab_stop());
    CHECK(press(app.text, aqr::key::tab));
    CHECK(node_of(app.text)->focus_visible());
    app.paint();
    app.at(0);
    app.at(1);
    CHECK(app.line().bounds.width == app.full.width);
    const auto updates = aqr::detail::element_access::updates(app.text);
    aqr::detail::set_focus(*updates, nullptr);
    CHECK(marquee_glyphs(app.paint()) == idle);
    CHECK(!aqr::animations_running());
}

TEST_CASE("widgets.label_marquee_direction_and_settings") {
    if (!aqr::font::find(aqr::default_theme().font_family)) {
        return;
    }

    for (const auto& content : {std::string{"abcdefghijklmnop"}, std::string{"\u05d0\u05d1\u05d2\u05d3\u05d4\u05d5\u05d6\u05d7\u05d8\u05d9\u05db\u05dc\u05de\u05e0\u05e1\u05e2"}, std::string{"\u05d0\u05d1\u05d2\u05d3 abcdefghijkl"}}) {
        CAPTURE(content);
        const bool rtl = content != "abcdefghijklmnop";
        marquee_fixture app(aqr::label(content).style(aqr::label_style{.overflow = aqr::text_overflow::start_ellipsis, .marquee = true, .marquee_speed = 40, .marquee_delay = std::chrono::milliseconds(100)}));
        const auto idle = marquee_glyphs(app.paint());
        app.hover();
        CHECK(marquee_glyphs(app.at(0.05)) == idle);
        app.at(0.1);
        const float start = app.line().bounds.x;
        CHECK(std::abs(start - (rtl ? app.bounds.x + app.bounds.width - app.full.width : app.bounds.x)) < 0.01f);
        app.at(0.35);
        CHECK(std::abs(app.line().bounds.x - start - (rtl ? 10 : -10)) < 0.01f);
    }
}

TEST_CASE("widgets.label_marquee_changes_and_lifetime") {
    if (!aqr::font::find(aqr::default_theme().font_family)) {
        return;
    }

    aqr::signal enabled = true;
    aqr::signal content = std::string{"abcdefghijklmnop"};
    marquee_fixture app(aqr::label(content).overflow(aqr::text_overflow::ellipsis).marquee(enabled));
    app.hover();
    app.at(1);
    CHECK(app.line().bounds.width == app.full.width);

    SECTION("setting") {
        enabled.set(false);
        aqr::flush_updates();
        CHECK(!aqr::animations_running());
        app.text.measure(1);
        app.text.arrange(app.bounds);
        app.paint();
        CHECK(!node_of(app.text)->tab_stop());
        CHECK(app.line().bounds.width < app.full.width);
        enabled.set(true);
        aqr::flush_updates();
        app.text.measure(1);
        app.text.arrange(app.bounds);
        app.paint();
        app.at(2);
        CHECK(app.line().bounds.width < app.full.width);
        app.at(3);
        CHECK(app.line().bounds.width == app.full.width);
    }

    SECTION("width") {
        app.text.arrange({app.bounds.x, app.bounds.y, app.full.width, app.full.height});
        app.paint();
        CHECK(!aqr::animations_running());
        CHECK(app.line().bounds.x == app.bounds.x);
    }

    SECTION("text") {
        content.set("short");
        aqr::flush_updates();
        app.text.measure(1);
        app.text.arrange(app.bounds);
        app.paint();
        CHECK(!aqr::animations_running());
        CHECK(app.line().end == 5);
    }

    SECTION("unmount") {
        node_of(app.text)->unmount();
        CHECK(!aqr::animations_running());
        app.text.measure(1);
        app.text.arrange(app.bounds);
        app.paint();
        CHECK(!aqr::animations_running());
        CHECK(app.line().bounds.width < app.full.width);
    }

    SECTION("not painted") {
        aqr::advance_animations(app.epoch + std::chrono::seconds(2));
        aqr::advance_animations(app.epoch + std::chrono::seconds(3));
        CHECK(!aqr::animations_running());
        CHECK(app.line().bounds.width < app.full.width);
    }
}

TEST_CASE("widgets.label_marquee_reduced_motion") {
    if (!aqr::font::find(aqr::default_theme().font_family)) {
        return;
    }

    const auto& preference = aqr::system_preferences().reduced_motion;
    const bool previous = aqr::untracked(preference);
    struct restore_preference {
        bool previous;
        ~restore_preference() {
            aqr::system_preferences().reduced_motion.set(previous);
            aqr::flush_updates();
        }
    } restore{previous};
    preference.set(false);
    marquee_fixture app(aqr::label("abcdefghijklmnop").overflow(aqr::text_overflow::ellipsis).marquee());
    const auto idle = marquee_glyphs(app.paint());
    app.hover();
    app.at(1);
    CHECK(app.line().bounds.width == app.full.width);
    preference.set(true);
    CHECK(marquee_glyphs(app.paint()) == idle);
    CHECK(!aqr::animations_running());
    preference.set(false);
    app.paint();
    app.at(2);
    CHECK(marquee_glyphs(app.at(2.5)) == idle);
    app.at(3);
    CHECK(app.line().bounds.width == app.full.width);
}

TEST_CASE("widgets.label_marquee_requires_one_overflowing_line") {
    if (!aqr::font::find(aqr::default_theme().font_family)) {
        return;
    }

    for (const auto& text : {aqr::label("abcdefghijklmnop").marquee(), aqr::label("abcdefghijklmnop").overflow(aqr::text_overflow::visible).marquee(), aqr::label("abcdefghijklmnop").overflow(aqr::text_overflow::ellipsis).marquee(false), aqr::label("abcdefghijklmnop").overflow(aqr::text_overflow::ellipsis).wrap().marquee(), aqr::label("abcdefgh\nijklmnop").overflow(aqr::text_overflow::ellipsis).max_lines(1).marquee()}) {
        marquee_fixture app(text);
        const auto idle = marquee_glyphs(app.paint());
        app.hover();
        CHECK(marquee_glyphs(app.at(2)) == idle);
        CHECK(!aqr::animations_running());
    }
}

TEST_CASE("widgets.label_marquee_link_and_selection") {
    if (!aqr::font::find(aqr::default_theme().font_family)) {
        return;
    }

    int clicks = 0;
    marquee_fixture app(aqr::label(aqr::link("abcdefghijklmnop", [&] { ++clicks; })).overflow(aqr::text_overflow::ellipsis).marquee());
    app.hover();
    app.at(1);
    const auto moving = app.line();
    const aqr::point inside{app.bounds.x + 5, app.bounds.y + app.bounds.height / 2};
    CHECK(node_of(app.text)->on_mouse({.type = aqr::mouse_event_type::press, .position = inside, .button = aqr::mouse_button::left}));
    app.at(2);
    CHECK(app.line().bounds.x == moving.bounds.x);
    CHECK(!aqr::animations_running());
    CHECK(node_of(app.text)->on_mouse({.type = aqr::mouse_event_type::release, .position = inside, .button = aqr::mouse_button::left}));
    CHECK(clicks == 1);
    CHECK(app.line().bounds.width < app.full.width);

    app.text.selectable();
    aqr::detail::set_focus(*aqr::detail::element_access::updates(app.text), node_of(app.text));
    app.paint();
    app.at(3);
    app.at(4);
    CHECK(app.line().bounds.width == app.full.width);
    const auto before_selection = app.line();
    CHECK(node_of(app.text)->accessibility_action({.action = aqr::a11y::action::set_selection, .anchor = 2, .caret = 8}));
    app.paint();
    app.at(5);
    CHECK(app.line().bounds.x == before_selection.bounds.x);
    CHECK(!aqr::animations_running());
}

TEST_CASE("widgets.label_marquee_window_dispatch") {
    if (!aqr::font::find(aqr::default_theme().font_family)) {
        return;
    }

    const auto text = aqr::label("abcdefghijklmnop").overflow(aqr::text_overflow::ellipsis).marquee().width(80);
    const auto shown = aqr::window(aqr::column(text, aqr::button("Next"))).padding(aqr::insets{});
    aqr::glyph_atlas atlas;
    const auto paint = [&] {
        aqr::flush_updates();
        aqr::canvas frame(atlas, 1);
        aqr::paint_window(shown, {200, 100}, frame);
        return marquee_glyphs(frame);
    };
    const auto idle = paint();
    const auto bounds = node_of(text)->bounds();
    aqr::detail::mouse_dispatcher mouse;
    mouse.dispatch(shown.root(), {.type = aqr::mouse_event_type::move, .position = {bounds.x + 2, bounds.y + 2}});
    paint();
    const auto epoch = std::chrono::steady_clock::now();
    aqr::advance_animations(epoch);
    paint();
    aqr::advance_animations(epoch + std::chrono::seconds(1));
    CHECK(paint() != idle);
    mouse.dispatch(shown.root(), {.type = aqr::mouse_event_type::move, .position = {199, 99}});
    CHECK(paint() == idle);
    CHECK(!aqr::animations_running());
    CHECK(press(shown.root(), aqr::key::tab));
    CHECK(node_of(text)->focus_visible());
    paint();
    aqr::advance_animations(epoch + std::chrono::seconds(2));
    paint();
    aqr::advance_animations(epoch + std::chrono::seconds(3));
    CHECK(paint() != idle);
    CHECK(press(shown.root(), aqr::key::tab));
    CHECK(!node_of(text)->has_focus());
    paint();
    CHECK(!aqr::animations_running());
    node_of(shown.root())->unmount();
}

TEST_CASE("widgets.label_max_lines") {
    if (!aqr::font::find(aqr::default_theme().font_family)) {
        return;
    }

    const float line = aqr::label("a").measure(1).height;
    const auto limited = aqr::label("ab\ncd\nef").max_lines(2);
    CHECK(limited.describe() == R"(label("ab\ncd\nef", max lines 2))");
    CHECK(limited.measure(1).height == 2 * line);
    const auto width = limited.measure(1).width;
    CHECK(label_glyphs(limited, {0, 0, width, 2 * line}).size() == 4);

    const auto ended = aqr::label("ab\ncd\nef").max_lines(2).overflow(aqr::text_overflow::ellipsis);
    const auto glyphs = label_glyphs(ended, {0, 0, width * 2, 2 * line});
    CHECK(glyphs.size() == 5);

    const auto wrapped = aqr::label("one two three four").wrap().max_lines(2).overflow(aqr::text_overflow::ellipsis);
    const float narrow = aqr::label("three").measure(1).width;
    CHECK(wrapped.measure_height(narrow, 1).preferred == 2 * line);

    aqr::signal<std::size_t> count = 0;
    const auto following = aqr::label("ab\ncd\nef").max_lines(count);
    CHECK(following.measure(1).height == 3 * line);
    count.set(1);
    aqr::flush_updates();
    CHECK(following.measure(1).height == line);
}

TEST_CASE("widgets.label_theme_style_sources") {
    aqr::signal source = aqr::light_theme();
    using style_function = std::function<aqr::label_style()>;
    style_function style = []() {
        const auto theme = aqr::current_theme();
        auto result = aqr::resolve_style(aqr::label_style{}, theme);
        result.min_width = theme.font_size * 10;
        return result;
    };
    aqr::label inherited = aqr::label("X");
    aqr::label explicit_default = aqr::label("X").style([]() { const auto source = aqr::current_theme(); return aqr::resolve_style(aqr::label_style{}, source); });
    aqr::label themed = aqr::label("X").style(style);
    const std::array controls{inherited, explicit_default, themed};
    std::array<float, controls.size()> heights{};
    aqr::glyph_atlas atlas;

    for (auto&& [control, height] : std::views::zip(controls, heights)) {
        height = control.measure(1).height;
        paint_isolated_widget(control, source, atlas);
        const auto updates = aqr::detail::element_access::updates(control);
        CHECK(!updates->needs_layout);
        CHECK(!updates->needs_paint);
    }

    const auto text_color = aqr::rgb(0x456789);
    source.update([text_color](aqr::theme& theme) { theme.colors.text = text_color; });
    aqr::flush_updates();

    for (const auto& control : controls) {
        const auto updates = aqr::detail::element_access::updates(control);
        CHECK(!updates->needs_layout);
        CHECK(updates->needs_paint);

        if (aqr::font::find(source().font_family)) {
            expect_widget_color(control, atlas, 0, text_color);
        }

        paint_isolated_widget(control, source, atlas);
    }

    source.update([](aqr::theme& theme) { theme.font_size += 8; });
    aqr::flush_updates();

    for (const auto& [index, control, height] : std::views::zip(std::views::iota(0uz), controls, heights)) {
        const auto updates = aqr::detail::element_access::updates(control);
        CHECK(updates->needs_layout);
        CHECK(updates->needs_paint);
        const auto size = control.measure(1);

        if (aqr::font::find(source().font_family)) {
            CHECK(size.height > height);
        }

        if (index == 2) {
            CHECK(size.width == source().font_size * 10);
        }
    }
}

TEST_CASE("widgets.label_fixed_style_text_updates") {
    aqr::signal source = aqr::light_theme();
    aqr::signal caption = std::string("Before");
    auto style = aqr::resolve_style(aqr::label_style{}, aqr::default_theme());
    style.text.fill = aqr::rgb(0x654321);
    style.min_width = 240;
    aqr::label label = aqr::label([caption] { return caption(); }).style(style);
    aqr::glyph_atlas atlas;
    paint_isolated_widget(label, source, atlas);
    const auto updates = aqr::detail::element_access::updates(label);
    CHECK(label.text() == "Before");

    source.set(aqr::dark_theme());
    aqr::flush_updates();
    CHECK(!updates->needs_layout);
    CHECK(updates->needs_paint);
    caption.set("After");
    aqr::flush_updates();
    CHECK(label.text() == "After");
    CHECK(updates->needs_layout);
    CHECK(updates->needs_paint);
    CHECK(label.measure(1).width == style.min_width);
    paint_isolated_widget(label, source, atlas);

    if (aqr::font::find(*style.text.family)) {
        expect_widget_color(label, atlas, 0, *style.text.fill);
    }

    CHECK(!updates->needs_layout);
    CHECK(!updates->needs_paint);
}

template <class Style, class Factory, class Function, class Color>
void expect_control_style_sources(
    aqr::element inherited, Factory make_control, Style fixed_style, Function style_function, Color color_of
) {
    aqr::signal source = aqr::light_theme();
    aqr::signal metrics = aqr::control_metrics{};
    using function = std::function<Style()>;
    function themed_style = std::move(style_function);
    const auto expected_style = [&] {
        const aqr::detail::theme_scope scope{aqr::read_only_signal<aqr::theme>(source)};
        return themed_style();
    };
    const std::array<aqr::element, 1> fixed{make_control(fixed_style)};
    const std::array<aqr::element, 4> themed{
        std::move(inherited),
        make_control(Style{}),
        make_control(themed_style),
        make_control([]() { return Style{}; }),
    };
    std::array<aqr::size, fixed.size()> fixed_sizes{};
    std::array<aqr::size, themed.size()> themed_sizes{};
    aqr::glyph_atlas atlas;

    for (auto&& [control, size] : std::views::zip(fixed, fixed_sizes)) {
        size = control.measure(1);
        paint_isolated_widget(control, source, metrics, atlas);
    }

    for (auto&& [control, size] : std::views::zip(themed, themed_sizes)) {
        size = control.measure(1);
        paint_isolated_widget(control, source, metrics, atlas);
    }

    source.set(aqr::dark_theme());
    aqr::flush_updates();

    for (const auto& control : fixed) {
        const auto updates = aqr::detail::element_access::updates(control);
        CHECK(!updates->needs_layout);
        CHECK(updates->needs_paint);
        expect_widget_color(control, atlas, 0, color_of(fixed_style));
        paint_isolated_widget(control, source, metrics, atlas);
    }

    for (const auto& control : themed) {
        const auto updates = aqr::detail::element_access::updates(control);
        CHECK(!updates->needs_layout);
        CHECK(updates->needs_paint);
        expect_widget_color(control, atlas, 0, color_of(expected_style()));
        paint_isolated_widget(control, source, metrics, atlas);
    }

    source.update([](aqr::theme& theme) { theme.font_size += 8; });
    metrics.update([](aqr::control_metrics& sizes) {
        sizes.control_padding.start += 8;
        sizes.control_padding.top += 4;
        sizes.field_padding.top += 4;
        sizes.checkbox_size += 8;
        sizes.field_width += 60;
        sizes.slider_height += 4;
    });
    aqr::flush_updates();

    for (const auto& [control, previous] : std::views::zip(fixed, fixed_sizes)) {
        const auto updates = aqr::detail::element_access::updates(control);
        CHECK(!updates->needs_layout);
        CHECK(updates->needs_paint);
        const auto size = control.measure(1);
        CHECK(size.width == previous.width);
        CHECK(size.height == previous.height);
        expect_widget_color(control, atlas, 0, color_of(fixed_style));
    }

    for (const auto& [control, previous] : std::views::zip(themed, themed_sizes)) {
        const auto updates = aqr::detail::element_access::updates(control);
        CHECK(updates->needs_layout);
        CHECK(updates->needs_paint);
        const auto size = control.measure(1);
        CHECK(size.width > previous.width);
        CHECK(size.height > previous.height);
        expect_widget_color(control, atlas, 0, color_of(expected_style()));
    }
}

TEST_CASE("widgets.control_style_sources") {
    expect_control_style_sources(
        aqr::button("X"), [](auto style) { return aqr::button("X").style(std::move(style)); },
        aqr::resolve_style(aqr::button_style{}, aqr::default_theme()), []() { const auto source = aqr::current_theme(); return aqr::resolve_style(aqr::button_style{}, source); },
        [](const aqr::button_style& style) { return *style.background; }
    );

    bool checked = false;
    expect_control_style_sources(
        aqr::checkbox(checked), [&checked](auto style) { return aqr::checkbox(checked).style(std::move(style)); },
        aqr::resolve_style(aqr::checkbox_style{}, aqr::default_theme()), []() { const auto source = aqr::current_theme(); return aqr::resolve_style(aqr::checkbox_style{}, source); },
        [](const aqr::checkbox_style& style) { return *style.background; }
    );

    int level = 5;
    expect_control_style_sources(
        aqr::slider(level, 0, 10), [&level](auto style) { return aqr::slider(level, 0, 10).style(std::move(style)); },
        aqr::resolve_style(aqr::slider_style{}, aqr::default_theme()), []() { const auto source = aqr::current_theme(); return aqr::resolve_style(aqr::slider_style{}, source); },
        [](const aqr::slider_style& style) { return *style.track; }
    );

    std::string text = "X";
    expect_control_style_sources(
        aqr::text_input(text), [&text](auto style) { return aqr::text_input(text).style(std::move(style)); },
        aqr::resolve_style(aqr::text_input_style{}, aqr::default_theme()), []() { const auto source = aqr::current_theme(); return aqr::resolve_style(aqr::text_input_style{}, source); },
        [](const aqr::text_input_style& style) { return *style.background; }
    );
}

template <class Control, class Style, class Function>
void expect_fluent_style_replacement(Control control, Style fixed, Function themed) {
    aqr::signal source = aqr::light_theme();
    aqr::glyph_atlas atlas;
    paint_isolated_widget(control, source, atlas);
    const auto updates = aqr::detail::element_access::updates(control);

    control.style(fixed);
    paint_isolated_widget(control, source, atlas);
    source.set(aqr::dark_theme());
    aqr::flush_updates();
    CHECK(!updates->needs_layout);
    CHECK(updates->needs_paint);

    control.style(themed);
    CHECK(updates->needs_paint);
    paint_isolated_widget(control, source, atlas);
    source.set(aqr::light_theme());
    aqr::flush_updates();
    CHECK(updates->needs_paint);
    control.style(fixed);
    paint_isolated_widget(control, source, atlas);
    source.set(aqr::dark_theme());
    aqr::flush_updates();
    CHECK(!updates->needs_layout);
    CHECK(updates->needs_paint);
}

TEST_CASE("widgets.fluent_style_replacement") {
    expect_fluent_style_replacement(aqr::label("X"), aqr::resolve_style(aqr::label_style{}, aqr::default_theme()), []() { const auto source = aqr::current_theme(); return aqr::resolve_style(aqr::label_style{}, source); });
    expect_fluent_style_replacement(aqr::button("X"), aqr::resolve_style(aqr::button_style{}, aqr::default_theme()), []() { const auto source = aqr::current_theme(); return aqr::resolve_style(aqr::button_style{}, source); });
    expect_fluent_style_replacement(aqr::checkbox(false), aqr::resolve_style(aqr::checkbox_style{}, aqr::default_theme()), []() { const auto source = aqr::current_theme(); return aqr::resolve_style(aqr::checkbox_style{}, source); });
    int level = 5;
    expect_fluent_style_replacement(aqr::slider(level, 0, 10), aqr::resolve_style(aqr::slider_style{}, aqr::default_theme()), []() { const auto source = aqr::current_theme(); return aqr::resolve_style(aqr::slider_style{}, source); });
    std::string text = "X";
    expect_fluent_style_replacement(aqr::text_input(text), aqr::resolve_style(aqr::text_input_style{}, aqr::default_theme()), []() { const auto source = aqr::current_theme(); return aqr::resolve_style(aqr::text_input_style{}, source); });
}

template <class Control>
void expect_fluent_text_replacement(Control control) {
    aqr::signal old_source = std::string("old");
    aqr::signal new_source = std::string("new");
    aqr::signal theme = aqr::light_theme();
    aqr::glyph_atlas atlas;
    control.text([old_source] { return old_source(); });
    paint_isolated_widget(control, theme, atlas);
    const auto updates = aqr::detail::element_access::updates(control);
    control.text([new_source] { return new_source(); });
    CHECK(control.describe().find("new") != std::string::npos);
    paint_isolated_widget(control, theme, atlas);
    old_source.set("ignored");
    aqr::flush_updates();
    CHECK(!updates->needs_paint);
    new_source.set("updated");
    aqr::flush_updates();
    CHECK(updates->needs_layout);
    CHECK(updates->needs_paint);
    CHECK(control.describe().find("updated") != std::string::npos);
    control.text("fixed");
    paint_isolated_widget(control, theme, atlas);
    new_source.set("ignored");
    aqr::flush_updates();
    CHECK(!updates->needs_paint);
    CHECK(control.describe().find("fixed") != std::string::npos);
}

TEST_CASE("widgets.fluent_text_replacement") {
    expect_fluent_text_replacement(aqr::label("X"));
}

TEST_CASE("widgets.button_handler_replacement") {
    int clicks = 0;
    auto button = aqr::button("X").style(aqr::button_style{.padding = aqr::insets{1, 2, 3, 4}});
    button.on_click([&] {
        button.on_click([&] { clicks += 10; });
        ++clicks;
    });
    button.click();
    CHECK(clicks == 1);
    button.click();
    CHECK(clicks == 11);
    button.on_click({});
    button.click();
    CHECK(clicks == 11);
    std::vector<int> counts;
    button.on_click([count = 0, &counts]() mutable { counts.push_back(++count); });
    button.click();
    button.click();
    CHECK(counts == std::vector<int>{1, 2});
}

TEST_CASE("widgets.checkbox_signal_binding") {
    aqr::signal checked = false;
    std::vector<bool> changes;
    auto checkbox = aqr::checkbox(checked)
                        .style(aqr::checkbox_style{.box_size = 24})
                        .on_change([&](bool value) {
                            CHECK(checked() == value);
                            changes.push_back(value);
                        });
    const auto mirror = aqr::checkbox(checked);
    checkbox.arrange({0, 0, 24, 24});
    aqr::detail::mouse_dispatcher input;

    click_at(input, checkbox, {12, 12});
    CHECK(checked());
    CHECK(changes == std::vector<bool>{true});
    aqr::flush_updates();
    CHECK(mirror.describe() == "checkbox(true)");

    checked.set(false);
    aqr::flush_updates();
    CHECK(checkbox.describe() == "checkbox(false)");
    CHECK(mirror.describe() == "checkbox(false)");
    CHECK(changes.size() == 1);

    click_at(input, checkbox, {12, 12});
    CHECK(checked());
    CHECK(changes == std::vector<bool>{true, true});

    checkbox.on_change([checked](bool) { checked.set(false); });
    click_at(input, checkbox, {12, 12});
    aqr::flush_updates();
    CHECK(!checked());
    CHECK(checkbox.describe() == "checkbox(false)");
}

TEST_CASE("widgets.checkbox_binding") {
    aqr::signal data = false;
    bool accept = false;
    std::vector<bool> writes;
    std::vector<bool> changes;
    auto checkbox = aqr::checkbox(aqr::binding([data] { return data(); }, [&](bool value) {
                                                   writes.push_back(value);

                                                   if (accept){ data.set(value);
} }))
                        .style(aqr::checkbox_style{.box_size = 24})
                        .on_change([&](bool value) { changes.push_back(value); });
    checkbox.arrange({0, 0, 24, 24});
    aqr::detail::mouse_dispatcher input;

    click_at(input, checkbox, {12, 12});
    CHECK(writes == std::vector<bool>{true});
    CHECK(changes.empty());
    CHECK(checkbox.describe() == "checkbox(false)");

    accept = true;
    click_at(input, checkbox, {12, 12});
    CHECK(changes == std::vector<bool>{true});
    CHECK(checkbox.describe() == "checkbox(true)");

    data.set(false);
    aqr::flush_updates();
    CHECK(checkbox.describe() == "checkbox(false)");
    CHECK(changes.size() == 1);
}

TEST_CASE("widgets.checkbox_handler_removal") {
    int changes = 0;
    auto checkbox = aqr::checkbox(false).style(aqr::checkbox_style{.box_size = 24});
    checkbox.on_change([&](bool value) {
        checkbox.on_change({});
        CHECK(value);
        ++changes;
    });
    checkbox.arrange({0, 0, 24, 24});
    aqr::detail::mouse_dispatcher input;
    click_at(input, checkbox, {12, 12});
    click_at(input, checkbox, {12, 12});
    CHECK(changes == 1);
    CHECK(checkbox.describe() == "checkbox(false)");
}

TEST_CASE("widgets.fluent_layout_and_window") {
    aqr::signal gap = 2.0f;
    aqr::signal padding = 3.0f;
    aqr::signal fill = aqr::rgb(0x123456);
    aqr::signal dark = false;
    aqr::signal caption = std::string("Initial");
    aqr::signal dimensions = aqr::size{100, 80};
    const auto first = std::make_shared<measured_node>();
    const auto second = std::make_shared<measured_node>();
    auto row = aqr::row({aqr::element(first), aqr::element(second)}).spacing([gap] { return gap(); });
    auto shown = aqr::window(row)
                     .title([caption] { return caption(); })
                     .size([dimensions] { return dimensions(); })
                     .theme([dark] { return dark() ? aqr::dark_theme() : aqr::light_theme(); })
                     .background([fill] { return fill(); })
                     .padding([padding] {
                         const float value = padding();
                         return aqr::insets{value, value, value, value};
                     });
    CHECK(shown.title() == "Initial");
    CHECK(row.measure(1).width == 22);
    aqr::glyph_atlas atlas;
    aqr::canvas initial(atlas, 1);
    aqr::paint_window(shown, shown.size(), initial);
    CHECK(same_color(initial.clear_color(), fill()));
    const auto updates = aqr::detail::element_access::updates(row);
    gap.set(7);
    padding.set(6);
    fill.set(aqr::rgb(0x654321));
    dark.set(true);
    caption.set("Changed");
    dimensions.set({120, 90});
    aqr::flush_updates();
    CHECK(updates->needs_layout);
    CHECK(updates->needs_paint);
    CHECK(row.measure(1).width == 27);
    CHECK(shown.style().padding.start == 6);
    CHECK(shown.title() == "Changed");
    CHECK(shown.size().width == 120);
    CHECK(same_color(shown.theme()().colors.background, aqr::dark_theme().colors.background));
    aqr::canvas changed(atlas, 1);
    aqr::paint_window(shown, shown.size(), changed);
    CHECK(same_color(changed.clear_color(), fill()));

    row.spacing(4);
    shown.style(aqr::window_style{.background = aqr::rgb(0xffffff)});
    aqr::canvas fixed(atlas, 1);
    aqr::paint_window(shown, shown.size(), fixed);
    gap.set(20);
    padding.set(20);
    fill.set(aqr::rgb(0));
    aqr::flush_updates();
    CHECK(!updates->needs_layout);
    CHECK(!updates->needs_paint);
    CHECK(row.measure(1).width == 24);
    row.children({aqr::element(first)});
    CHECK(row.measure(1).width == 10);
}

TEST_CASE("widgets.fluent_themed_theme") {
    aqr::signal local_dark = false;
    auto label = aqr::label("X");
    auto scope =
        aqr::themed([local_dark] { return local_dark() ? aqr::dark_theme() : aqr::light_theme(); }, label);
    auto shown = aqr::window(aqr::element{})
                     .title("Changed")
                     .size(aqr::size{120, 90})
                     .theme(aqr::dark_theme())
                     .style(aqr::window_style{.background = aqr::rgb(0xffffff)});
    shown.content(scope);
    aqr::glyph_atlas atlas;
    aqr::canvas local(atlas, 1);
    aqr::paint_window(shown, shown.size(), local);

    if (aqr::font::find(aqr::default_theme().font_family)) {
        expect_widget_color(label, atlas, 0, aqr::light_theme().colors.text);
    }

    local_dark.set(true);
    aqr::flush_updates();

    if (aqr::font::find(aqr::default_theme().font_family)) {
        expect_widget_color(label, atlas, 0, aqr::dark_theme().colors.text);
    }
}

TEST_CASE("widgets.radio_group") {
    aqr::signal choice = 2;
    std::vector<int> changes;
    const aqr::color dot = aqr::rgb(0xff00ff);
    const auto group = aqr::radio_group(choice, {1, 2, 3})
                           .style(aqr::radio_style{.circle_size = 20, .dot = dot})
                           .spacing(4)
                           .on_change([&](const int& value) {
                               CHECK(choice() == value);
                               changes.push_back(value);
                           });
    CHECK(group.describe() == R"(radio_group(4)[radio(false, "1"), radio(true, "2"), radio(false, "3")])");
    const auto size = group.measure(1);
    group.arrange({0, 0, size.width, size.height});
    const float row = (size.height - 8) / 3;
    const auto at = [&](int index) { return aqr::point{10, (row + 4) * static_cast<float>(index) + row / 2}; };
    aqr::detail::mouse_dispatcher input;

    click_at(input, group, at(2));
    aqr::flush_updates();
    CHECK(choice() == 3);
    CHECK(changes == std::vector{3});
    CHECK(group.describe() == R"(radio_group(4)[radio(false, "1"), radio(false, "2"), radio(true, "3")])");
    click_at(input, group, at(2));
    CHECK(changes.size() == 1);

    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    group.paint(frame);
    const auto dots = std::ranges::count_if(frame.instances(), [&](const auto& instance) {
        return instance.color[0] == dot.r && instance.color[1] == dot.g && instance.color[2] == dot.b;
    });
    CHECK(dots == 1);

    choice.set(1);
    aqr::flush_updates();
    CHECK(group.describe() == R"(radio_group(4)[radio(true, "1"), radio(false, "2"), radio(false, "3")])");
    choice.set(7);
    aqr::flush_updates();
    CHECK(group.describe() == R"(radio_group(4)[radio(false, "1"), radio(false, "2"), radio(false, "3")])");
    CHECK(changes.size() == 1);

    group.options()[1].disabled(true);
    aqr::flush_updates();
    CHECK(group.describe() == R"(radio_group(4)[radio(false, "1"), radio(false, disabled, "2"), radio(false, "3")])");
    click_at(input, group, at(1));
    group.choose(1);
    CHECK(choice() == 7);
    CHECK(changes.size() == 1);
    group.choose(0);
    CHECK(choice() == 1);
    CHECK(changes == std::vector{3, 1});
    CHECK_ABORTS(group.choose(3));

    CHECK(*aqr::resolve_style(aqr::radio_style{}, aqr::default_theme(), aqr::control_metrics{.radio_size = 30}).circle_size == 30);

    const auto named = aqr::radio_group(std::string("b"), {std::string("a"), std::string("b")}, [](const std::string& value) { return value + "!"; });
    CHECK(named.horizontal().describe() == R"(radio_group(6, horizontal)[radio(false, "a!"), radio(true, "b!")])");
    const auto yes_no = aqr::radio_group(true, {false, true}, [](const bool& value) { return std::string(value ? "Yes" : "No"); });
    CHECK(yes_no.describe() == R"(radio_group(6)[radio(false, "No"), radio(true, "Yes")])");
}

TEST_CASE("widgets.radio_group_binding") {
    aqr::signal choice = 1;
    const aqr::binding value(choice);
    const auto group = aqr::radio_group(value, {1, 2});
    const auto named = aqr::radio_group(value, {1, 2}, [](const int& option) { return std::format("Option {}", option); });
    const auto values = aqr::radio_group(value, std::vector{1, 2});
    const auto options = aqr::radio_group(value, std::vector{aqr::radio_option(1), aqr::radio_option(2)});
    const auto individual = aqr::radio_group(value, aqr::radio_option(1), aqr::radio_option(2));

    group.choose(1);
    aqr::flush_updates();
    CHECK(choice() == 2);
    CHECK(named.describe() == R"(radio_group(6)[radio(false, "Option 1"), radio(true, "Option 2")])");
    CHECK(values.describe() == group.describe());
    CHECK(options.describe() == group.describe());
    CHECK(individual.describe() == group.describe());

    named.choose(0);
    aqr::flush_updates();
    CHECK(choice() == 1);
    CHECK(group.describe() == R"(radio_group(6)[radio(true, "1"), radio(false, "2")])");
}

TEST_CASE("widgets.radio_group_dynamic_options") {
    aqr::signal choice = 2;
    aqr::signal values = std::vector{1, 2, 3};
    aqr::signal suffix = std::string("!");
    std::vector<int> changes;
    const auto group = aqr::radio_group(choice, values).on_change([&](const int& value) { changes.push_back(value); });
    const auto label = [=](const int& value) { return std::format("{}{}", value, suffix()); };
    const auto named =
        aqr::radio_group(choice, [=] { return values(); }, label).style(aqr::radio_style{.circle_size = 20});
    CHECK(group.describe() == R"(radio_group(6)[radio(false, "1"), radio(true, "2"), radio(false, "3")])");
    CHECK(named.describe() == R"(radio_group(6)[radio(false, "1!"), radio(true, "2!"), radio(false, "3!")])");

    const auto kept = aqr::detail::element_access::node_of(group.options()[1]);
    values.set({4, 2});
    aqr::flush_updates();
    CHECK(group.describe() == R"(radio_group(6)[radio(false, "4"), radio(true, "2")])");
    CHECK(named.describe() == R"(radio_group(6)[radio(false, "4!"), radio(true, "2!")])");
    CHECK(aqr::detail::element_access::node_of(group.options()[1]) == kept);
    CHECK(group.options().size() == 2);
    CHECK(named.measure(1).height >= 20 * 2);

    group.choose(0);
    CHECK(choice() == 4);
    CHECK(changes == std::vector{4});
    suffix.set("?");
    aqr::flush_updates();
    CHECK(named.describe() == R"(radio_group(6)[radio(true, "4?"), radio(false, "2?")])");

    values.set({1});
    aqr::flush_updates();
    CHECK(choice() == 4);
    CHECK(group.describe() == R"(radio_group(6)[radio(false, "1")])");
    CHECK_ABORTS(group.choose(1));

    values.set({});
    aqr::flush_updates();
    CHECK(group.describe() == R"(radio_group(6)[])");
    CHECK_ABORTS({ values.set({1, 1});
        aqr::flush_updates(); });
}

TEST_CASE("widgets.radio_group_option_disabled") {
    aqr::signal choice = 1;
    aqr::signal values = std::vector{1, 2};
    aqr::signal limit = 2;
    aqr::signal across = false;
    const auto group = aqr::radio_group(choice, values).option_disabled([=](const int& value) { return value > limit(); }).horizontal(across);
    CHECK(group.describe() == R"(radio_group(6)[radio(true, "1"), radio(false, "2")])");

    limit.set(1);
    values.set({1, 2, 3});
    across.set(true);
    aqr::flush_updates();
    CHECK(group.describe() == R"(radio_group(6, horizontal)[radio(true, "1"), radio(false, disabled, "2"), radio(false, disabled, "3")])");
    group.choose(2);
    CHECK(choice() == 1);

    limit.set(3);
    aqr::flush_updates();
    group.choose(2);
    CHECK(choice() == 3);
}

TEST_CASE("widgets.dynamic_wrap") {
    aqr::signal wraps = false;
    const auto text = aqr::label("one two three").wrap(wraps);
    const auto area = aqr::text_area("one two").wrap(wraps);
    CHECK(text.describe() == R"(label("one two three"))");
    CHECK(area.describe() == R"(text_area("one two", no wrap))");
    wraps.set(true);
    aqr::flush_updates();
    CHECK(text.describe() == R"(label("one two three", wraps))");
    CHECK(area.describe() == R"(text_area("one two"))");
}

TEST_CASE("widgets.radio_options") {
    enum class size {
        small,
        large,
        huge,
    };
    aqr::signal choice = size::small;
    aqr::signal sold_out = false;
    const auto small = aqr::radio_option(size::small).text("Small");
    const auto large = aqr::radio_option(size::large).text([] { return std::string("Large"); }).tooltip("Ships later");
    const auto huge = aqr::radio_option(size::huge).text("Huge").disabled(aqr::computed([=] { return sold_out(); }));
    const auto group = aqr::radio_group(choice, small, large, huge);
    CHECK(group.describe() == R"(radio_group(6)[radio(true, "Small"), radio(false, "Large"), radio(false, "Huge")])");
    CHECK(group.options().size() == 3);
    CHECK(group.options()[1].value() == size::large);
    CHECK(aqr::detail::element_access::node_of(large)->tooltip());
    CHECK(!aqr::detail::element_access::node_of(small)->tooltip());

    group.choose(1);
    CHECK(choice() == size::large);
    sold_out.set(true);
    aqr::flush_updates();
    CHECK(group.describe() == R"(radio_group(6)[radio(false, "Small"), radio(true, "Large"), radio(false, disabled, "Huge")])");
    group.choose(2);
    CHECK(choice() == size::large);
    sold_out.set(false);
    aqr::flush_updates();
    group.choose(2);
    CHECK(choice() == size::huge);

    std::vector<aqr::radio_option<int>> numbers{aqr::radio_option(1), aqr::radio_option(2).text("Two")};
    CHECK(aqr::radio_group(2, numbers).describe() == R"(radio_group(6)[radio(false, "1"), radio(true, "Two")])");
    CHECK(aqr::radio_option(size::small).describe() == R"(radio(false, ""))");

    CHECK_ABORTS(aqr::radio_group(choice, small));
    CHECK_ABORTS(aqr::radio_group(1, aqr::radio_option(1), aqr::radio_option(1)));
}

TEST_CASE("widgets.tabs") {
    aqr::signal<std::size_t> selected = 0;
    aqr::signal locked = false;
    std::vector<std::size_t> changes;
    int made_first = 0;
    int made_second = 0;
    const aqr::color indicator = aqr::rgb(0xff00ff);
    const auto first_page = aqr::draw(aqr::size{100, 40}, [](aqr::canvas&, aqr::rect, const aqr::theme&) {});
    const auto second_page = aqr::draw(aqr::size{60, 80}, [](aqr::canvas&, aqr::rect, const aqr::theme&) {});
    const auto root = aqr::tabs(selected, aqr::tab("One", [&] {
                                    ++made_first;
                                    return first_page;
                                }),
                                aqr::tab("Two", [&] {
                                    ++made_second;
                                    return second_page;
                                }),
                                aqr::tab("Three", [] { return aqr::label("Third"); }).disabled([=] { return locked(); }))
                          .style(aqr::tabs_style{.tab_padding = aqr::insets::uniform(5), .indicator = indicator, .page_spacing = 10})
                          .on_change([&](std::size_t index) {
                              CHECK(selected() == index);
                              changes.push_back(index);
                          });
    const auto node_of = [](const aqr::element& value) { return aqr::detail::element_access::node_of(value); };
    const auto& first_tab = *root.items()[0].widget_node_as<aqr::detail::tab_node>();

    CHECK(made_first == 0);
    CHECK(made_second == 0);
    const auto size = root.measure(1);
    CHECK(first_tab.style().tab_padding->start == 5);
    CHECK(made_first == 1);
    CHECK(made_second == 0);
    CHECK(root.describe() == R"(tabs[tab_bar[tab(true, "One"), tab(false, "Two"), tab(false, "Three")], draw(100x40)])");
    const float bar = size.height - 50;
    CHECK(bar >= 10);
    CHECK(size.width >= 100);
    root.arrange({0, 0, 300, 200});
    CHECK(node_of(first_page)->bounds().y == bar + 10);
    CHECK(node_of(first_page)->bounds().height == 190 - bar);

    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    root.paint(frame);
    const auto indicators = std::ranges::count_if(frame.instances(), [&](const auto& instance) {
        return instance.color[0] == indicator.r && instance.color[1] == indicator.g && instance.color[2] == indicator.b;
    });
    CHECK(indicators == 1);

    {
        const aqr::color hover = *first_tab.style().hover_background;
        const auto bounds = node_of(root.items()[1])->bounds();
        aqr::detail::mouse_dispatcher input;
        mouse(input, root, aqr::mouse_event_type::move, {bounds.x + bounds.width / 2, bounds.y + bounds.height / 2});
        aqr::canvas hovered(atlas, 1);
        root.paint(hovered);
        const auto background = std::ranges::find_if(hovered.instances(), [&](const auto& instance) {
            return instance.color[0] == hover.r && instance.color[1] == hover.g && instance.color[2] == hover.b && instance.color[3] == hover.a;
        });
        CHECK(background != hovered.instances().end());

        if (background != hovered.instances().end()) {
            CHECK(background->rect[1] + background->rect[3] <= bounds.y + bounds.height - *first_tab.style().border_width);
        }

        mouse(input, root, aqr::mouse_event_type::move, {0, 199});
    }

    const auto click_tab = [&](std::size_t index) {
        aqr::detail::mouse_dispatcher input;
        const auto bounds = node_of(root.items()[index])->bounds();
        click_at(input, root, {bounds.x + bounds.width / 2, bounds.y + bounds.height / 2});
        aqr::flush_updates();
    };
    click_tab(1);
    CHECK(selected() == 1);
    CHECK(made_second == 1);
    CHECK(root.describe() == R"(tabs[tab_bar[tab(false, "One"), tab(true, "Two"), tab(false, "Three")], draw(60x80)])");
    CHECK(root.measure(1).height == bar + 90);

    click_tab(0);
    CHECK(selected() == 0);
    CHECK(made_first == 1);
    root.arrange({0, 0, 300, 200});
    CHECK(root.hit_test({50, bar + 20}) == node_of(first_page));

    locked.set(true);
    aqr::flush_updates();
    CHECK(root.describe() == R"(tabs[tab_bar[tab(true, "One"), tab(false, "Two"), tab(false, disabled, "Three")], draw(100x40)])");
    root.choose(2);
    CHECK(selected() == 0);
    locked.set(false);
    aqr::flush_updates();
    root.choose(2);
    aqr::flush_updates();
    CHECK(root.describe() == R"(tabs[tab_bar[tab(false, "One"), tab(false, "Two"), tab(true, "Three")], label("Third")])");
    root.choose(2);
    CHECK((changes == std::vector<std::size_t>{1, 0, 2}));

    selected.set(7);
    aqr::flush_updates();
    CHECK(root.describe() == R"(tabs[tab_bar[tab(false, "One"), tab(false, "Two"), tab(false, "Three")]])");
    CHECK(root.measure(1).height == bar);
    CHECK(changes.size() == 3);
    CHECK_ABORTS(root.choose(3));

    const aqr::tab shared("Shared", [] { return aqr::label("x"); });
    const auto owner = aqr::tabs(0, shared);
    CHECK_ABORTS(aqr::tabs(0, shared));

    CHECK(*aqr::resolve_style(aqr::tabs_style{}, aqr::default_theme(), aqr::control_metrics{.tab_indicator_width = 5}).indicator_width == 5);
    CHECK_ABORTS(aqr::tabs(0, aqr::tab("A", [] { return aqr::label("a"); })).style(aqr::tabs_style{.border_width = -1}).measure(1));
}

TEST_CASE("widgets.tabs_scroll") {
    aqr::signal<std::size_t> selected = 0;
    std::vector<aqr::tab> items;

    for (int index = 0; index < 5; ++index) {
        items.push_back(aqr::tab(std::string(), [] { return aqr::draw(aqr::size{10, 10}, [](aqr::canvas&, aqr::rect, const aqr::theme&) {}); }));
    }

    const aqr::color fade = aqr::rgb(0x12ab34);
    const auto root = aqr::tabs(selected, items).style(aqr::tabs_style{.tab_padding = aqr::insets::uniform(20), .page_spacing = 0, .fade = fade, .fade_width = 10});
    const auto node_of = [](const aqr::element& value) { return aqr::detail::element_access::node_of(value); };
    const auto& bar = root.widget_node_as<aqr::detail::tabs_node>()->tab_bar();
    const auto fades = [&] {
        aqr::glyph_atlas atlas;
        aqr::canvas frame(atlas, 1);
        root.paint(frame);
        std::pair<int, int> found;

        for (const auto& instance : frame.instances()) {
            if (instance.color[0] != fade.r || instance.color[1] != fade.g || instance.color[2] != fade.b) {
                continue;
            }

            ++(instance.rect[0] < 50 ? found.first : found.second);
        }

        return found;
    };
    const auto tab_x = [&](std::size_t index) { return node_of(root.items()[index])->bounds().x; };

    const auto width = root.measure_width(1);
    CHECK(width.min == 40);
    CHECK(width.preferred == 200);
    root.measure(1);
    root.arrange({0, 0, 100, 100});
    CHECK(bar.offset() == 0);
    CHECK(tab_x(1) == 40);
    CHECK(fades() == std::pair{0, 10});

    root.choose(4);
    aqr::flush_updates();
    root.arrange({0, 0, 100, 100});
    CHECK(bar.offset() == 100);
    CHECK(tab_x(4) == 60);
    CHECK(fades() == std::pair{10, 0});
    CHECK(root.hit_test({10, 20}) == node_of(root.items()[2]));
    CHECK(root.hit_test({-50, 20}) == nullptr);

    aqr::detail::mouse_dispatcher input;
    input.dispatch(root, {.type = aqr::mouse_event_type::scroll, .position = {50, 20}, .scroll = {0, -30}});
    root.arrange({0, 0, 100, 100});
    CHECK(bar.offset() == 70);
    CHECK(tab_x(0) == -70);
    CHECK(fades() == std::pair{10, 10});
    input.dispatch(root, {.type = aqr::mouse_event_type::scroll, .position = {50, 20}, .scroll = {-500, 0}});
    root.arrange({0, 0, 100, 100});
    CHECK(bar.offset() == 0);

    const auto area = node_of(root.items()[3])->bounds();
    const auto moved = const_cast<aqr::detail::tab_bar_node&>(bar).scroll_into_view(area);
    root.arrange({0, 0, 100, 100});
    CHECK(bar.offset() == 60);
    CHECK(moved.x == 60);
    CHECK(tab_x(3) == 60);

    root.arrange({0, 0, 300, 100});
    CHECK(bar.offset() == 0);
    CHECK(tab_x(4) == 160);
    CHECK(fades() == std::pair{0, 0});
}

TEST_CASE("widgets.keyed_tabs") {
    struct document {
        int id;
        std::string name;

        bool operator==(const document&) const = default;
    };

    aqr::signal docs = std::vector<document>{{1, "a"}, {2, "b"}, {3, "c"}};
    aqr::signal<std::optional<int>> selected(2);
    aqr::signal can_close = true;
    std::vector<int> changes;
    std::vector<int> closes;
    int tabs_made = 0;
    int pages_made = 0;
    const auto remove = [=](int id) {
        docs.update([&](std::vector<document>& values) { std::erase_if(values, [&](const document& value) { return value.id == id; }); });
        aqr::flush_updates();
    };
    const auto root = aqr::keyed_tabs(selected, docs, &document::id, [&](aqr::signal<document> doc) {
                          ++tabs_made;
                          return aqr::tab([=] { return doc().name; }, [&, doc] {
                                     ++pages_made;
                                     return aqr::label([=] { return doc().name; }); })
                              .closable([=] { return can_close() && doc().id != 1; });
                      }).style(aqr::tabs_style{.tab_padding = aqr::insets::uniform(5), .page_spacing = 0, .close_size = 10, .close_spacing = 4})
                          .on_change([&](int id) {
                              CHECK(selected() == id);
                              changes.push_back(id);
                          })
                          .on_close([&](int id) { closes.push_back(id); });
    const auto node_of = [](const aqr::element& value) { return aqr::detail::element_access::node_of(value); };
    const auto& bar = root.widget_node_as<aqr::detail::tabs_node>()->tab_bar();
    const auto layout = [&] {
        root.measure(1);
        root.arrange({0, 0, 300, 200});
    };

    layout();
    CHECK(tabs_made == 3);
    CHECK(pages_made == 1);
    CHECK(root.describe() == R"(tabs[tab_bar[tab(false, "a"), tab(true, closable, "b"), tab(false, closable, "c")], label("b")])");
    CHECK(bar.tab(1).style().close_size == 10);

    const float closable_width = bar.tab(2).natural_size(1).width;
    can_close.set(false);
    aqr::flush_updates();
    CHECK(bar.tab(2).natural_size(1).width + 14 == closable_width);
    can_close.set(true);
    aqr::flush_updates();
    layout();
    const auto close_c = bar.tab(2).close_bounds();
    CHECK(aqr::contains(node_of(bar.children()[2])->bounds(), {close_c.x, close_c.y}));
    CHECK(close_c.width == 10);

    aqr::detail::mouse_dispatcher input;
    click_at(input, root, {close_c.x + 5, close_c.y + 5});
    aqr::flush_updates();
    CHECK(((closes == std::vector{3}) && selected() == 2 && changes.empty()));
    CHECK(bar.children().size() == 3);

    mouse(input, root, aqr::mouse_event_type::press, {close_c.x + 5, close_c.y + 5});
    mouse(input, root, aqr::mouse_event_type::release, {node_of(bar.children()[2])->bounds().x + 1, close_c.y + 5});
    CHECK(closes.size() == 1);

    const auto first = node_of(bar.children()[0])->bounds();
    click_at(input, root, {first.x + first.width / 2, first.y + first.height / 2});
    aqr::flush_updates();
    CHECK(selected() == 1);
    CHECK((changes == std::vector{1}));
    root.choose(2);
    aqr::flush_updates();
    CHECK(selected() == 2);
    CHECK(pages_made == 2);

    remove(2);
    layout();
    CHECK(selected() == 3);
    CHECK(changes.size() == 2);
    CHECK(root.describe() == R"(tabs[tab_bar[tab(false, "a"), tab(true, closable, "c")], label("c")])");
    remove(3);
    CHECK(selected() == 1);
    CHECK(root.describe() == R"(tabs[tab_bar[tab(true, "a")], label("a")])");

    docs.update([](std::vector<document>& values) {
        values.insert(values.begin(), {4, "d"});
        values.back().name = "A";
    });
    selected.set(4);
    aqr::flush_updates();
    layout();
    CHECK(tabs_made == 4);
    CHECK(pages_made == 4);
    CHECK(root.describe() == R"(tabs[tab_bar[tab(true, closable, "d"), tab(false, "A")], label("d")])");
    root.choose(1);
    aqr::flush_updates();
    CHECK(pages_made == 4);
    CHECK(root.describe() == R"(tabs[tab_bar[tab(false, closable, "d"), tab(true, "A")], label("A")])");

    root.close(1);
    root.close(4);
    CHECK((closes == std::vector{3, 4}));

    selected.set(9);
    aqr::flush_updates();
    CHECK(root.describe() == R"(tabs[tab_bar[tab(false, closable, "d"), tab(false, "A")]])");
    selected.set(1);
    docs.set({});
    aqr::flush_updates();
    CHECK(!selected());
    CHECK(root.describe() == "tabs[tab_bar[]]");

    CHECK_ABORTS(root.choose(1));
    CHECK_ABORTS({ docs.set({{5, "x"}, {5, "y"}});
        aqr::flush_updates(); });
}

TEST_CASE("widgets.standalone_radio_options") {
    aqr::signal choice = 1;
    const auto first = aqr::radio_option(choice, 1).text("One").style(aqr::radio_style{.circle_size = 20});
    const auto second = aqr::radio_option(choice, 2).text("Two").style(aqr::radio_style{.circle_size = 20});
    const auto layout = aqr::row(first, aqr::label("between"), second).spacing(10);
    const auto size = layout.measure(1);
    layout.arrange({0, 0, size.width, size.height});
    aqr::detail::mouse_dispatcher input;
    const auto bounds = aqr::detail::element_access::node_of(second)->bounds();
    click_at(input, layout, {bounds.x + 10, bounds.y + bounds.height / 2});
    aqr::flush_updates();
    CHECK(choice() == 2);
    CHECK(first.describe() == R"(radio(false, "One"))");
    CHECK(second.describe() == R"(radio(true, "Two"))");
    choice.set(1);
    aqr::flush_updates();
    CHECK(first.describe() == R"(radio(true, "One"))");
    second.disabled(true);
    click_at(input, layout, {bounds.x + 10, bounds.y + bounds.height / 2});
    CHECK(choice() == 1);

    std::vector<int> changes;
    const auto group = aqr::radio_group(choice, aqr::radio_option(choice, 1), aqr::radio_option(3)).on_change([&](const int& value) {
        changes.push_back(value);
    });
    group.choose(1);
    CHECK(choice() == 3);
    CHECK(changes == std::vector{3});
    aqr::signal other = 1;
    CHECK_ABORTS(aqr::radio_group(other, aqr::radio_option(choice, 1)));
}

TEST_CASE("widgets.radio_option_on_change") {
    aqr::signal choice = 1;
    std::vector<std::string> calls;
    const auto record = [&](std::string name, aqr::signal<int> source) {
        return [&calls, name, source](const int& value) {
            CHECK(source() == value);
            calls.push_back(std::format("{} {}", name, value));
        };
    };
    const auto first = aqr::radio_option(choice, 1).on_change(record("first", choice));
    const auto second = aqr::radio_option(choice, 2).on_change(record("second", choice));
    const auto layout = aqr::column(first, second);
    const auto size = layout.measure(1);
    layout.arrange({0, 0, size.width, size.height});
    aqr::detail::mouse_dispatcher input;
    const auto click = [&](const aqr::element& option) {
        const auto bounds = aqr::detail::element_access::node_of(option)->bounds();
        click_at(input, layout, {bounds.x + 5, bounds.y + bounds.height / 2});
    };

    click(second);
    click(second);
    choice.set(1);
    aqr::flush_updates();
    CHECK(calls == std::vector<std::string>{"second 2"});

    first.on_change([&, first](const int&) {
        first.on_change({});
        calls.push_back("replaced");
    });
    choice.set(2);
    aqr::flush_updates();
    click(first);
    choice.set(2);
    aqr::flush_updates();
    click(first);
    CHECK(calls == std::vector<std::string>{"second 2", "replaced"});

    aqr::signal grouped = 1;
    calls.clear();
    const auto group = aqr::radio_group(grouped, aqr::radio_option(1), aqr::radio_option(2).on_change(record("option", grouped)))
                           .on_change([&](const int& value) { calls.push_back(std::format("group {}", value)); });
    group.choose(1);
    group.choose(0);
    CHECK(calls == std::vector<std::string>{"option 2", "group 2", "group 1"});
}

TEST_CASE("widgets.checkbox_owned_state") {
    aqr::checkbox checked = aqr::checkbox(true);
    aqr::checkbox unchecked = aqr::checkbox(false);
    CHECK(checked.describe() == "checkbox(true)");
    CHECK(unchecked.describe() == "checkbox(false)");

    aqr::element retained;
    {
        bool local = true;
        aqr::checkbox original = aqr::checkbox(local);
        retained = original;
    }
    CHECK(retained.describe() == "checkbox(true)");
    retained.arrange({30, 40, 24, 24});
    aqr::detail::mouse_dispatcher mouse_input;
    const aqr::point inside{42, 52};
    click_at(mouse_input, retained, inside);
    CHECK(retained.describe() == "checkbox(false)");

    bool initial = false;
    aqr::checkbox copied_value = aqr::checkbox(initial);
    initial = true;
    CHECK(copied_value.describe() == "checkbox(false)");
    copied_value.arrange({30, 40, 24, 24});
    click_at(mouse_input, copied_value, inside);
    CHECK(copied_value.describe() == "checkbox(true)");
    CHECK(initial);
    click_at(mouse_input, copied_value, inside);
    CHECK(copied_value.describe() == "checkbox(false)");
    CHECK(initial);

    bool input = false;
    std::vector<bool> changes;
    aqr::checkbox notified = aqr::checkbox(input).on_change([&](bool value) {
        CHECK(!input);
        changes.push_back(value);
    });
    notified.arrange({30, 40, 24, 24});
    click_at(mouse_input, notified, inside);
    click_at(mouse_input, notified, inside);
    click_at(mouse_input, notified, inside);
    CHECK(changes == std::vector<bool>{true, false, true});
    CHECK(!input);
    aqr::element copy = notified;
    click_at(mouse_input, copy, inside);
    CHECK(changes == std::vector<bool>{true, false, true, false});
    CHECK(copy.describe() == "checkbox(false)");
    CHECK(notified.describe() == "checkbox(false)");
}

TEST_CASE("widgets.checkbox_indeterminate") {
    aqr::detail::mouse_dispatcher input;
    const aqr::point inside{12, 12};

    std::vector<bool> changes;
    auto plain = aqr::checkbox(false).indeterminate(true).on_change([&](bool value) { changes.push_back(value); });
    plain.arrange({0, 0, 24, 24});
    CHECK(plain.describe() == "checkbox(indeterminate)");
    CHECK(plain.indeterminate());
    click_at(input, plain, inside);
    CHECK(plain.describe() == "checkbox(true)");
    CHECK(changes == std::vector<bool>{true});
    click_at(input, plain, inside);
    CHECK(plain.describe() == "checkbox(false)");
    CHECK(changes == std::vector<bool>{true, false});

    aqr::signal checked = true;
    auto kept = aqr::checkbox(checked).indeterminate(true);
    kept.arrange({0, 0, 24, 24});
    click_at(input, kept, inside);
    CHECK(checked());
    CHECK(kept.describe() == "checkbox(true)");

    aqr::signal first = true;
    aqr::signal second = false;
    const auto set_all = [=](bool value) {
        first.set(value);
        second.set(value);
    };
    const auto all = aqr::binding([=] { return first() && second(); }, set_all);
    auto select_all = aqr::checkbox(all).indeterminate([=] { return first() != second(); });
    select_all.arrange({0, 0, 24, 24});
    CHECK(select_all.describe() == "checkbox(indeterminate)");
    click_at(input, select_all, inside);
    aqr::flush_updates();
    CHECK(first());
    CHECK(second());
    CHECK(select_all.describe() == "checkbox(true)");
    second.set(false);
    aqr::flush_updates();
    CHECK(select_all.describe() == "checkbox(indeterminate)");
    first.set(false);
    aqr::flush_updates();
    CHECK(select_all.describe() == "checkbox(false)");

    aqr::signal mixed = true;
    auto keyed = aqr::checkbox(false).indeterminate(mixed);
    CHECK(aqr::detail::element_access::node_of(keyed)->on_key({.type = aqr::key_event_type::press, .key = aqr::key::space}));
    CHECK(keyed.describe() == "checkbox(true)");
    mixed.set(false);
    aqr::flush_updates();
    mixed.set(true);
    aqr::flush_updates();
    CHECK(keyed.describe() == "checkbox(indeterminate)");
}

TEST_CASE("widgets.checkbox_indeterminate_paint") {
    auto style = aqr::resolve_style(aqr::checkbox_style{}, aqr::default_theme());
    style.box_size = 24;
    style.checked_background = aqr::rgb(0x445566);
    style.mark = aqr::rgb(0x778899);
    aqr::signal mixed = true;
    auto checkbox = aqr::checkbox(false).indeterminate(mixed).style(style);
    const aqr::window shown = aqr::window(checkbox).size(aqr::size{84, 104}).style(aqr::window_style{.padding = {30, 40, 30, 40}});
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    aqr::paint_window(shown, shown.size(), frame);
    const auto updates = aqr::detail::element_access::updates(checkbox);

    aqr::canvas box(atlas, 1);
    checkbox.paint(box);
    CHECK(box.instances().size() == 2);

    if (box.instances().size() == 2) {
        const auto& dash = box.instances()[1];
        CHECK(dash.shape[2] == aqr::detail::kind_segment);
        CHECK(dash.data[1] == dash.data[3]);
    }

    expect_widget_color(checkbox, atlas, 0, *style.checked_background);
    expect_widget_color(checkbox, atlas, 1, *style.mark);

    mixed.set(false);
    aqr::flush_updates();
    CHECK(updates->needs_paint);
    aqr::canvas unchecked(atlas, 1);
    checkbox.paint(unchecked);
    CHECK(unchecked.instances().size() == 2);
    expect_widget_color(checkbox, atlas, 0, *style.background);

    mixed.set(true);
    checkbox.disabled(true);
    aqr::flush_updates();
    aqr::canvas disabled(atlas, 1);
    checkbox.paint(disabled);
    CHECK(disabled.instances().size() == 3);
    expect_widget_color(checkbox, atlas, 0, *style.background);
    expect_widget_color(checkbox, atlas, 2, *style.disabled);
}

TEST_CASE("widgets.checkbox_mouse_clicks") {
    aqr::checkbox checkbox = aqr::checkbox(false);
    checkbox.arrange({30, 40, 24, 24});
    aqr::detail::mouse_dispatcher input;
    const aqr::point inside{42, 52};
    const aqr::point outside{60, 72};

    mouse(input, checkbox, aqr::mouse_event_type::move, inside);
    input.dispatch(checkbox, {.type = aqr::mouse_event_type::scroll, .position = inside, .scroll = {0, 10}});
    mouse(input, checkbox, aqr::mouse_event_type::release, inside, aqr::mouse_button::left);
    click_at(input, checkbox, inside, aqr::mouse_button::right);
    click_at(input, checkbox, inside, aqr::mouse_button::middle);
    mouse(input, checkbox, aqr::mouse_event_type::press, outside, aqr::mouse_button::left);
    mouse(input, checkbox, aqr::mouse_event_type::release, inside, aqr::mouse_button::left);
    CHECK(checkbox.describe() == "checkbox(false)");

    mouse(input, checkbox, aqr::mouse_event_type::press, inside, aqr::mouse_button::left);
    CHECK(checkbox.describe() == "checkbox(false)");

    for (const auto button : {aqr::mouse_button::right, aqr::mouse_button::middle}) {
        mouse(input, checkbox, aqr::mouse_event_type::press, inside, button);
        mouse(input, checkbox, aqr::mouse_event_type::release, inside, button);
        CHECK(checkbox.describe() == "checkbox(false)");
    }

    mouse(input, checkbox, aqr::mouse_event_type::release, inside, aqr::mouse_button::left);
    CHECK(checkbox.describe() == "checkbox(true)");
    mouse(input, checkbox, aqr::mouse_event_type::release, inside, aqr::mouse_button::left);
    CHECK(checkbox.describe() == "checkbox(true)");
    click_at(input, checkbox, inside);
    CHECK(checkbox.describe() == "checkbox(false)");

    mouse(input, checkbox, aqr::mouse_event_type::press, inside, aqr::mouse_button::left);
    mouse(input, checkbox, aqr::mouse_event_type::move, outside);
    mouse(input, checkbox, aqr::mouse_event_type::release, outside, aqr::mouse_button::left);
    CHECK(checkbox.describe() == "checkbox(false)");
    mouse(input, checkbox, aqr::mouse_event_type::press, inside, aqr::mouse_button::left);
    mouse(input, checkbox, aqr::mouse_event_type::move, outside);
    mouse(input, checkbox, aqr::mouse_event_type::move, inside);
    mouse(input, checkbox, aqr::mouse_event_type::release, inside, aqr::mouse_button::left);
    CHECK(checkbox.describe() == "checkbox(true)");
}

TEST_CASE("widgets.checkbox_mouse_cancel") {
    aqr::checkbox checkbox = aqr::checkbox(false);
    checkbox.arrange({30, 40, 24, 24});
    aqr::detail::mouse_dispatcher input;
    const aqr::point inside{42, 52};

    for (const auto type : {aqr::mouse_event_type::leave, aqr::mouse_event_type::cancel}) {
        mouse(input, checkbox, aqr::mouse_event_type::press, inside, aqr::mouse_button::left);
        mouse(input, checkbox, type, inside);
        mouse(input, checkbox, aqr::mouse_event_type::release, inside, aqr::mouse_button::left);
        CHECK(checkbox.describe() == "checkbox(false)");
    }

    click_at(input, checkbox, inside);
    CHECK(checkbox.describe() == "checkbox(true)");
}

TEST_CASE("widgets.checkbox_mouse_repaint") {
    auto style = aqr::resolve_style(aqr::checkbox_style{}, aqr::default_theme());
    style.box_size = 24;
    style.background = aqr::rgb(0x112233);
    style.checked_background = aqr::rgb(0x445566);
    aqr::checkbox checkbox = aqr::checkbox(false).style(style);
    const aqr::window shown = aqr::window(checkbox).size(aqr::size{84, 104}).style(aqr::window_style{.padding = {30, 40, 30, 40}});
    aqr::glyph_atlas atlas;
    aqr::canvas first(atlas, 2);
    aqr::paint_window(shown, shown.size(), first);
    const auto updates = aqr::detail::element_access::updates(checkbox);
    aqr::detail::mouse_dispatcher input;
    const aqr::point inside{42, 52};
    CHECK(first.instances().size() == 2);
    expect_widget_color(checkbox, atlas, 0, *style.background);
    CHECK(!updates->needs_layout);
    CHECK(!updates->needs_paint);

    mouse(input, checkbox, aqr::mouse_event_type::press, inside, aqr::mouse_button::left);
    CHECK(checkbox.describe() == "checkbox(false)");
    CHECK(!updates->needs_layout);
    CHECK(updates->needs_paint);
    mouse(input, checkbox, aqr::mouse_event_type::release, inside, aqr::mouse_button::left);
    CHECK(checkbox.describe() == "checkbox(true)");
    CHECK(!updates->needs_layout);
    CHECK(updates->needs_paint);
    aqr::canvas checked(atlas, 2);
    aqr::paint_window(shown, shown.size(), checked);
    CHECK(checked.instances().size() == 3);
    expect_widget_color(checkbox, atlas, 0, *style.checked_hover_background);
    CHECK(!updates->needs_layout);
    CHECK(!updates->needs_paint);

    click_at(input, checkbox, inside);
    CHECK(checkbox.describe() == "checkbox(false)");
    CHECK(!updates->needs_layout);
    CHECK(updates->needs_paint);
    aqr::canvas unchecked(atlas, 2);
    aqr::paint_window(shown, shown.size(), unchecked);
    CHECK(unchecked.instances().size() == 2);
    expect_widget_color(checkbox, atlas, 0, *style.hover_background);
    CHECK(!updates->needs_layout);
    CHECK(!updates->needs_paint);
}

TEST_CASE("widgets.checkbox_label") {
    aqr::signal caption = std::string("Dark mode");
    auto style = aqr::resolve_style(aqr::checkbox_style{}, aqr::default_theme());
    style.text.size = 32;
    style.spacing = 10;
    bool checked = false;
    auto checkbox = aqr::checkbox(false)
                        .text([caption] { return caption(); })
                        .style(style)
                        .on_change([&](bool value) { checked = value; });
    const auto copy = checkbox;
    aqr::glyph_atlas atlas;

    for (const float scale : {1.0f, 2.0f}) {
        auto label = aqr::label(caption()).style(aqr::label_style{.text = style.text});
        const auto text_size = label.measure(scale);
        const auto size = checkbox.measure(scale);
        CHECK(size.width == *style.box_size + *style.spacing + text_size.width);
        CHECK(size.height == std::max(*style.box_size, text_size.height));
        checkbox.arrange({30, 40, size.width, size.height});
        aqr::canvas frame(atlas, scale);
        checkbox.paint(frame);
        CHECK(frame.instances().size() >= 2);

        if (frame.instances().size() < 2) {
            continue;
        }

        const auto& box = frame.instances().front();
        CHECK(box.rect[0] == 30 * scale);
        CHECK(box.rect[1] == std::round((40 + (size.height - *style.box_size) / 2) * scale));
        CHECK(box.rect[2] == *style.box_size * scale);
        CHECK(box.rect[3] == *style.box_size * scale);

        if (aqr::font::find(*style.text.family)) {
            CHECK(frame.instances().size() > 2);
            CHECK(frame.instances()[2].rect[0] >= (30 + *style.box_size + *style.spacing) * scale);
            expect_widget_color(checkbox, atlas, 2, *style.text.fill);
        }
    }

    const auto size = checkbox.measure(1);
    checkbox.arrange({30, 40, size.width, size.height});
    const aqr::point label_point{30 + size.width - 1, 40 + size.height / 2};
    const auto node = checkbox.hit_test(label_point);
    aqr::detail::mouse_dispatcher input;
    click_at(input, checkbox, label_point);
    CHECK(checked);
    CHECK(copy.describe() == R"(checkbox(true, "Dark mode"))");
    const auto shown = aqr::window(checkbox).padding(aqr::insets{30, 40, 30, 40});
    aqr::canvas initial(atlas, 1);
    aqr::paint_window(shown, shown.size(), initial);
    const auto updates = aqr::detail::element_access::updates(checkbox);
    caption.set("Use dark mode");
    aqr::flush_updates();
    CHECK(copy.text() == "Use dark mode");
    CHECK(updates->needs_layout);
    CHECK(updates->needs_paint);
    CHECK(copy.hit_test(label_point) == node);
    click_at(input, copy, label_point);
    CHECK(!checked);

    copy.text("Fixed label");
    caption.set("Unused label");
    aqr::flush_updates();
    CHECK(checkbox.text() == "Fixed label");
    checkbox.text("");
    const auto empty_size = checkbox.measure(1);
    CHECK(empty_size.width == *style.box_size);
    CHECK(empty_size.height == *style.box_size);
    CHECK(copy.describe() == "checkbox(false)");
}

TEST_CASE("widgets.checkbox_hover") {
    for (const bool checked : {false, true}) {
        aqr::signal source = aqr::light_theme();
        auto checkbox = aqr::checkbox(checked).text("Dark mode");
        const auto shown = aqr::window(checkbox).theme(source);
        aqr::glyph_atlas atlas;
        const auto size = checkbox.measure(1);
        aqr::canvas initial(atlas, 1);
        aqr::paint_window(shown, shown.size(), initial);
        const auto updates = aqr::detail::element_access::updates(checkbox);
        const aqr::point label_point{16 + size.width - 1, 16 + size.height / 2};
        aqr::detail::mouse_dispatcher input;
        CHECK(input.dispatch(checkbox, {.type = aqr::mouse_event_type::move, .position = label_point}));
        CHECK(!updates->needs_layout);
        CHECK(updates->needs_paint);
        expect_widget_color(checkbox, atlas, 0, checked ? source().colors.accent_hover : source().colors.control_hover);
        CHECK(!input.dispatch(checkbox, {.type = aqr::mouse_event_type::move, .position = {20, 20}}));

        source.set(aqr::dark_theme());
        aqr::flush_updates();
        CHECK(!updates->needs_layout);
        CHECK(updates->needs_paint);
        expect_widget_color(checkbox, atlas, 0, checked ? source().colors.accent_hover : source().colors.control_hover);

        if (aqr::font::find(source().font_family)) {
            expect_widget_color(checkbox, atlas, checked ? 3 : 2, source().colors.text);
        }

        aqr::canvas hovered(atlas, 1);
        aqr::paint_window(shown, shown.size(), hovered);
        CHECK(input.dispatch(checkbox, {.type = aqr::mouse_event_type::leave, .position = label_point}));
        CHECK(!updates->needs_layout);
        CHECK(updates->needs_paint);
        expect_widget_color(checkbox, atlas, 0, checked ? source().colors.accent : source().colors.surface);

        auto style = aqr::resolve_style(aqr::checkbox_style{}, source());
        style.hover_background = aqr::rgb(0x123456);
        style.checked_hover_background = aqr::rgb(0x654321);
        checkbox.style(style);
        mouse(input, checkbox, aqr::mouse_event_type::move, label_point);
        expect_widget_color(checkbox, atlas, 0, checked ? *style.checked_hover_background : *style.hover_background);
        mouse(input, checkbox, aqr::mouse_event_type::press, label_point, aqr::mouse_button::left);
        mouse(input, checkbox, aqr::mouse_event_type::cancel, label_point);
        expect_widget_color(checkbox, atlas, 0, checked ? *style.checked_background : *style.background);
        mouse(input, checkbox, aqr::mouse_event_type::release, {0, 0}, aqr::mouse_button::left);
        CHECK(checkbox.describe() == std::format("checkbox({}, {:?})", checked, checkbox.text()));

        source.update([](aqr::theme& theme) { theme.font_size += 12; });
        aqr::flush_updates();
        checkbox.style([]() { const auto source = aqr::current_theme(); return aqr::resolve_style(aqr::checkbox_style{}, source); });
        CHECK(updates->needs_layout);
        CHECK(updates->needs_paint);
    }
}

TEST_CASE("widgets.slider_thumb_hover") {
    aqr::signal source = aqr::light_theme();
    int changes = 0;
    auto slider = aqr::slider(5, 0, 10)
                      .steps(4)
                      .on_change([&](int) { ++changes; })
                      .style([]() {
                          const auto theme = aqr::current_theme();
                          auto style = aqr::resolve_style(aqr::slider_style{}, theme);
                          style.width = 120;
                          style.height = 24;
                          style.thumb_radius = 10;
                          return style;
                      });
    const auto shown = aqr::window(slider)
                           .size(aqr::size{180, 104})
                           .style(aqr::window_style{.padding = {30, 40, 30, 40}})
                           .theme(source);
    aqr::glyph_atlas atlas;
    aqr::canvas initial(atlas, 1);
    aqr::paint_window(shown, shown.size(), initial);
    const auto updates = aqr::detail::element_access::updates(slider);
    const auto expect_thumb = [&](aqr::color expected) {
        aqr::canvas frame(atlas, 1);
        slider.paint(frame);
        expect_widget_color(slider, atlas, frame.instances().size() - 1, expected);
    };
    aqr::detail::mouse_dispatcher input;
    CHECK(!input.dispatch(slider, {.type = aqr::mouse_event_type::move, .position = {40, 52}}));
    CHECK(!input.dispatch(slider, {.type = aqr::mouse_event_type::move, .position = {99, 61}}));
    CHECK(!updates->needs_layout);
    CHECK(!updates->needs_paint);
    expect_thumb(source().colors.accent);
    CHECK(input.dispatch(slider, {.type = aqr::mouse_event_type::move, .position = {90, 52}}));
    CHECK(!updates->needs_layout);
    CHECK(updates->needs_paint);
    expect_thumb(source().colors.accent_hover);
    CHECK(!input.dispatch(slider, {.type = aqr::mouse_event_type::move, .position = {91, 52}}));
    CHECK(changes == 0);

    source.set(aqr::dark_theme());
    aqr::flush_updates();
    expect_thumb(source().colors.accent_hover);
    CHECK(!updates->needs_layout);
    aqr::canvas hovered(atlas, 1);
    aqr::paint_window(shown, shown.size(), hovered);
    CHECK(input.dispatch(slider, {.type = aqr::mouse_event_type::move, .position = {40, 52}}));
    CHECK(!updates->needs_layout);
    CHECK(updates->needs_paint);
    expect_thumb(source().colors.accent);

    click_at(input, slider, {140, 52});
    CHECK(changes == 1);
    expect_thumb(source().colors.accent_hover);
    mouse(input, slider, aqr::mouse_event_type::press, {140, 52}, aqr::mouse_button::left);
    mouse(input, slider, aqr::mouse_event_type::move, {200, 52});
    expect_thumb(source().colors.accent);
    mouse(input, slider, aqr::mouse_event_type::move, {140, 52});
    expect_thumb(source().colors.accent_hover);
    mouse(input, slider, aqr::mouse_event_type::release, {128, 52}, aqr::mouse_button::left);
    expect_thumb(source().colors.accent);
    CHECK(changes == 1);

    for (const auto type : {aqr::mouse_event_type::leave, aqr::mouse_event_type::cancel}) {
        mouse(input, slider, aqr::mouse_event_type::press, {140, 52}, aqr::mouse_button::left);
        expect_thumb(source().colors.accent_hover);
        mouse(input, slider, type, {140, 52});
        expect_thumb(source().colors.accent);
        mouse(input, slider, aqr::mouse_event_type::move, {40, 52});
        CHECK(changes == 1);
    }

    auto style = aqr::resolve_style(aqr::slider_style{}, source());
    style.thumb_radius = 10;
    style.hover_thumb = aqr::rgb(0x123456);
    slider.style(style);
    mouse(input, slider, aqr::mouse_event_type::move, {140, 52});
    expect_thumb(*style.hover_thumb);
}

TEST_CASE("widgets.checkbox_theme_callback") {
    bool dark = false;
    int calls = 0;
    aqr::signal source = aqr::light_theme();
    std::shared_ptr<aqr::detail::update_state> updates;
    aqr::checkbox checkbox = aqr::checkbox(dark).on_change([&](bool checked) {
        ++calls;
        CHECK(dark != checked);
        CHECK(!updates->needs_layout);
        CHECK(updates->needs_paint);
        dark = checked;
        source.set(checked ? aqr::dark_theme() : aqr::light_theme());
    });
    const aqr::window shown = aqr::window(checkbox).theme(source).padding(aqr::insets::uniform(16));
    aqr::glyph_atlas atlas;
    aqr::canvas first(atlas, 1);
    aqr::paint_window(shown, shown.size(), first);
    updates = aqr::detail::element_access::updates(checkbox);
    CHECK(same_color(first.clear_color(), aqr::light_theme().colors.background));
    expect_widget_color(checkbox, atlas, 0, aqr::light_theme().colors.surface);
    aqr::detail::mouse_dispatcher input;
    const aqr::point inside{20, 20};

    mouse(input, checkbox, aqr::mouse_event_type::release, inside, aqr::mouse_button::left);
    click_at(input, checkbox, inside, aqr::mouse_button::right);
    click_at(input, checkbox, inside, aqr::mouse_button::middle);
    mouse(input, checkbox, aqr::mouse_event_type::press, inside, aqr::mouse_button::left);
    mouse(input, checkbox, aqr::mouse_event_type::cancel, inside);
    mouse(input, checkbox, aqr::mouse_event_type::release, inside, aqr::mouse_button::left);
    mouse(input, checkbox, aqr::mouse_event_type::press, inside, aqr::mouse_button::left);
    mouse(input, checkbox, aqr::mouse_event_type::release, {0, 0}, aqr::mouse_button::left);
    CHECK(calls == 0);
    CHECK(!dark);

    click_at(input, checkbox, inside);
    CHECK(calls == 1);
    CHECK(dark);
    aqr::flush_updates();
    aqr::canvas dark_frame(atlas, 1);
    aqr::paint_window(shown, shown.size(), dark_frame);
    CHECK(same_color(dark_frame.clear_color(), aqr::dark_theme().colors.background));
    expect_widget_color(checkbox, atlas, 0, aqr::dark_theme().colors.accent_hover);

    click_at(input, checkbox, inside);
    CHECK(calls == 2);
    CHECK(!dark);
    aqr::flush_updates();
    aqr::canvas light_frame(atlas, 1);
    aqr::paint_window(shown, shown.size(), light_frame);
    CHECK(same_color(light_frame.clear_color(), aqr::light_theme().colors.background));
    expect_widget_color(checkbox, atlas, 0, aqr::light_theme().colors.control_hover);
}

TEST_CASE("widgets.checkbox_callback_styles") {
    static_assert(!std::constructible_from<aqr::checkbox, bool, decltype([](bool) { return 1; })>);
    static_assert(!std::constructible_from<aqr::checkbox, bool, decltype([] {})>);

    std::array<bool, 5> values{};
    int calls = 0;
    std::function<void(bool)> on_change = [&](bool checked) {
        CHECK(checked);
        ++calls;
    };
    aqr::signal source = aqr::light_theme();
    auto style = aqr::resolve_style(aqr::checkbox_style{}, aqr::default_theme());
    style.checked_background = aqr::rgb(0x123456);
    std::function<aqr::checkbox_style()> theme_style = []() {
        const auto theme = aqr::current_theme();
        auto style = aqr::resolve_style(aqr::checkbox_style{}, theme);
        style.checked_background = theme.colors.text;
        return style;
    };
    aqr::checkbox compatible = aqr::checkbox(values[0]);
    aqr::checkbox fixed = aqr::checkbox(values[1]).on_change(on_change).style(style);
    aqr::checkbox themed = aqr::checkbox(values[2]).on_change(on_change).style(theme_style);
    aqr::checkbox empty_style = aqr::checkbox(values[3]).on_change(on_change).style(aqr::checkbox_style{});
    aqr::checkbox generic_style =
        aqr::checkbox(values[4]).style([](auto&&...) { return aqr::resolve_style(aqr::checkbox_style{}, aqr::current_theme()); });
    const std::array controls{compatible, fixed, themed, empty_style, generic_style};
    aqr::detail::mouse_dispatcher input;

    for (const auto& control : controls) {
        aqr::detail::element_access::mount(control, source);
        control.arrange({30, 40, 24, 24});
        click_at(input, control, {42, 52});
        CHECK(control.describe() == "checkbox(true)");
    }

    CHECK(calls == 3);
    CHECK(std::ranges::none_of(values, [](bool value) { return value; }));

    aqr::glyph_atlas atlas;
    expect_widget_color(fixed, atlas, 0, *style.checked_background);
    expect_widget_color(themed, atlas, 0, source().colors.text);
    source.set(aqr::dark_theme());
    aqr::flush_updates();
    expect_widget_color(fixed, atlas, 0, *style.checked_background);
    expect_widget_color(themed, atlas, 0, source().colors.text);
    expect_widget_color(empty_style, atlas, 0, source().colors.accent);
}

TEST_CASE("widgets.checkbox_callback_lifetime") {
    auto value = std::make_shared<bool>(false);
    const std::weak_ptr<bool> value_lifetime = value;
    aqr::element root;
    int calls = 0;
    root = aqr::checkbox(*value).on_change([&](bool checked) {
        ++calls;
        CHECK(checked);
        CHECK(!*value);
        root = {};
        value.reset();
    });
    root.arrange({30, 40, 24, 24});
    const aqr::point inside{42, 52};
    const std::weak_ptr<aqr::detail::node> node_lifetime = root.hit_test(inside);
    aqr::detail::mouse_dispatcher input;
    click_at(input, root, inside);
    CHECK(calls == 1);
    CHECK(root.describe() == "empty");
    CHECK(value_lifetime.expired());
    CHECK(node_lifetime.expired());
    mouse(input, root, aqr::mouse_event_type::release, inside, aqr::mouse_button::left);
    CHECK(calls == 1);
}

auto palette(const aqr::theme_colors& colors) {
    return std::array{colors.text, colors.control, colors.control_hover, colors.control_pressed, colors.border, colors.surface, colors.accent, colors.accent_hover, colors.on_accent, colors.track, colors.background};
}

TEST_CASE("widgets.theme_presets") {
    const auto light = aqr::light_theme();
    const auto dark = aqr::dark_theme();
    CHECK(std::ranges::equal(palette(aqr::default_theme().colors), palette(light.colors), same_color));
    CHECK(dark.colors.background.r + dark.colors.background.g + dark.colors.background.b < light.colors.background.r + light.colors.background.g + light.colors.background.b);
    CHECK(light.font_family == dark.font_family);
    CHECK(light.font_size == dark.font_size);
    CHECK(std::tie(light.corner_radius, light.border_width, light.small_corner_radius) == std::tie(dark.corner_radius, dark.border_width, dark.small_corner_radius));

    auto changed = aqr::dark_theme();
    changed.colors.text = light.colors.text;
    changed.font_size += 10;
    CHECK(std::ranges::equal(palette(aqr::dark_theme().colors), palette(dark.colors), same_color));
    CHECK(aqr::dark_theme().font_size == dark.font_size);
    changed = aqr::light_theme();
    changed.colors.background = dark.colors.background;
    CHECK(same_color(aqr::light_theme().colors.background, light.colors.background));
    CHECK(same_color(aqr::default_theme().colors.background, light.colors.background));
}

TEST_CASE("widgets.dark_mode") {
    const auto light = aqr::light_theme();
    const auto dark = aqr::dark_theme();
    aqr::signal source = light;
    aqr::button button = aqr::button("");
    aqr::label label = aqr::label("Text");
    bool checked = true;
    bool unchecked = false;
    int level = 5;
    std::string text = "Text";
    aqr::checkbox checked_box = aqr::checkbox(checked);
    aqr::checkbox unchecked_box = aqr::checkbox(unchecked);
    aqr::slider slider = aqr::slider(level, 0, 10);
    aqr::text_input input = aqr::text_input(text);
    const auto measured = std::make_shared<measured_node>();
    const aqr::window shown =
        aqr::window(aqr::column({button, label, checked_box, unchecked_box, slider, input, aqr::element(measured)}))
            .theme(source);
    aqr::glyph_atlas atlas;
    aqr::canvas first(atlas, 1);
    aqr::paint_window(shown, shown.size(), first);
    CHECK(same_color(first.clear_color(), light.colors.background));
    CHECK(measured->measures == 1);

    source.set(aqr::dark_theme());
    aqr::flush_updates();
    const auto updates = aqr::detail::element_access::updates(shown.root());
    CHECK(updates->needs_paint);
    CHECK(!updates->needs_layout);
    aqr::canvas dark_frame(atlas, 1);
    aqr::paint_window(shown, shown.size(), dark_frame);
    CHECK(measured->measures == 1);
    CHECK(same_color(dark_frame.clear_color(), dark.colors.background));
    expect_widget_color(button, atlas, 0, dark.colors.control);
    expect_widget_color(button, atlas, 1, dark.colors.border);
    expect_widget_color(checked_box, atlas, 0, dark.colors.accent);
    expect_widget_color(checked_box, atlas, 1, dark.colors.on_accent);
    expect_widget_color(unchecked_box, atlas, 0, dark.colors.surface);
    expect_widget_color(unchecked_box, atlas, 1, dark.colors.border);
    expect_widget_color(slider, atlas, 0, dark.colors.track);
    expect_widget_color(slider, atlas, 1, dark.colors.accent);
    expect_widget_color(slider, atlas, 2, dark.colors.accent);
    expect_widget_color(input, atlas, 0, dark.colors.surface);
    expect_widget_color(input, atlas, 1, dark.colors.border);

    if (aqr::font::find(dark.font_family)) {
        expect_widget_color(label, atlas, 0, dark.colors.text);
        expect_widget_color(input, atlas, 2, dark.colors.text);
    }

    aqr::detail::mouse_dispatcher mouse_input;
    const aqr::point inside{20, 20};
    mouse(mouse_input, shown.content(), aqr::mouse_event_type::move, inside);
    expect_widget_color(button, atlas, 0, dark.colors.control_hover);
    mouse(mouse_input, shown.content(), aqr::mouse_event_type::press, inside, aqr::mouse_button::left);
    expect_widget_color(button, atlas, 0, dark.colors.control_pressed);
    mouse(mouse_input, shown.content(), aqr::mouse_event_type::leave, inside);

    source.set(aqr::light_theme());
    aqr::flush_updates();
    CHECK(updates->needs_paint);
    CHECK(!updates->needs_layout);
    aqr::canvas restored(atlas, 1);
    aqr::paint_window(shown, shown.size(), restored);
    CHECK(measured->measures == 1);
    CHECK(same_color(restored.clear_color(), light.colors.background));
    expect_widget_color(button, atlas, 0, light.colors.control);
    expect_widget_color(checked_box, atlas, 0, light.colors.accent);
    expect_widget_color(input, atlas, 0, light.colors.surface);
}

TEST_CASE("widgets.window_theme_background") {
    static_assert(std::is_aggregate_v<aqr::window_style>);
    aqr::signal source = aqr::dark_theme();
    aqr::window shown = aqr::window(aqr::element{}).theme(source);
    aqr::glyph_atlas atlas;
    aqr::canvas empty(atlas, 1);
    aqr::paint_window(shown, shown.size(), empty);
    CHECK(empty.instances().empty());
    CHECK(same_color(empty.clear_color(), source().colors.background));

    const auto white = aqr::rgb(0xffffff);
    shown.style(aqr::window_style{.background = white, .padding = {2, 3, 4, 5}});
    aqr::canvas fixed_background(atlas, 1);
    aqr::paint_window(shown, shown.size(), fixed_background);
    CHECK(shown.style().background.has_value());
    CHECK(same_color(fixed_background.clear_color(), white));

    shown.style(aqr::window_style{.padding = shown.style().padding});
    aqr::canvas inherited(atlas, 1);
    aqr::paint_window(shown, shown.size(), inherited);
    CHECK(same_color(inherited.clear_color(), source().colors.background));

    source.set(aqr::light_theme());
    aqr::canvas light_empty(atlas, 1);
    aqr::paint_window(shown, shown.size(), light_empty);
    CHECK(same_color(light_empty.clear_color(), source().colors.background));

    shown.content(aqr::button("").style(aqr::button_style{}));
    aqr::canvas fixed_content(atlas, 1);
    aqr::paint_window(shown, shown.size(), fixed_content);
    source.set(aqr::dark_theme());
    aqr::canvas dark_content(atlas, 1);
    aqr::paint_window(shown, shown.size(), dark_content);
    CHECK(same_color(dark_content.clear_color(), source().colors.background));
    expect_widget_color(shown.content(), atlas, 0, source().colors.control);
}

TEST_CASE("widgets.style_resolution") {
    static_assert(std::same_as<decltype(aqr::text_style::family), std::optional<std::string>>);
    static_assert(std::same_as<decltype(aqr::text_style::size), std::optional<float>>);
    static_assert(std::same_as<decltype(aqr::button_style::text), aqr::text_style>);
    static_assert(std::same_as<decltype(aqr::button_style::padding), std::optional<aqr::insets>>);
    static_assert(std::same_as<decltype(aqr::checkbox_style::box_size), std::optional<float>>);
    static_assert(std::same_as<decltype(aqr::slider_style::width), std::optional<float>>);
    static_assert(std::same_as<decltype(aqr::label_style::text), aqr::text_style>);
    static_assert(std::same_as<decltype(aqr::text_input_style::background), std::optional<aqr::color>>);
    static_assert(std::same_as<decltype(aqr::scroll_view_style::thumb), std::optional<aqr::color>>);

    auto source = aqr::dark_theme();
    source.font_size = 22;
    const aqr::control_metrics metrics{.control_padding = {3, 4, 5, 6}};
    aqr::button_style overrides;
    overrides.border_width = 0;
    overrides.text.fill = aqr::rgb(0x123456);
    const auto resolved = aqr::resolve_style(overrides, source, metrics);
    CHECK(resolved.text.family == source.font_family);
    CHECK(resolved.text.size == source.font_size);
    CHECK(same_color(*resolved.text.fill, *overrides.text.fill));
    CHECK(*resolved.padding == metrics.control_padding);
    CHECK(resolved.border_width == 0);
    CHECK(same_color(*resolved.background, source.colors.control));

    const aqr::button_style snapshot = resolved;
    CHECK(snapshot.padding.has_value());
    CHECK(snapshot.text.family.has_value());
    CHECK(snapshot.background.has_value());
    const auto expected = aqr::button("").style(snapshot).measure(1);
    const auto fixed = aqr::button("").style(resolved).measure(1);
    const auto function = aqr::button("").style([resolved]() { return resolved; }).measure(1);
    CHECK(fixed.width == expected.width);
    CHECK(fixed.height == expected.height);
    CHECK(function.width == expected.width);
    CHECK(function.height == expected.height);
}

TEST_CASE("widgets.font_style") {
    auto source = aqr::default_theme();
    source.font_weight = aqr::font_weight::medium;
    const auto inherited = aqr::resolve_style(aqr::text_style{}, source);
    CHECK(inherited.weight == aqr::font_weight::medium);
    CHECK(inherited.italic == false);
    const auto bold = aqr::resolve_style(aqr::text_style{.weight = aqr::font_weight::bold, .italic = true}, source);
    CHECK(bold.weight == aqr::font_weight::bold);
    CHECK(bold.italic == true);
    CHECK(!aqr::detail::same_text_metrics(inherited, bold));
    CHECK(!aqr::detail::same_text_metrics(inherited, aqr::resolve_style(aqr::text_style{.italic = true}, source)));

    if (!aqr::font::find(aqr::default_theme().font_family)) {
        return;
    }

    const aqr::signal weight = 400;
    const auto text = aqr::label("Weighted text").style([=]() {
        return aqr::label_style{.text = {.weight = aqr::font_weight{weight()}}};
    });
    const aqr::column root(text);
    const float regular = text.measure(1).width;
    weight.set(900);
    aqr::flush_updates();
    CHECK(text.measure(1).width > regular);
}

TEST_CASE("widgets.partial_button_style") {
    aqr::button_style overrides;
    CHECK(!overrides.padding);
    CHECK(!overrides.corner_radius);
    CHECK(!overrides.border_width);
    CHECK(!overrides.background);
    CHECK(!overrides.border);
    CHECK(!overrides.hover_background);
    CHECK(!overrides.pressed_background);
    CHECK(!overrides.text.family);
    CHECK(!overrides.text.size);
    CHECK(!overrides.text.fill);

    const auto background = aqr::rgb(0x123456);
    const auto text_fill = aqr::rgb(0x654321);
    overrides.padding = aqr::insets{};
    overrides.border_width = 0;
    overrides.background = background;
    overrides.text.fill = text_fill;
    aqr::signal source = aqr::light_theme();
    auto control = aqr::button("Text").style(overrides);
    aqr::detail::element_access::mount(control, source);
    aqr::glyph_atlas atlas;

    const auto check = [&] {
        const auto current_theme = source();
        auto expected_style = aqr::resolve_style(aqr::button_style{}, current_theme);
        expected_style.padding = overrides.padding;
        expected_style.border_width = overrides.border_width;
        expected_style.background = overrides.background;
        expected_style.text.fill = overrides.text.fill;
        const auto expected_size = aqr::button("Text").style(expected_style).measure(1);
        const auto size = control.measure(1);
        CHECK(size.width == expected_size.width);
        CHECK(size.height == expected_size.height);
        control.arrange({0, 0, 160, 60});
        aqr::canvas frame(atlas, 1);
        control.paint(frame);
        CHECK(!frame.instances().empty());

        if (frame.instances().empty()) {
            return;
        }

        CHECK(same_color(background, {frame.instances()[0].color[0], frame.instances()[0].color[1], frame.instances()[0].color[2], frame.instances()[0].color[3]}));
        CHECK(frame.instances()[0].shape[0] == current_theme.corner_radius);
        CHECK(frame.instances().size() >= 2);

        if (frame.instances().size() >= 2) {
            CHECK(frame.instances()[1].shape[1] == 0);
        }

        if (aqr::font::find(current_theme.font_family)) {
            expect_widget_color(control, atlas, 2, text_fill);
        }
    };
    check();
    source.update([](aqr::theme& theme) {
        theme = aqr::dark_theme();
        theme.font_size = 28;
        theme.corner_radius = 11;
    });
    aqr::flush_updates();
    check();

    overrides.padding = std::nullopt;
    overrides.border_width = std::nullopt;
    overrides.background = std::nullopt;
    overrides.text.fill = std::nullopt;
    control.style(overrides);
    const auto expected = aqr::button("Text").style(aqr::resolve_style(aqr::button_style{}, source())).measure(1);
    const auto size = control.measure(1);
    CHECK(size.width == expected.width);
    CHECK(size.height == expected.height);
    expect_background(control, atlas, source().colors.control);

    aqr::detail::element_access::unmount(control);
    aqr::signal other_source = aqr::light_theme();
    aqr::detail::element_access::mount(control, other_source);
    expect_background(control, atlas, other_source().colors.control);
}

TEST_CASE("widgets.button_theme") {
    static_assert(std::is_aggregate_v<aqr::text_style>);
    static_assert(std::is_aggregate_v<aqr::button_style>);

    aqr::theme theme;
    theme.colors.text = aqr::rgb(0x102030);
    theme.colors.control = aqr::rgb(0x203040);
    theme.colors.control_hover = aqr::rgb(0x405060);
    theme.colors.control_pressed = aqr::rgb(0x607080);
    theme.colors.border = {0.25f, 0.5f, 0.75f, 0.5f};
    theme.font_family = "monospace";
    theme.font_size = 24;
    theme.corner_radius = 9;
    theme.border_width = 3;
    const aqr::button_style style = aqr::resolve_style(aqr::button_style{}, theme, aqr::control_metrics{.control_padding = {3, 5, 7, 11}});
    const aqr::text_style text_style = aqr::resolve_style(aqr::text_style{}, theme);
    CHECK(*style.text.family == theme.font_family);
    CHECK(style.text.size == theme.font_size);
    CHECK(text_style.family == theme.font_family);
    CHECK(text_style.size == theme.font_size);

    aqr::button button = aqr::button("Go").style(style);
    const auto measured = button.measure(1);
    aqr::button_style without_padding = style;
    without_padding.padding = aqr::insets{};
    const auto content = aqr::button("Go").style(without_padding).measure(1);
    CHECK(std::abs(measured.width - content.width - 10) < 0.001f);
    CHECK(std::abs(measured.height - content.height - 16) < 0.001f);

    button.arrange({10, 20, 180, 70});
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 2);
    button.measure(2);
    button.paint(frame);
    CHECK(frame.instances().size() >= 2);

    if (frame.instances().size() >= 2) {
        const auto& background = frame.instances()[0];
        const auto& border = frame.instances()[1];
        CHECK(background.shape[0] == 18);
        CHECK(border.shape[0] == 18);
        CHECK(border.shape[1] == 6);
        CHECK(border.color[0] == theme.colors.border.r);
        CHECK(border.color[1] == theme.colors.border.g);
        CHECK(border.color[2] == theme.colors.border.b);
        CHECK(border.color[3] == theme.colors.border.a);
    }

    if (aqr::font::find(theme.font_family)) {
        CHECK(frame.instances().size() > 2);

        for (const auto& glyph : frame.instances().subspan(2)) {
            CHECK(glyph.shape[2] == aqr::detail::kind_glyph);
            CHECK(glyph.color[0] == theme.colors.text.r);
            CHECK(glyph.color[1] == theme.colors.text.g);
            CHECK(glyph.color[2] == theme.colors.text.b);
            CHECK(glyph.color[3] == theme.colors.text.a);
        }

        aqr::theme small = theme;
        small.font_size = 12;
        const auto small_size = aqr::button("Go").style(aqr::resolve_style(aqr::button_style{}, small, aqr::control_metrics{.control_padding = {3, 5, 7, 11}})).measure(1);
        CHECK(measured.width > small_size.width);
        CHECK(measured.height > small_size.height);
    }

    aqr::detail::mouse_dispatcher input;
    const aqr::point inside{40, 30};
    button.measure(1);
    expect_background(button, atlas, theme.colors.control);
    mouse(input, button, aqr::mouse_event_type::move, inside);
    expect_background(button, atlas, theme.colors.control_hover);
    mouse(input, button, aqr::mouse_event_type::press, inside, aqr::mouse_button::left);
    expect_background(button, atlas, theme.colors.control_pressed);
    mouse(input, button, aqr::mouse_event_type::release, inside, aqr::mouse_button::left);
    mouse(input, button, aqr::mouse_event_type::leave, inside);

    theme.colors.control = aqr::rgb(0xffffff);
    theme.font_size = 48;
    expect_background(button, atlas, *style.background);
    CHECK(style.text.size == 24);
    const auto copied_size = aqr::button("Go").style(style).measure(1);
    CHECK(copied_size.width == measured.width);
    CHECK(copied_size.height == measured.height);

    aqr::button_style override_style = aqr::resolve_style(aqr::button_style{}, theme);
    override_style.background = aqr::rgb(0xabcdef);
    aqr::button overridden = aqr::button("").style(override_style);
    overridden.arrange({0, 0, 80, 30});
    expect_background(overridden, atlas, *override_style.background);

    aqr::button designated = aqr::button("").style(aqr::button_style{.background = aqr::rgb(0x123456)});
    designated.arrange({0, 0, 80, 30});
    expect_background(designated, atlas, aqr::rgb(0x123456));
}

TEST_CASE("widgets.text_input_value_change") {
    aqr::signal<std::string> text = std::string("A");
    aqr::text_input input = aqr::text_input(text);
    const auto measured = std::make_shared<measured_node>();
    const aqr::window shown = aqr::window(aqr::column({input, aqr::element(measured)}));
    aqr::glyph_atlas atlas;
    aqr::canvas first(atlas, 1);
    aqr::paint_window(shown, shown.size(), first);
    CHECK(measured->measures == 1);
    const float width = aqr::detail::element_access::node_of(input)->bounds().width;

    text.set("A much longer value than the field has room for");
    aqr::canvas changed(atlas, 1);
    aqr::paint_window(shown, shown.size(), changed);
    CHECK(measured->measures == 1);
    CHECK(aqr::detail::element_access::node_of(input)->bounds().width == width);

    if (aqr::font::find(aqr::default_theme().font_family)) {
        CHECK(changed.instances().size() > first.instances().size());
    }

    text.set("");
    aqr::canvas cleared(atlas, 1);
    aqr::paint_window(shown, shown.size(), cleared);
    CHECK(measured->measures == 1);
    CHECK(cleared.instances().size() == 2);
}

TEST_CASE("widgets.text_input_signal_binding") {
    aqr::signal<std::string> text = std::string("A");
    const aqr::text_input first = aqr::text_input(text);
    const aqr::text_input second = aqr::text_input(text);
    CHECK(first.describe() == "text_input(\"A\")");
    text.set("B");
    CHECK(first.describe() == "text_input(\"A\")");
    aqr::flush_updates();
    CHECK(first.describe() == "text_input(\"B\")");
    CHECK(second.describe() == "text_input(\"B\")");

    std::string initial = "C";
    const aqr::text_input copied = aqr::text_input(initial);
    initial = "D";
    CHECK(copied.describe() == "text_input(\"C\")");
}

TEST_CASE("widgets.window_requests") {
    aqr::signal show = false;
    aqr::signal branch = true;
    int built = 0;
    const auto request = aqr::window_when(show, [&] {
        ++built;
        return aqr::window(aqr::label("Settings"));
    });
    const auto root = aqr::column({aqr::label("Main"), aqr::when(branch, [=] { return request; })});
    aqr::detail::element_access::mount(root, aqr::signal<aqr::theme>(aqr::default_theme()));
    aqr::flush_updates();
    CHECK(aqr::detail::open_windows(root).empty());

    show.set(true);
    const auto open = aqr::detail::open_windows(root);
    CHECK(open.size() == 1);
    CHECK(open[0] == aqr::detail::element_access::node_of(request));
    CHECK(built == 0);

    const auto size = root.measure(1);
    CHECK(size.height == aqr::label("Main").measure(1).height);
    root.arrange({0, 0, size.width, size.height});
    std::vector<std::shared_ptr<aqr::detail::node>> path;
    root.hit_path({1, 1}, path);
    CHECK(!std::ranges::contains(path, aqr::detail::element_access::node_of(request)));

    branch.set(false);
    aqr::flush_updates();
    CHECK(aqr::detail::open_windows(root).empty());
    branch.set(true);
    aqr::flush_updates();
    CHECK(aqr::detail::open_windows(root).size() == 1);

    CHECK_ABORTS(aqr::window_when(aqr::signal(true), nullptr));
}

TEST_CASE("widgets.window_follows_drag") {
    const aqr::signal show = true;
    const aqr::signal offset = aqr::point{12, 8};
    const auto plain = aqr::window_when(show, [] { return aqr::window(aqr::label("Plain")); });
    const auto carried = aqr::window_when(show, [] { return aqr::window(aqr::label("Panel")); }).follow_drag(offset);
    const auto root = aqr::column({plain, carried});
    aqr::detail::element_access::mount(root, aqr::signal<aqr::theme>(aqr::default_theme()));
    const auto open = aqr::detail::open_windows(root);
    REQUIRE(open.size() == 2);
    CHECK(!open[0]->follow_drag);
    REQUIRE(open[1]->follow_drag);
    CHECK(open[1]->follow_drag() == aqr::point{12, 8});
    offset.set({30, 4});
    CHECK(open[1]->follow_drag() == aqr::point{30, 4});
}

TEST_CASE("widgets.window_inherits_theme") {
    const aqr::signal<aqr::theme> outer(aqr::default_theme());

    const auto plain = aqr::window(aqr::label("Plain"));
    aqr::detail::window_access::inherit(plain, outer);
    CHECK(plain.theme().same_source(outer));

    const aqr::signal<aqr::theme> own(aqr::default_theme());
    const auto styled = aqr::window(aqr::label("Styled")).theme(own);
    aqr::detail::window_access::inherit(styled, outer);
    CHECK(styled.theme().same_source(own));
    const auto computed = aqr::window(aqr::label("Computed")).theme([] { return aqr::default_theme(); });
    aqr::detail::window_access::inherit(computed, outer);
    CHECK(!computed.theme().same_source(outer));

    auto changed = aqr::default_theme();
    changed.colors.background = aqr::rgb(0x123456);
    const auto themed_style = aqr::window(aqr::label("Style")).style([]() {
        const auto theme = aqr::current_theme();
        return aqr::window_style{.background = theme.colors.background};
    });
    aqr::detail::window_access::inherit(themed_style, outer);
    outer.set(changed);
    aqr::flush_updates();
    CHECK((themed_style.style().background && themed_style.style().background->b == changed.colors.background.b));

    const aqr::signal<aqr::theme> section(aqr::default_theme());
    const auto root = aqr::column({aqr::themed(section, aqr::window_when(aqr::signal(true), [] { return aqr::window(aqr::label("Inner")); }))});
    aqr::detail::element_access::mount(root, outer);
    aqr::flush_updates();
    const auto open = aqr::detail::open_windows(root);
    CHECK((open.size() == 1 && open[0]->theme_source() && open[0]->theme_source()->same_source(section)));
}

TEST_CASE("widgets.dialog_requests") {
    aqr::signal show = false;
    const auto request = aqr::dialog(show, [] { return aqr::window(aqr::label("Confirm")); });
    const auto root = aqr::column({aqr::label("Main"), request, aqr::window_when(show, [] { return aqr::window(aqr::label("Plain")); })});
    aqr::detail::element_access::mount(root, aqr::signal<aqr::theme>(aqr::default_theme()));
    aqr::flush_updates();
    CHECK(root.describe().contains("dialog"));
    CHECK(aqr::detail::open_windows(root).empty());

    show.set(true);
    const auto open = aqr::detail::open_windows(root);
    CHECK(open.size() == 2);
    CHECK(open[0] == aqr::detail::element_access::node_of(request));
    CHECK(open[0]->modal);
    CHECK(!open[1]->modal);

    CHECK_ABORTS(aqr::dialog(aqr::signal(true), nullptr));
}

TEST_CASE("widgets.window_options") {
    const auto plain = aqr::window(aqr::label("Plain"));
    CHECK(plain.decorations());
    CHECK(plain.resizable());
    CHECK(!plain.transparent());
    CHECK(!plain.maximized());
    CHECK(!plain.fullscreen());
    CHECK(plain.app_id().empty());
    CHECK(plain.icon().empty());
    CHECK(plain.session_name().empty());
    CHECK(plain.session_reason() == aqr::session_reason::launch);
    CHECK(plain.tag().empty());

    aqr::signal framed = false;
    aqr::signal maximized = true;
    const auto icon = aqr::image::from_rgba(2, 1, {255, 0, 0, 255, 0, 255, 0, 255});
    const auto custom = aqr::window(aqr::label("Custom"))
                            .decorations([=] { return framed(); })
                            .resizable(false)
                            .maximized(maximized)
                            .fullscreen(aqr::signal(false))
                            .app_id("org.example.test")
                            .session_name("main")
                            .session_reason(aqr::session_reason::recover)
                            .tag("main window")
                            .icon(icon)
                            .transparent(true);
    CHECK(!custom.decorations());
    CHECK(!custom.resizable());
    CHECK(custom.transparent());
    framed.set(true);
    CHECK(custom.decorations());
    CHECK((custom.maximized() && custom.maximized()->same_source(maximized)));
    CHECK((custom.fullscreen() && !aqr::untracked(*custom.fullscreen())));
    CHECK(custom.app_id() == "org.example.test");
    CHECK(custom.icon().width() == 2);
    CHECK(custom.session_name() == "main");
    CHECK(custom.session_reason() == aqr::session_reason::recover);
    CHECK(custom.tag() == "main window");

    CHECK(plain.fullscreen_monitor().empty());
    CHECK(!plain.current_monitors());
    CHECK(aqr::untracked(aqr::monitors).empty());
    CHECK(aqr::untracked(aqr::keyboard_locks) == aqr::key_locks{});
    aqr::signal chosen = std::string("DP-1");
    const aqr::signal<std::vector<std::string>> shown_on{std::vector<std::string>{}};
    const auto placed = aqr::window(aqr::label("Placed")).fullscreen_monitor(chosen).current_monitors(shown_on);
    CHECK((placed.fullscreen_monitor() == "DP-1" && placed.current_monitors() && placed.current_monitors()->same_source(shown_on)));
    chosen.set("HDMI-A-1");
    CHECK(placed.fullscreen_monitor() == "HDMI-A-1");
}

TEST_CASE("widgets.label_direction") {
    if (!aqr::font::find(aqr::default_theme().font_family)) {
        return;
    }

    const auto drawn_left = [](const aqr::label& text) {
        const auto size = text.measure(1);
        text.arrange({10, 0, 200, size.height});
        aqr::glyph_atlas atlas;
        aqr::canvas frame(atlas, 1);
        text.paint(frame);
        return std::ranges::min(frame.instances() | std::views::transform([](const auto& instance) { return instance.rect[0]; }));
    };

    const aqr::label hebrew = aqr::label("\u05d0\u05d1");
    const float width = hebrew.measure(1).width;
    CHECK(drawn_left(hebrew) >= 210 - width - 1);
    CHECK(drawn_left(aqr::label("\u05d0\u05d1").alignment(aqr::text_alignment::end)) < 10 + 1 + width / 2);
    CHECK(drawn_left(aqr::label("ab")) < 20);
    CHECK(drawn_left(aqr::label("ab").direction(aqr::text_direction::right_to_left)) > 110);
}

template <class T>
struct is_optional : std::false_type {};

template <class T>
struct is_optional<std::optional<T>> : std::true_type {};

template <class T>
void change_field(T& value) {
    if constexpr (is_optional<T>::value) {
        if (value) {
            value.reset();
        } else {
            value.emplace();
        }
    } else if constexpr (std::same_as<T, bool>) {
        value = !value;
    } else if constexpr (std::is_enum_v<T>) {
        value = static_cast<T>(std::to_underlying(value) + 1);
    } else if constexpr (std::is_arithmetic_v<T>) {
        value += 1;
    } else if constexpr (std::same_as<T, std::string>) {
        value += "x";
    } else if constexpr (requires { value.count(); }) {
        value += T{1};
    } else if constexpr (requires { value.start; }) {
        value.start += 1;
    } else if constexpr (std::same_as<T, aqr::motion>) {
        value = std::holds_alternative<aqr::spring>(value) ? aqr::motion{aqr::tween{}} : aqr::motion{aqr::spring{}};
    } else {
        value.corner_radius += 1;
    }
}

template <class Object, class Member, class... Rest>
auto& field_at(Object& object, Member member, Rest... rest) {
    if constexpr (sizeof...(Rest) == 0) {
        return object.*member;
    } else {
        return field_at(object.*member, rest...);
    }
}

template <class Style, class Field>
auto& field_at(Style& style, const Field& field) {
    if constexpr (std::is_member_object_pointer_v<Field>) {
        return style.*field;
    } else {
        return std::apply([&style](auto... path) -> auto& { return field_at(style, path...); }, field.members);
    }
}

template <class Style, class Field>
void expect_field_stage(const Style& resolved, const Field& field, aqr::invalidation stage) {
    Style next = resolved;
    change_field(field_at(next, field));
    CHECK(next != resolved);
    CHECK(aqr::detail::style_invalidation(resolved, next) == stage);
}

template <class Style, class... Layout>
void expect_style_stages(Layout... layout) {
    const Style resolved = resolve_style(Style{}, aqr::default_theme());
    std::apply([&resolved](const auto&... fields) { (expect_field_stage(resolved, fields, aqr::invalidation::paint), ...); }, Style::paint_fields());
    (expect_field_stage(resolved, layout, aqr::invalidation::layout), ...);
}

TEST_CASE("widgets.style_stages") {
    expect_style_stages<aqr::button_style>(&aqr::button_style::padding, &aqr::button_style::icon_spacing, aqr::style_field{&aqr::button_style::text, &aqr::text_style::size}, aqr::style_field{&aqr::button_style::icon, &aqr::icon_style::size});
    expect_style_stages<aqr::checkbox_style>(&aqr::checkbox_style::box_size, &aqr::checkbox_style::spacing);
    expect_style_stages<aqr::radio_style>(&aqr::radio_style::circle_size, &aqr::radio_style::spacing);
    expect_style_stages<aqr::icon_style>(&aqr::icon_style::size);
    expect_style_stages<aqr::menu_style>(&aqr::menu_style::padding, &aqr::menu_style::item_padding, &aqr::menu_style::separator_width, aqr::style_field{&aqr::menu_style::checkbox, &aqr::checkbox_style::box_size}, aqr::style_field{&aqr::menu_style::text, &aqr::text_style::family});
    expect_style_stages<aqr::menu_bar_style>(&aqr::menu_bar_style::padding, &aqr::menu_bar_style::item_padding);
    expect_style_stages<aqr::tabs_style>(&aqr::tabs_style::tab_padding, &aqr::tabs_style::page_spacing, &aqr::tabs_style::close_size);
    expect_style_stages<aqr::group_box_style>(&aqr::group_box_style::border_width, &aqr::group_box_style::title_spacing);
    expect_style_stages<aqr::detail::tooltip_style>(&aqr::detail::tooltip_style::padding);
    expect_style_stages<aqr::scroll_view_style>(&aqr::scroll_view_style::bar_width, &aqr::scroll_view_style::preferred_size);
    expect_style_stages<aqr::picture_style>();
    expect_style_stages<aqr::text_input_style>(&aqr::text_input_style::padding, &aqr::text_input_style::width);
    expect_style_stages<aqr::text_area_style>(&aqr::text_area_style::min_rows, &aqr::text_area_style::tab_size);
    expect_style_stages<aqr::splitter_style>(&aqr::splitter_style::thickness);
    expect_style_stages<aqr::title_bar_style>(&aqr::title_bar_style::button_size, &aqr::title_bar_style::border_width);
    expect_style_stages<aqr::field_style>(&aqr::field_style::padding, &aqr::field_style::width);
    expect_style_stages<aqr::table_style>(&aqr::table_style::cell_padding, &aqr::table_style::column_width, aqr::style_field{&aqr::table_style::header_icon, &aqr::icon_style::size});
    expect_style_stages<aqr::label_style>(&aqr::label_style::min_width, &aqr::label_style::overflow, &aqr::label_style::marquee, &aqr::label_style::marquee_speed, &aqr::label_style::marquee_delay, aqr::style_field{&aqr::label_style::text, &aqr::text_style::weight});
    expect_style_stages<aqr::separator_style>(&aqr::separator_style::width);
    expect_style_stages<aqr::slider_style>(&aqr::slider_style::width, &aqr::slider_style::height);
    expect_style_stages<aqr::color_editor_style>(&aqr::color_editor_style::width, &aqr::color_editor_style::spacing, &aqr::color_editor_style::swatch_size);
    expect_style_stages<aqr::progress_style>(&aqr::progress_style::length, &aqr::progress_style::thickness);
    expect_style_stages<aqr::toggle_switch_style>(&aqr::toggle_switch_style::width, &aqr::toggle_switch_style::spacing, aqr::style_field{&aqr::toggle_switch_style::text, &aqr::text_style::size});
    expect_style_stages<aqr::time_picker_style>(&aqr::time_picker_style::padding, &aqr::time_picker_style::segment_padding);
}

namespace {

struct scaled_window {
    aqr::window shown;
    aqr::glyph_atlas atlas;
    aqr::detail::mouse_dispatcher mouse;

    explicit scaled_window(aqr::element content) : shown(aqr::window(std::move(content)).padding(aqr::insets{})) { paint(); }

    aqr::canvas paint(float scale = 1) {
        aqr::canvas frame(atlas, scale);
        aqr::paint_window(shown, {400, 300}, frame);
        return frame;
    }
};

std::vector<std::array<float, 4>> glyph_rects(const aqr::canvas& frame) {
    std::vector<std::array<float, 4>> rects;

    for (const auto& instance : frame.instances()) {
        if (instance.shape[2] == aqr::detail::kind_glyph) {
            rects.push_back(instance.rect);
        }
    }

    return rects;
}

}

TEST_CASE("widgets.scaled_layout_and_input") {
    int clicks = 0;
    const auto target = aqr::button("").width(40).height(20).on_click([&] { ++clicks; });
    aqr::signal factor = 2.0f;
    const auto zoomed = aqr::scaled(aqr::column(target).alignment(aqr::main_alignment::start).cross_alignment(aqr::cross_alignment::start))
                            .factor([=] { return factor(); });
    const auto root = aqr::column(zoomed).alignment(aqr::main_alignment::start).cross_alignment(aqr::cross_alignment::start);
    CHECK(zoomed.describe() == "scaled(2)[column(0, start, cross start)[button(\"\")]]");
    CHECK(zoomed.measure(1).width == 80);
    CHECK(zoomed.measure(1).height == 40);

    scaled_window app{root};
    const auto box = target.bounds_in(root);
    REQUIRE(box.has_value());
    CHECK(same_rect(*box, {0, 0, 80, 40}));

    click_at(app.mouse, app.shown.content(), {70, 35});
    CHECK(clicks == 1);
    click_at(app.mouse, app.shown.content(), {90, 10});
    CHECK(clicks == 1);

    factor.set(1.5f);
    aqr::flush_updates();
    app.paint();
    CHECK(same_rect(*target.bounds_in(root), {0, 0, 60, 30}));
    CHECK(zoomed.factor() == 1.5f);
}

TEST_CASE("widgets.scaled_text_is_drawn_at_the_scale") {
    const aqr::size natural = aqr::label("Scale").measure(2);

    if (natural.width == 0) {
        SKIP("No font");
    }

    scaled_window enlarged{aqr::column(aqr::scaled(aqr::label("Scale")).factor(2)).alignment(aqr::main_alignment::start).cross_alignment(aqr::cross_alignment::start)};
    scaled_window plain{aqr::column(aqr::label("Scale")).alignment(aqr::main_alignment::start).cross_alignment(aqr::cross_alignment::start)};
    const auto at_factor = glyph_rects(enlarged.paint(1));
    const auto at_scale = glyph_rects(plain.paint(2));
    REQUIRE(!at_factor.empty());
    CHECK(at_factor == at_scale);
}

TEST_CASE("widgets.scaled_rejects_bad_factors") {
    CHECK_ABORTS(aqr::scaled(aqr::label("x")).factor(0.0f));
    CHECK_ABORTS(aqr::scaled(aqr::label("x")).factor(-1.0f));
    CHECK_ABORTS(aqr::scaled(aqr::label("x")).factor(std::numeric_limits<float>::quiet_NaN()));
}

TEST_CASE("widgets.label_bidirectional_ellipsis") {
    if (!aqr::font::find(aqr::default_theme().font_family)) {
        return;
    }

    for (const std::string text : {"\u05d0\u05d1\u05d2\u05d3\u05d4\u05d5\u05d6\u05d7\u05d8\u05d9\u05db\u05dc\u05de\u05e0\u05e1\u05e2\u05e4\u05e6\u05e7\u05e8\u05e9\u05ea", "\u0645\u0631\u062d\u0628\u0627 \u0628\u0627\u0644\u0639\u0627\u0644\u0645 \u0647\u0630\u0627 \u0646\u0635 \u0637\u0648\u064a\u0644", "abc \u05d0\u05d1\u05d2\u05d3\u05d4\u05d5\u05d6 xyz 123"}) {
        CAPTURE(text);
        const auto full = aqr::label(text).measure(1);
        const aqr::rect bounds{0, 0, std::round(full.width / 2), full.height};
        const auto original = label_glyphs(aqr::label(text).overflow(aqr::text_overflow::visible), {0, 0, full.width, full.height});

        for (const auto mode : {aqr::text_overflow::ellipsis, aqr::text_overflow::start_ellipsis, aqr::text_overflow::middle_ellipsis}) {
            CAPTURE(static_cast<int>(mode));
            const auto cut = label_glyphs(aqr::label(text).overflow(mode), bounds);
            REQUIRE(cut.size() > 1);
            CHECK(cut.size() < original.size());
            CHECK(std::ranges::all_of(cut, [&](const auto& glyph) {
                return glyph[0] >= -1 && glyph[0] + glyph[2] <= bounds.width + 1;
            }));
            const auto dots = label_glyphs(aqr::label("\u2026").overflow(aqr::text_overflow::visible), {0, 0, bounds.width, full.height});
            REQUIRE(dots.size() == 1);
            const auto ellipsis = std::ranges::find_if(cut, [&](const auto& glyph) {
                return glyph[2] == dots.front()[2] && glyph[3] == dots.front()[3];
            });
            REQUIRE(ellipsis != cut.end());

            if (text.starts_with("\u05d0\u05d1\u05d2")) {
                if (mode == aqr::text_overflow::ellipsis) {
                    CHECK(ellipsis == cut.begin());
                } else if (mode == aqr::text_overflow::start_ellipsis) {
                    CHECK(ellipsis == std::prev(cut.end()));
                } else {
                    CHECK(ellipsis != cut.begin());
                    CHECK(ellipsis != std::prev(cut.end()));
                }
            }
        }
    }
}

namespace {

struct picture_fixture {
    aqr::window shown;
    aqr::glyph_atlas atlas;

    explicit picture_fixture(aqr::element content) : shown(aqr::window(std::move(content)).padding(aqr::insets{})) {}

    ~picture_fixture() { node_of(shown.root())->unmount(); }

    picture_fixture(const picture_fixture&) = delete;
    picture_fixture& operator=(const picture_fixture&) = delete;

    aqr::image painted() {
        aqr::flush_updates();
        aqr::canvas frame(atlas, 1);
        aqr::paint_window(shown, {200, 200}, frame);
        REQUIRE(frame.images().size() == 1);
        return frame.images().front();
    }
};

struct restore_reduced_motion {
    bool previous = aqr::untracked(aqr::system_preferences().reduced_motion);

    restore_reduced_motion() { aqr::system_preferences().reduced_motion.set(false); }

    ~restore_reduced_motion() {
        aqr::system_preferences().reduced_motion.set(previous);
        aqr::detail::set_reduced_motion(false);
        aqr::flush_updates();
    }

    restore_reduced_motion(const restore_reduced_motion&) = delete;
    restore_reduced_motion& operator=(const restore_reduced_motion&) = delete;
};

aqr::image solid_picture(std::uint8_t red, std::uint8_t green) {
    return aqr::image::from_rgba(2, 2, std::vector<std::uint8_t>{red, green, 0, 255, red, green, 0, 255, red, green, 0, 255, red, green, 0, 255});
}

}

TEST_CASE("widgets.picture_plays_animation") {
    using namespace std::chrono_literals;
    const restore_reduced_motion motion;
    const auto red = solid_picture(255, 0);
    const auto green = solid_picture(0, 255);
    const auto clip = aqr::animated_image::from_frames({{red, 1s}, {green, 2s}}, 2);
    const aqr::signal playing = true;
    const auto shown = aqr::picture(clip).playing(playing);
    CHECK(shown.describe() == "picture(animated 2x2, 2 frames)");
    picture_fixture app{shown};
    const auto start = aqr::detail::timer_now();
    const auto at = [&](std::chrono::milliseconds elapsed) {
        aqr::detail::run_timers(start + elapsed);
        return app.painted().state();
    };

    CHECK(app.painted().state() == red.state());
    CHECK(at(500ms) == red.state());
    CHECK(at(1500ms) == green.state());
    CHECK(at(3500ms) == red.state());
    CHECK(at(4500ms) == green.state());
    CHECK(at(6500ms) == green.state());
    CHECK(at(20s) == green.state());

    playing.set(false);
    CHECK(app.painted().state() == green.state());
    playing.set(true);
    CHECK(app.painted().state() == red.state());

    CHECK(at(30s) == green.state());

    aqr::system_preferences().reduced_motion.set(true);
    CHECK(app.painted().state() == red.state());
    CHECK(at(60s) == red.state());
    aqr::system_preferences().reduced_motion.set(false);
    CHECK(app.painted().state() == green.state());
}

TEST_CASE("widgets.picture_animation_waits_while_unpainted") {
    using namespace std::chrono_literals;
    const restore_reduced_motion motion;
    const auto red = solid_picture(255, 0);
    const auto green = solid_picture(0, 255);
    picture_fixture app{aqr::picture(aqr::animated_image::from_frames({{red, 1s}, {green, 1s}}))};
    const auto start = aqr::detail::timer_now();
    CHECK(app.painted().state() == red.state());
    aqr::detail::run_timers(start + 1500ms);
    aqr::detail::run_timers(start + 2500ms);
    CHECK(app.painted().state() == green.state());
}

TEST_CASE("widgets.picture_stretches_svg_while_resizing") {
    using namespace std::chrono_literals;
    const auto document = aqr::svg_document::parse(R"(<svg xmlns="http://www.w3.org/2000/svg" width="10" height="10"><rect width="10" height="10" fill="#ff0000"/></svg>)");

    if (!document) {
        SKIP("Built without SVG support");
    }

    const restore_reduced_motion motion;
    const aqr::signal dimensions = aqr::size{40, 40};
    picture_fixture app{aqr::stack(aqr::picture(*document).size(dimensions)).alignment(aqr::cross_alignment::start)};
    const auto width = [&] { return app.painted().width(); };
    auto now = std::chrono::steady_clock::now();
    const auto tick = [&] { aqr::advance_animations(now += 16ms); };

    CHECK(width() == 40);
    dimensions.set({44, 44});
    CHECK(width() == 40);
    CHECK(aqr::animations_running());
    tick();
    dimensions.set({48, 48});
    CHECK(width() == 40);
    tick();
    tick();
    CHECK(!aqr::animations_running());
    CHECK(width() == 48);

    dimensions.set({100, 100});
    CHECK(width() == 100);
    dimensions.set({40, 40});
    CHECK(width() == 40);

    aqr::detail::set_reduced_motion(true);
    dimensions.set({44, 44});
    CHECK(width() == 44);
    CHECK(!aqr::animations_running());
}
