export module aqr.widgets:layer;

import std;
import aqr.core;
import aqr.gfx;
import aqr.layout;
import :source;
import :widget;

namespace aqr {

/** Groups content for opacity and transform changes without rerunning layout. */
export class layer : public element {
public:
    /** Creates a recording layer around the supplied child. */
    explicit layer(element content) : element(std::make_shared<state>(std::move(content))) {}

    /** Sets the combined opacity of the child's drawing. */
    layer opacity(value_source<float> auto source) const {
        auto result = *this;
        node_as<state>().bind_opacity(as_value_factory<float>(std::move(source)));
        return result;
    }

    /** Scales the height used for layout and clipping without changing the child's natural height. */
    layer height_factor(value_source<float> auto source) const {
        auto result = *this;
        node_as<state>().bind_height_factor(as_value_factory<float>(std::move(source)));
        return result;
    }

    /** Moves the content without a new layout. Input and accessibility positions follow the content. */
    layer translate(value_source<point> auto source) const {
        auto result = *this;
        node_as<state>().bind_translation(as_value_factory<point>(std::move(source)));
        return result;
    }

    /**
        Turns, scales, or skews the content about its center without a new layout.
        Input and accessibility positions follow the content. Native views hide while the transform turns or scales them.
    */
    layer transform(value_source<aqr::transform> auto source) const {
        auto result = *this;
        node_as<state>().bind_shown(as_value_factory<aqr::transform>(std::move(source)));
        return result;
    }

    /** Controls whether the layer clips content to its bounds. */
    layer clip(bool enabled = true) const {
        auto result = *this;
        auto& current = node_as<state>();
        current.clip.set(current, enabled);
        return result;
    }

private:
    struct state : detail::node {
        explicit state(element content) : content(std::move(content)) {}

        element content;
        node_property<float, invalidation::composite> opacity{1};
        node_property<float, invalidation::layout> height_factor{1};
        node_property<bool, invalidation::paint> clip{false};
        node_property<point, invalidation::composite> translation;
        node_property<aqr::transform, invalidation::composite> shown;
        std::shared_ptr<detail::layer_frame> frame;
        rect content_area;

        mutable std::optional<std::size_t> painted_layer;
        mutable point painted_translation;
        mutable aqr::transform painted_transform;

        bool clipped() const { return *clip || *height_factor < 1; }

        void bind_opacity(std::function<float()> source) {
            opacity.bind(*this, [source = std::move(source)] { return std::clamp(source(), 0.0f, 1.0f); });
        }

        void bind_height_factor(std::function<float()> source) {
            height_factor.bind(*this, [source = std::move(source)] { return std::max(source(), 0.0f); });
        }

        void bind_translation(std::function<point()> source) {
            translation.bind(*this, std::move(source), [this](const point&) {
                if (context_ && !updates_->needs_layout) {
                    arrange(bounds_);
                    ++updates_->arrangement_generation;
                }

                invalidate_accessibility();
            });
        }

        void bind_shown(std::function<aqr::transform()> source) {
            shown.bind(*this, std::move(source), [this](const aqr::transform&) {
                ++updates_->arrangement_generation;
                invalidate_accessibility();
            });
        }

        aqr::transform child_transform() const override {
            if (*shown == aqr::transform{}) {
                return {};
            }

            const point center{content_area.x + (content_area.width / 2), content_area.y + (content_area.height / 2)};
            return aqr::transform{}.translate(center.x, center.y) * *shown * aqr::transform{}.translate(-center.x, -center.y);
        }

        std::optional<point> inside(point position) const {
            if (*shown == aqr::transform{}) {
                return position;
            }

            const auto inverse = child_transform().inverse();
            return inverse ? std::optional(inverse->apply(position)) : std::nullopt;
        }

        rect scroll_into_view(rect area) override { return detail::bounding(child_transform(), area); }

        void for_each_child(const std::function<void(const element&)>& visit) const override { visit(content); }

        void inspect(diagnostics& into) const override { into.kind("layer").child(content); }

        void mount(const detail::mount_context& context) override {
            node::mount(context);

            if (!frame || frame->parent != context.frame) {
                frame = std::make_shared<detail::layer_frame>(detail::layer_frame{.owner = weak_from_this(), .parent = context.frame});
            }

            auto inner = context;
            inner.frame = frame;
            detail::element_access::mount(content, inner);
        }

        void prepare() override { detail::element_access::prepare(content); }

        void unmount() override {
            detail::element_access::unmount(content);
            node::unmount();
        }

        bool participates_in_layout() const override { return detail::element_access::participates_in_layout(content); }

        std::optional<cross_alignment> self_alignment() const override { return detail::element_access::self_alignment(content); }
        int layout_order() const override { return detail::element_access::layout_order(content); }

        axis_constraints measure_width(float scale) override { return content.measure_width(scale); }

        axis_constraints measure_height(float width, float scale) override {
            const auto measured = content.measure_height(width, scale);

            if (*height_factor == 1) {
                return measured;
            }

            const float height = bounded_preferred(measured) * *height_factor;
            return {.min = height, .preferred = height, .max = height};
        }

        void arrange(rect bounds) override {
            node::arrange(bounds);
            const rect inner = content_bounds();
            const float content_height = bounded_preferred(content.measure_height(inner.width, layout_scale()));
            content_area = {inner.x + translation->x, inner.y + translation->y, inner.width, std::max(inner.height, content_height)};
            detail::element_access::arrange(content, content_area);
        }

        void paint(canvas& target) const override {
            painted_layer.reset();
            updates_->layers.push_back(weak_from_this());

            if (*opacity <= 0) {
                return;
            }

            const bool clips = clipped();

            if (clips) {
                target.push_clip(bounds_);
            }

            painted_transform = child_transform();
            painted_layer = target.push_layer(*opacity, painted_transform);
            painted_translation = *translation;
            struct restore {
                canvas& target;
                bool clips;
                ~restore() {
                    target.pop_layer();

                    if (clips) {
                        target.pop_clip();
                    }
                }
            } restore_canvas{target, clips};
            content.paint(target);
        }

        bool composite(canvas& kept) const override {
            const point moved{translation->x - painted_translation.x, translation->y - painted_translation.y};
            const aqr::transform placed = child_transform() * aqr::transform{}.translate(moved.x, moved.y);

            if (!painted_layer || *opacity <= 0 || (placed != painted_transform && kept.holds_in_place(*painted_layer))) {
                return false;
            }

            kept.set_layer_opacity(*painted_layer, *opacity);
            kept.set_layer_transform(*painted_layer, placed);
            return true;
        }

        std::shared_ptr<detail::node> hit_test(point position) override {
            if (clipped() && !contains(position)) {
                return nullptr;
            }

            const auto local = inside(position);
            return local ? content.hit_test(*local) : nullptr;
        }

        bool hit_path(point position, std::vector<std::shared_ptr<detail::node>>& path) override {
            if (clipped() && !contains(position)) {
                return false;
            }

            const auto local = inside(position);

            if (!local) {
                return false;
            }

            path.push_back(shared_from_this());

            if (content.hit_path(*local, path)) {
                return true;
            }

            path.pop_back();
            return false;
        }
    };
};

}
