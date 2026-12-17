export module aqr.widgets:scaled;

import std;
import aqr.core;
import aqr.gfx;
import aqr.layout;
import :source;
import :widget;

namespace aqr {

/**
    Applies a display scale of the window scale times factor. Content layout, text, images, and pixel
    alignment use this scale. Each content unit spans factor surrounding units.
*/
export class scaled : public element {
public:
    /** Creates a scale scope around the supplied child. */
    explicit scaled(element content) : element(std::make_shared<state>(std::move(content))) {}

    /** A factor must be finite and positive. The default is 1. */
    scaled factor(value_source<float> auto source) const {
        auto result = *this;
        node_as<state>().bind_factor(as_value_factory<float>(std::move(source)));
        return result;
    }

    /** Returns the current scale factor relative to the surrounding content. */
    float factor() const { return *node_as<state>().factor; }

private:
    struct state : detail::node {
        explicit state(element content) : content(std::move(content)) {}

        element content;
        node_property<float, invalidation::layout> factor{1};
        std::shared_ptr<detail::layer_frame> frame;

        void bind_factor(std::function<float()> source) {
            factor.bind(*this, [source = std::move(source)] {
                const float next = source();
                detail::require(std::isfinite(next) && next > 0, "A scale factor must be finite and positive.");
                return next;
            });
        }

        void for_each_child(const std::function<void(const element&)>& visit) const override { visit(content); }

        void inspect(diagnostics& into) const override { into.kind("scaled").add("factor", *factor).child(content); }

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

        axis_constraints enlarged(axis_constraints inner) const {
            return {.min = inner.min * *factor, .preferred = inner.preferred * *factor, .max = inner.max * *factor, .stretch = inner.stretch};
        }

        axis_constraints measure_width(float scale) override { return enlarged(content.measure_width(scale * *factor)); }

        axis_constraints measure_height(float width, float scale) override {
            return enlarged(content.measure_height(width / *factor, scale * *factor));
        }

        void arrange(rect bounds) override {
            node::arrange(bounds);
            const rect inner = content_bounds();
            detail::element_access::arrange(content, {inner.x / *factor, inner.y / *factor, inner.width / *factor, inner.height / *factor});
        }

        aqr::transform child_transform() const override { return aqr::transform{}.scale(*factor); }

        rect scroll_into_view(rect area) override { return detail::bounding(child_transform(), area); }

        void paint(canvas& target) const override {
            target.push_scale(*factor);
            struct restore {
                canvas& target;
                ~restore() { target.pop_scale(); }
            } restore_canvas{target};
            content.paint(target);
        }

        point inside(point position) const { return {position.x / *factor, position.y / *factor}; }

        std::shared_ptr<detail::node> hit_test(point position) override { return content.hit_test(inside(position)); }

        bool hit_path(point position, std::vector<std::shared_ptr<detail::node>>& path) override {
            path.push_back(shared_from_this());

            if (content.hit_path(inside(position), path)) {
                return true;
            }

            path.pop_back();
            return false;
        }
    };
};

}
