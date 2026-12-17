export module aqr.widgets:stack;

import std;
import aqr.core;
import aqr.gfx;
import aqr.layout;
import :source;
import :widget;
import :container;
import :layout_item;

namespace aqr {

/** A stack position or size supplied as a percentage, value, or function of placement context. */
export template <class Source>
concept placement_source = std::same_as<std::decay_t<Source>, percent> ||
                           contextual_value_source<std::decay_t<Source>, float, const placement&>;

namespace detail {

using placement_function = std::function<float(const placement&)>;

template <class Source>
placement_function as_placement_function(axis direction, Source source) {
    if constexpr (std::same_as<Source, percent>) {
        return [direction, fraction = source.value / 100](const placement& at) {
            return (direction == axis::horizontal ? at.parent.width : at.parent.height) * fraction;
        };
    } else {
        return as_contextual_value_factory<float, const placement&>(std::move(source));
    }
}

struct stack_node : parent_node {
    using parent_node::parent_node;

    node_property<cross_alignment, invalidation::layout> alignment{cross_alignment::center};

    cross_alignment alignment_of(const element& item) const {
        const auto value = element_access::self_alignment(item).value_or(*alignment);
        require(value != cross_alignment::baseline, "A stack does not support baseline alignment.");
        return value;
    }

    void inspect(diagnostics& into) const override {
        into.kind("stack");
        add_alignment(into, "alignment", *alignment, cross_alignment::center);
        into.children(children);
    }

    axis_constraints measure_width(float scale) override {
        std::vector<axis_constraints> widths;

        for (const element& item : layout_items(true)) {
            if (!element_access::positioned(item, axis::horizontal)) {
                widths.push_back(item.measure_width(scale));
            }
        }

        return combine_across(widths);
    }

    axis_constraints measure_height(float width, float scale) override {
        std::vector<axis_constraints> heights;

        for (const element& item : layout_items(true)) {
            if (element_access::positioned(item, axis::vertical)) {
                continue;
            }

            const span across = place_in(item.measure_width(scale), std::nullopt, std::nullopt, alignment_of(item), width);
            heights.push_back(item.measure_height(across.length, scale));
        }

        return combine_across(heights);
    }

    void arrange(rect bounds) override {
        node::arrange(bounds);
        const rect area = content_bounds();
        const float scale = layout_scale();

        for (const element& item : layout_items(true)) {
            const auto position = element_access::position_in_stack(item, {area.width, area.height});
            const span across = place_in(item.measure_width(scale), position.x, position.width, alignment_of(item), area.width);
            const span down = place_in(item.measure_height(across.length, scale), position.y, position.height, alignment_of(item), area.height);
            element_access::arrange(item, directed({area.x + across.start, area.y + down.start, across.length, down.length}, area, layout_direction()));
        }
    }
};

struct at_node : node {
    explicit at_node(element content) : content(std::move(content)) {}

    element content;
    placement_function x;
    placement_function y;
    placement_function width;
    placement_function height;
    std::function<aqr::size(const placement&)> dimensions;
    bool size_width = false;
    bool size_height = false;
    std::optional<effect> binding;
    bool resolving = false;

    void set(placement_function& target, placement_function source) {
        if (&target == &width) {
            size_width = false;
        } else if (&target == &height) {
            size_height = false;
        }

        if (!size_width && !size_height) {
            dimensions = {};
        }

        target = std::move(source);
        invalidate_layout();
    }

    void set_size(std::function<aqr::size(const placement&)> source) {
        dimensions = std::move(source);
        size_width = size_height = true;
        width = {};
        height = {};
        invalidate_layout();
    }

    bool stack_only() const override { return true; }

    bool positioned(axis direction) const override { return static_cast<bool>(direction == axis::horizontal ? x : y); }

    stack_position position_in_stack(aqr::size parent) noexcept override {
        stack_position result;
        resolving = true;
        binding.emplace([this, parent, &result] {
            if (!resolving) {
                invalidate_arrange();
                return;
            }

            result = resolve(parent);
        });
        resolving = false;
        return result;
    }

    stack_position resolve(aqr::size parent) const {
        const auto position = [](float value) {
            require(std::isfinite(value), "A position in a stack must be finite.");
            return value;
        };
        const auto length = [](float value) {
            require(std::isfinite(value) && value >= 0, "A size in a stack must be finite and nonnegative.");
            return value;
        };
        placement at{.parent = parent};
        stack_position result;

        if (x) {
            at.x = *(result.x = position(x(at)));
        }

        if (y) {
            at.y = *(result.y = position(y(at)));
        }

        const aqr::size size = dimensions ? dimensions(at) : aqr::size{};

        if (size_width) {
            result.width = length(size.width);
        } else if (width) {
            result.width = length(width(at));
        }

        if (size_height) {
            result.height = length(size.height);
        } else if (height) {
            result.height = length(height(at));
        }

        return result;
    }

    void inspect(diagnostics& into) const override {
        into.kind("at")
            .flag("x", static_cast<bool>(x))
            .flag("y", static_cast<bool>(y))
            .flag("width", static_cast<bool>(width) || size_width)
            .flag("height", static_cast<bool>(height) || size_height)
            .child(content);
    }

    void for_each_child(const std::function<void(const element&)>& visit) const override { visit(content); }

    void mount(const mount_context& context) override {
        node::mount(context);
        element_access::mount(content, child_context());
    }

    void prepare() override { element_access::prepare(content); }

    void unmount() override {
        binding.reset();
        element_access::unmount(content);
        node::unmount();
    }

    bool participates_in_layout() const override { return element_access::participates_in_layout(content); }

    axis_constraints measure_width(float scale) override { return content.measure_width(scale); }

    axis_constraints measure_height(float available, float scale) override { return content.measure_height(available, scale); }

    void arrange(rect bounds) override {
        node::arrange(bounds);
        element_access::arrange(content, bounds);
    }

    void paint(canvas& target) const override { content.paint(target); }

    std::shared_ptr<node> hit_test(point position) override { return content.hit_test(position); }

    bool hit_path(point position, std::vector<std::shared_ptr<node>>& path) override {
        path.push_back(shared_from_this());

        if (content.hit_path(position, path)) {
            return true;
        }

        path.pop_back();
        return false;
    }
};

}

/** Overlays children in the same area and supports explicit positioning with `aqr::at`. */
export class stack : public widget {
public:
    /** Creates a stack from individual children and explicit placements. */
    explicit stack(detail::stack_children auto... children)
        : stack(detail::flatten_placement_children<detail::placement_kind::stack>(std::move(children)...)) {}

    /** Creates a stack from a list of layout children. */
    explicit stack(std::initializer_list<layout_child> children)
        : stack(detail::flatten_placement_children<detail::placement_kind::stack>(children)) {}

    /** Creates a stack from a runtime vector of elements. */
    explicit stack(std::vector<element> children)
        : widget(std::make_shared<detail::stack_node>(std::move(children))) {}

    /** Sets the default alignment for children without explicit positions. */
    stack alignment(value_source<cross_alignment> auto source) const {
        auto& state = node_as<detail::stack_node>();
        state.alignment.bind(state, as_value_factory<cross_alignment>(std::move(source)));
        return *this;
    }

    /** Replaces the children from a list with optional placement settings. */
    stack children(std::initializer_list<layout_child> values) const {
        return children(detail::flatten_placement_children<detail::placement_kind::stack>(values));
    }

    /** Replaces the children from a runtime vector of elements. */
    stack children(std::vector<element> values) const {
        node_as<detail::stack_node>().set_children(std::move(values));
        return *this;
    }
    /** Replaces the children with individual element or placement arguments. */
    stack children(detail::stack_children auto... parts) const { return children(detail::flatten_placement_children<detail::placement_kind::stack>(std::move(parts)...)); }
};

/** Supplies one child's explicit position and size in a stack. */
export class at : public detail::placement_item<detail::placement_kind::stack> {
public:
    /** Wraps a child to configure its position in a stack. */
    explicit at(element content) : placement_item(std::make_shared<detail::at_node>(std::move(content))) {}

    /** Sets alignment on axes where no explicit position is supplied. */
    at alignment(value_source<cross_alignment> auto source) const {
        node_as<detail::node>().bind_self_alignment(as_value_factory<cross_alignment>(std::move(source)));
        return *this;
    }

    /** Sets the horizontal offset in the stack. */
    at x(placement_source auto source) const { return set(&detail::at_node::x, axis::horizontal, std::move(source)); }
    /** Sets the vertical offset in the stack. */
    at y(placement_source auto source) const { return set(&detail::at_node::y, axis::vertical, std::move(source)); }
    /** Sets the child's width in the stack. */
    at width(placement_source auto source) const { return set(&detail::at_node::width, axis::horizontal, std::move(source)); }
    /** Sets the child's height in the stack. */
    at height(placement_source auto source) const { return set(&detail::at_node::height, axis::vertical, std::move(source)); }

    /** Sets both dimensions using a value or a function of the placement context. */
    at size(contextual_value_source<aqr::size, const placement&> auto source) const {
        node_as<detail::at_node>().set_size(as_contextual_value_factory<aqr::size, const placement&>(std::move(source)));
        return *this;
    }

private:
    template <class Source>
    at set(detail::placement_function detail::at_node::* target, axis direction, Source source) const {
        auto& state = node_as<detail::at_node>();
        state.set(state.*target, detail::as_placement_function(direction, std::move(source)));
        return *this;
    }
};

}
