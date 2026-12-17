export module aqr.widgets:layout_item;

import std;
import aqr.core;
import aqr.layout;
import :source;
import :widget;
import :content_node;

namespace aqr {

export class layout_child;

namespace detail {

struct layout_item_node : content_node {
    explicit layout_item_node(element value) { content = std::move(value); }

    node_property<float, invalidation::layout> stretch{0};

    void inspect(diagnostics& into) const override { into.kind("layout_item").add("stretch", *stretch).child(content); }

    void mount(const mount_context& context) override {
        node::mount(context);
        mount_content();
    }

    void collect_layout_items(layout_collector& items) override { node::collect_layout_items(items); }

    std::optional<float> layout_stretch() const override { return *stretch; }
    bool stack_only() const override { return element_access::stack_only(content); }
    std::optional<float> baseline(aqr::size outer) override { return element_access::baseline(content, outer); }

    axis_constraints in_slot(axis direction, axis_constraints measured, float slot) override {
        return node::in_slot(direction, element_access::in_slot(content, direction, measured, slot), slot);
    }
};

enum class placement_kind {
    ordinary,
    linear,
    grid,
    stack,
};

template <placement_kind Kind>
class placement_item {
public:
    std::string describe() const { return value_.describe(); }
    std::optional<rect> bounds_in(const element& ancestor) const { return value_.bounds_in(ancestor); }

protected:
    explicit placement_item(element value) : value_(std::move(value)) {}

    template <class Node>
    explicit placement_item(std::shared_ptr<Node> value) : value_(std::move(value)) {}

    template <class Node>
    Node& node_as() const { return static_cast<Node&>(*element_access::node_of(value_)); }

    element value_;
    friend class aqr::layout_child;
};

template <placement_kind Kind>
class sized_placement : public placement_item<Kind> {
protected:
    using placement_item<Kind>::placement_item;

public:
    template <class Self>
    Self size(this const Self& self, value_source<aqr::size> auto source) {
        self.template node_as<node>().bind_size(node::size_setting::fixed, as_value_factory<aqr::size>(std::move(source)));
        return self;
    }

    template <class Self>
    Self width(this const Self& self, value_source<float> auto source) {
        self.template node_as<node>().bind_size(axis::horizontal, node::size_setting::fixed, as_value_factory<float>(std::move(source)));
        return self;
    }

    template <class Self>
    Self height(this const Self& self, value_source<float> auto source) {
        self.template node_as<node>().bind_size(axis::vertical, node::size_setting::fixed, as_value_factory<float>(std::move(source)));
        return self;
    }

    template <class Self>
    Self width(this const Self& self, value_source<percent> auto source) {
        self.template node_as<node>().bind_relative_size(axis::horizontal, as_value_factory<percent>(std::move(source)));
        return self;
    }

    template <class Self>
    Self height(this const Self& self, value_source<percent> auto source) {
        self.template node_as<node>().bind_relative_size(axis::vertical, as_value_factory<percent>(std::move(source)));
        return self;
    }
};

struct layout_child_access;
}

/** Configures a child of a row, column, or flow. Stretch applies along the parent's main axis. */
export class layout_item : public detail::sized_placement<detail::placement_kind::linear> {
public:
    /** Wraps a child for placement in a row, column, or flow. */
    explicit layout_item(element content) : sized_placement(std::make_shared<detail::layout_item_node>(std::move(content))) {}

    /** Sets how the child shares space on the main axis. */
    layout_item stretch(value_source<float> auto source) const {
        auto& state = node_as<detail::layout_item_node>();
        state.stretch.bind(state, [factory = as_value_factory<float>(std::move(source))] {
            const float value = factory();
            detail::require(std::isfinite(value) && value >= 0, "A stretch factor must be finite and nonnegative.");
            return value;
        });
        return *this;
    }

    /** Overrides the child's alignment across the main axis. */
    layout_item alignment(value_source<cross_alignment> auto source) const {
        node_as<detail::node>().bind_self_alignment(as_value_factory<cross_alignment>(std::move(source)));
        return *this;
    }

    /** Sets the child's order relative to its siblings. */
    layout_item order(value_source<int> auto source) const {
        node_as<detail::node>().bind_layout_order(as_value_factory<int>(std::move(source)));
        return *this;
    }
};

/** A child element together with optional placement settings for its layout parent. */
export class layout_child {
public:
    /** Creates an empty child value. */
    layout_child() = default;
    /** Uses an ordinary element without placement settings. */
    layout_child(std::convertible_to<element> auto value) : value_(std::move(value)) {}

    /** Preserves the placement settings supplied by a layout wrapper. */
    template <detail::placement_kind Kind>
    layout_child(const detail::placement_item<Kind>& value) : value_(value.value_), kind_(Kind) {}

    /** Returns a text outline of the child. */
    std::string describe() const { return value_.describe(); }
    /** Returns the child's bounds in the ancestor's coordinates, if available. */
    std::optional<rect> bounds_in(const element& ancestor) const { return value_.bounds_in(ancestor); }

    /** Returns no element for a placement item, which requires a compatible layout parent. */
    std::optional<element> as_element() const {
        return kind_ == detail::placement_kind::ordinary ? std::optional(value_) : std::nullopt;
    }

private:
    friend struct detail::layout_child_access;
    element value_;
    detail::placement_kind kind_ = detail::placement_kind::ordinary;
};

namespace detail {

struct layout_child_access {
    static element value(const layout_child& child, placement_kind allowed) {
        require(child.kind_ == placement_kind::ordinary || child.kind_ == allowed, "A placement item requires a compatible layout parent.");
        return child.value_;
    }
};

template <class T, placement_kind Kind>
concept layout_part = std::convertible_to<T, element> || std::same_as<std::remove_cvref_t<T>, layout_child> ||
                      std::derived_from<std::remove_cvref_t<T>, placement_item<Kind>>;

template <class T, placement_kind Kind>
concept placement_children = layout_part<T, Kind> ||
                             (std::ranges::input_range<T> && layout_part<std::ranges::range_reference_t<T>, Kind>);

template <class T>
concept layout_children = placement_children<T, placement_kind::linear>;

template <class T>
concept grid_children = placement_children<T, placement_kind::grid>;

template <class T>
concept stack_children = placement_children<T, placement_kind::stack>;

export template <placement_kind Kind, class... Parts>
    requires(placement_children<Parts, Kind> && ...)
std::vector<element> flatten_placement_children(Parts... parts) {
    std::vector<element> children;
    [[maybe_unused]] const auto append = [&](auto& part) {
        if constexpr (layout_part<decltype(part), Kind>) {
            children.push_back(layout_child_access::value(layout_child(std::move(part)), Kind));
        } else {
            for (auto&& child : part) {
                children.push_back(layout_child_access::value(layout_child(std::forward<decltype(child)>(child)), Kind));
            }
        }
    };
    (append(parts), ...);
    return children;
}

std::vector<element> flatten_layout_children(layout_children auto... parts) {
    return flatten_placement_children<placement_kind::linear>(std::move(parts)...);
}

axis_constraints stretch_along(const element& item, axis_constraints constraints) {
    if (const auto node = element_access::node_of(item)) {
        if (const auto stretch = node->layout_stretch()) {
            constraints.stretch = *stretch;
        }
    }

    return constraints;
}
}

}
