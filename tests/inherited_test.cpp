#include <catch2/catch_test_macros.hpp>

#include "harness/harness.hpp"

import std;
import aqr.widgets;
import aqr.controls;

struct inherited_probe_node : aqr::detail::node {
    void inspect(aqr::diagnostics& into) const override { into.kind("inherited_probe"); }
    aqr::size natural_size(float) override { return {10, 10}; }
    void paint(aqr::canvas&) const override {}
};

TEST_CASE("inherited.with_replaces_only_the_same_type") {
    const aqr::signal<int> first(1);
    const aqr::signal<int> second(2);
    const aqr::signal<std::string> name("name");
    const auto base = aqr::detail::inherited_values{}.with(first).with(name);
    const auto replaced = base.with(second);

    REQUIRE(base.find<int>());
    CHECK(base.find<int>()->same_source(first));
    REQUIRE(replaced.find<int>());
    CHECK(replaced.find<int>()->same_source(second));
    REQUIRE(replaced.find<std::string>());
    CHECK(replaced.find<std::string>()->same_source(name));
    CHECK_FALSE(replaced.find<float>());
}

TEST_CASE("inherited.equality_compares_sources_by_type") {
    const aqr::signal<int> number(1);
    const aqr::signal<std::string> name("name");
    const auto forward = aqr::detail::inherited_values{}.with(number).with(name);
    const auto backward = aqr::detail::inherited_values{}.with(name).with(number);

    CHECK(forward == backward);
    CHECK(forward != forward.with(aqr::signal<int>(1)));
    CHECK(forward != aqr::detail::inherited_values{}.with(number));
    CHECK(aqr::detail::inherited_values{} == aqr::detail::inherited_values{});
}

TEST_CASE("inherited.themed_keeps_other_values") {
    const aqr::signal<int> number(7);
    const aqr::signal<aqr::theme> outer(aqr::light_theme());
    const aqr::signal<aqr::theme> inner(aqr::dark_theme());
    const auto probe = std::make_shared<inherited_probe_node>();
    const aqr::element content = aqr::themed(inner, aqr::element(probe));

    aqr::detail::element_access::mount(content, aqr::detail::inherited_values{}.with(outer).with(number));

    REQUIRE(probe->inherited());
    REQUIRE(probe->inherited()->find<int>());
    CHECK(probe->inherited()->find<int>()->same_source(number));
    REQUIRE(probe->theme_source());
    CHECK(probe->theme_source()->same_source(inner));
    aqr::detail::element_access::unmount(content);
}

TEST_CASE("inherited.popup_content_inherits_from_its_owner") {
    const aqr::signal<int> number(7);
    const aqr::signal<aqr::theme> theme(aqr::dark_theme());
    const auto owner = std::make_shared<inherited_probe_node>();
    const aqr::element owner_element(owner);
    aqr::detail::element_access::mount(owner_element, aqr::detail::inherited_values{}.with(theme).with(number));

    const auto inherited = aqr::detail::inherited_from(*owner);

    REQUIRE(inherited.find<int>());
    CHECK(inherited.find<int>()->same_source(number));
    REQUIRE(inherited.find<aqr::theme>());
    CHECK(inherited.find<aqr::theme>()->same_source(theme));
    aqr::detail::element_access::unmount(owner_element);
    CHECK(aqr::detail::inherited_from(*owner).find<aqr::theme>());
}

TEST_CASE("inherited.root_mount_needs_a_theme") {
    const aqr::element content(std::make_shared<inherited_probe_node>());

    CHECK_ABORTS(aqr::detail::element_access::mount(content, aqr::detail::inherited_values{}));
}

struct inherited_probe_theme {
    float size = 3;
};

struct inherited_probe_style {
    using theme_type = inherited_probe_theme;

    std::optional<float> size;

    bool operator==(const inherited_probe_style&) const = default;
};

inherited_probe_style resolve_style(inherited_probe_style style, const inherited_probe_theme& source) {
    return {.size = style.size.value_or(source.size)};
}

struct inherited_styled_node : aqr::detail::styled_node<inherited_probe_style> {
    inherited_styled_node() : styled_node([] { return inherited_probe_style{}; }) {}

    void inspect(aqr::diagnostics& into) const override { into.kind("inherited_styled"); }
    aqr::size natural_size(float) override { return {10, 10}; }
    void paint(aqr::canvas&) const override {}
};

struct inherited_widget_node : aqr::widget_node {
    void inspect(aqr::diagnostics& into) const override { into.kind("inherited_widget"); }

    using widget_node::inherited;

protected:
    aqr::size natural_size(float) override { return {10, 10}; }
    void paint(aqr::canvas&) const override {}
};

TEST_CASE("inherited.style_function_reads_the_provided_value") {
    const aqr::signal<int> number(5);
    std::vector<int> seen;
    const aqr::element content = aqr::provide(number, aqr::label("text").style([&] {
        seen.push_back(aqr::inherited<int>());
        return aqr::label_style{};
    }));

    aqr::detail::element_access::mount(content, aqr::signal<aqr::theme>(aqr::default_theme()));
    aqr::flush_updates();
    number.set(9);
    aqr::flush_updates();

    CHECK(seen == std::vector{5, 9});
    aqr::detail::element_access::unmount(content);
}

TEST_CASE("inherited.reads_outside_a_provider_give_the_default") {
    std::optional<int> seen;
    const aqr::element content = aqr::label("text").style([&] {
        seen = aqr::inherited<int>();
        return aqr::label_style{};
    });

    aqr::detail::element_access::mount(content, aqr::signal<aqr::theme>(aqr::default_theme()));
    aqr::flush_updates();

    CHECK(seen == 0);
    CHECK(aqr::inherited<int>() == 0);
    aqr::detail::element_access::unmount(content);
}

TEST_CASE("inherited.style_resolves_against_its_theme_type") {
    const aqr::signal<inherited_probe_theme> theme(inherited_probe_theme{.size = 12});
    const auto provided = std::make_shared<inherited_styled_node>();
    const auto unprovided = std::make_shared<inherited_styled_node>();
    const aqr::element content = aqr::column(aqr::provide(theme, aqr::element(provided)), aqr::element(unprovided));

    aqr::detail::element_access::mount(content, aqr::signal<aqr::theme>(aqr::default_theme()));
    aqr::flush_updates();

    CHECK(provided->style.size == 12);
    CHECK(unprovided->style.size == 3);
    theme.set({.size = 20});
    aqr::flush_updates();
    CHECK(provided->style.size == 20);
    aqr::detail::element_access::unmount(content);
}

TEST_CASE("inherited.widget_node_reads_the_provided_value") {
    const aqr::signal<int> number(4);
    const auto probe = std::make_shared<inherited_widget_node>();
    const aqr::element content = aqr::provide(number, aqr::widget(probe));

    CHECK(probe->inherited<int>() == 0);
    aqr::detail::element_access::mount(content, aqr::signal<aqr::theme>(aqr::default_theme()));
    CHECK(probe->inherited<int>() == 4);
    number.set(6);
    CHECK(probe->inherited<int>() == 6);
    aqr::detail::element_access::unmount(content);
}

struct inherited_form_layout {
    float label_width = 120;
};

TEST_CASE("inherited.provided_value_sets_label_width") {
    const aqr::signal<inherited_form_layout> wide(inherited_form_layout{.label_width = 200});
    const aqr::element content = aqr::provide(wide, aqr::label("Name").style([] {
        return aqr::label_style{.min_width = aqr::inherited<inherited_form_layout>().label_width};
    }));

    aqr::detail::element_access::mount(content, aqr::signal<aqr::theme>(aqr::default_theme()));
    aqr::flush_updates();

    CHECK(content.measure(1).width >= 200);
    aqr::detail::element_access::unmount(content);
}

TEST_CASE("inherited.destroyed_provider_keeps_moved_content_mounted") {
    const auto probe = std::make_shared<inherited_probe_node>();
    const aqr::element content(probe);
    const aqr::signal<aqr::theme> theme(aqr::default_theme());
    auto first = std::make_optional<aqr::element>(aqr::provide(aqr::signal(1), content));
    aqr::detail::element_access::mount(*first, theme);
    const aqr::element second = aqr::provide(aqr::signal(2), content);
    aqr::detail::element_access::mount(second, theme);

    first.reset();

    REQUIRE(probe->inherited());
    REQUIRE(probe->inherited()->find<int>());
    CHECK((*probe->inherited()->find<int>())() == 2);
    aqr::detail::element_access::unmount(second);
}
