#include <catch2/catch_test_macros.hpp>

import std;
import aqr;

static_assert(std::same_as<decltype(std::declval<const aqr::canvas&>().instances()), std::span<const aqr::draw_instance>>);
static_assert(std::same_as<decltype(std::declval<const aqr::canvas&>().batches()), std::span<const aqr::draw_batch>>);
static_assert(std::same_as<decltype(std::declval<const aqr::canvas&>().layer_table()), std::vector<aqr::layer_parameters>>);
static_assert(std::same_as<decltype(std::declval<const aqr::external_image&>().update(std::declval<aqr::shm_frame>())), void>);
static_assert(std::equality_comparable<aqr::pixel_rect>);
static_assert(std::same_as<decltype(std::declval<const aqr::external_image&>().update(std::declval<aqr::dmabuf_frame>())), void>);
static_assert(std::same_as<decltype(std::declval<const aqr::graphics_device&>().dmabuf_formats()), std::vector<aqr::dmabuf_format>>);
static_assert(std::same_as<decltype(aqr::dmabuf_plane::fd), int>);
static_assert(std::same_as<decltype(std::declval<const aqr::graphics_device&>().drm_nodes()), std::optional<aqr::drm_nodes>>);
static_assert(std::same_as<decltype(aqr::shm_frame::format), aqr::pixel_format>);
static_assert(std::convertible_to<float, aqr::border_width>);
static_assert(aqr::border_width::hairline().is_hairline());
static_assert(aqr::border_width(2).logical() == 2);
static_assert(std::constructible_from<aqr::decorated, aqr::element>);
static_assert(std::same_as<decltype(aqr::decoration_style::border_width), aqr::border_width>);
static_assert(std::same_as<decltype(std::declval<const aqr::canvas&>().rounded_clip_table(std::span<const aqr::layer_parameters>{})), std::vector<aqr::rounded_clip_parameters>>);
static_assert(std::same_as<aqr::image_content, std::variant<aqr::image, aqr::svg_document>>);
static_assert(std::same_as<decltype(aqr::text_span::image), std::optional<aqr::inline_image>>);
static_assert(std::default_initializable<aqr::native_view>);
static_assert(std::constructible_from<aqr::web_view, std::shared_ptr<aqr::web_engine>>);
static_assert(!std::default_initializable<aqr::web_view>);
static_assert(std::same_as<decltype(aqr::a11y::node::embedded), std::optional<aqr::a11y::embedded_tree>>);
static_assert(std::same_as<decltype(aqr::web_menu_request::done), aqr::move_only_function<void(std::optional<std::size_t>)>>);
static_assert(std::same_as<decltype(std::declval<aqr::web_view>().on_permission([](aqr::web_permission_request) {})), aqr::web_view>);
static_assert(std::same_as<decltype(std::declval<aqr::web_view>().controller(aqr::web_view_controller{})), aqr::web_view>);
static_assert(std::same_as<decltype(aqr::add_event_source(std::declval<aqr::event_source&>())), aqr::event_source_registration>);
static_assert(std::constructible_from<aqr::password_input, std::string>);
static_assert(std::constructible_from<aqr::password_input, aqr::signal<std::string>>);
static_assert(std::constructible_from<aqr::password_input, aqr::binding<std::string>>);
static_assert(std::same_as<decltype(std::declval<aqr::password_input>().reveal()), aqr::password_input>);
static_assert(!std::constructible_from<aqr::native_view, aqr::size>);
static_assert(!std::constructible_from<aqr::native_view, aqr::signal<aqr::size>>);
static_assert(std::constructible_from<aqr::row, aqr::layout_item>);
static_assert(std::constructible_from<aqr::column, aqr::layout_item>);
static_assert(std::constructible_from<aqr::flow, aqr::layout_item>);
static_assert(!std::convertible_to<aqr::layout_item, aqr::element>);
static_assert(!std::constructible_from<aqr::stack, aqr::layout_item>);
static_assert(!std::constructible_from<aqr::grid, aqr::layout_item>);
static_assert(!std::constructible_from<aqr::window, aqr::layout_item>);
static_assert(std::constructible_from<aqr::row, std::vector<aqr::layout_child>>);
static_assert(std::constructible_from<aqr::column, std::vector<aqr::layout_child>>);
static_assert(std::constructible_from<aqr::flow, std::vector<aqr::layout_child>>);
static_assert(!std::convertible_to<aqr::layout_child, aqr::element>);
static_assert(std::constructible_from<aqr::stack, aqr::layout_child>);
static_assert(std::constructible_from<aqr::grid, std::vector<aqr::layout_child>>);
static_assert(!std::constructible_from<aqr::window, aqr::layout_child>);

template <class T>
concept horizontal_stretch_method = requires(T widget) {
    widget.horizontal_stretch(1);
};

template <class T>
concept vertical_stretch_method = requires(T widget) {
    widget.vertical_stretch(1);
};

static_assert(!horizontal_stretch_method<aqr::widget>);
static_assert(!vertical_stretch_method<aqr::widget>);

template <class T>
concept lifetime_methods = requires(T&& target, std::function<void()> fn, std::function<void(std::stop_token)> work, std::chrono::steady_clock::duration interval) {
    { std::forward<T>(target).with_effect(fn) } -> std::same_as<std::remove_cvref_t<T>>;
    { std::forward<T>(target).with_timer(interval, fn) } -> std::same_as<std::remove_cvref_t<T>>;
    { std::forward<T>(target).with_task(work) } -> std::same_as<std::remove_cvref_t<T>>;
};

template <class T>
concept lifetime_methods_for_all_value_categories = lifetime_methods<T> && lifetime_methods<T&> && lifetime_methods<const T&>;

static_assert(lifetime_methods_for_all_value_categories<aqr::element>);
static_assert(lifetime_methods_for_all_value_categories<aqr::label>);
static_assert(lifetime_methods_for_all_value_categories<aqr::when>);
static_assert(std::same_as<decltype(std::declval<const aqr::label&>().with_effect(std::declval<std::function<void()>>()).with_timer(std::chrono::seconds(1), std::declval<std::function<void()>>()).with_task(std::declval<std::function<void(std::stop_token)>>()).width(240)), aqr::label>);

TEST_CASE("modules.public_api") {
    aqr::signal value = 2;
    aqr::computed doubled([value] { return value() * 2; });
    aqr::read_only_signal read(value);
    int observed = 0;
    aqr::effect watch([&] { observed = doubled(); });

    value.set(3);
    aqr::flush_updates();
    CHECK(read() == 3);
    CHECK(observed == 6);

    const aqr::button action([value] { return std::to_string(value()); });
    const aqr::column content(action, aqr::label("Public API"));
    CHECK(content.describe().starts_with("column"));
    CHECK(aqr::text_position{4, false} == aqr::text_position{4, false});
    CHECK_FALSE(aqr::text_position{4, false} == aqr::text_position{4, true});
}

TEST_CASE("modules.public_layout_children") {
    const auto paint = [](aqr::canvas&, aqr::rect, const aqr::theme&) {};
    const auto fixed = aqr::draw(aqr::size{10, 10}, paint);
    const auto expanding = aqr::draw(aqr::size{10, 10}, paint);
    const aqr::layout_child fixed_child = fixed;
    const aqr::layout_child expanding_child = aqr::layout_item(expanding).stretch(1);
    const std::vector<aqr::layout_child> children{fixed_child, expanding_child};
    const auto root = aqr::row(children).spacing(5);
    root.measure(1);
    root.arrange({0, 0, 100, 20});

    REQUIRE(fixed_child.as_element().has_value());
    CHECK(fixed_child.as_element()->describe() == fixed.describe());
    CHECK_FALSE(expanding_child.as_element().has_value());
    CHECK(expanding_child.describe() == "layout_item(1)[draw(10x10)]");
    const auto bounds = expanding_child.bounds_in(root);
    REQUIRE(bounds.has_value());
    CHECK(bounds->x == 15);
    CHECK(bounds->width == 85);
    CHECK(bounds->height == 20);

    const auto make_row = [](std::initializer_list<aqr::layout_child> items) { return aqr::row(items); };
    const auto mixed = make_row({fixed_child, expanding_child});
    CHECK(mixed.describe().contains(expanding_child.describe()));
    const aqr::layout_child empty;
    CHECK(empty.as_element().has_value());
    CHECK_FALSE(empty.bounds_in(root).has_value());
}

static_assert(!std::convertible_to<aqr::cell, aqr::element>);
static_assert(!std::convertible_to<aqr::at, aqr::element>);
static_assert(!std::constructible_from<aqr::column, aqr::cell>);
static_assert(!std::constructible_from<aqr::row, aqr::at>);
static_assert(!std::constructible_from<aqr::stack, aqr::cell>);
static_assert(!std::constructible_from<aqr::window, aqr::at>);

template <class T>
concept percent_width_method = requires(T item) { item.width(aqr::percent(50)); };

template <class T>
concept self_alignment_method = requires(T item) { item.self_alignment(aqr::cross_alignment::center); };

template <class T>
concept layout_order_method = requires(T item) { item.layout_order(1); };

static_assert(!percent_width_method<aqr::widget>);
static_assert(percent_width_method<aqr::layout_item>);
static_assert(percent_width_method<aqr::cell>);
static_assert(percent_width_method<aqr::at>);
static_assert(!self_alignment_method<aqr::widget>);
static_assert(!layout_order_method<aqr::widget>);

template <class T>
concept paired_size_methods = requires(T value, aqr::signal<aqr::size> source) {
    { value.size(source) } -> std::same_as<T>;
    { value.min_size(source) } -> std::same_as<T>;
    { value.preferred_size(source) } -> std::same_as<T>;
    { value.max_size(source) } -> std::same_as<T>;
};

static_assert(paired_size_methods<aqr::native_view>);
static_assert(paired_size_methods<aqr::label>);
static_assert(paired_size_methods<aqr::row>);
static_assert(paired_size_methods<aqr::picture>);
static_assert(paired_size_methods<aqr::scroll_view>);
static_assert(paired_size_methods<aqr::list<int, int>>);
static_assert(paired_size_methods<aqr::table<int, int>>);
static_assert(std::same_as<decltype(std::declval<aqr::layout_item>().size(aqr::size{})), aqr::layout_item>);
static_assert(std::same_as<decltype(std::declval<aqr::cell>().size(aqr::size{})), aqr::cell>);
static_assert(std::same_as<decltype(std::declval<aqr::at>().size(aqr::size{})), aqr::at>);
static_assert(std::same_as<decltype(aqr::set_log_filter(std::string_view{})), std::expected<void, std::string>>);
static_assert(std::same_as<decltype(aqr::log_enabled(aqr::log_category{}, aqr::log_level::debug)), bool>);
static_assert(std::invocable<decltype(aqr::set_log_sink), aqr::log_sink>);
static_assert(requires(int value) { aqr::log_warning(aqr::log_category{"public"}, "value {}", value); });
