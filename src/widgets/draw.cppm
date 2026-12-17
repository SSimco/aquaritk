export module aqr.widgets:draw;

import std;
import aqr.core;
import aqr.gfx;
import aqr.platform;
import :source;
import :theme;
import :widget;

namespace aqr {

/** A widget that invokes a painter with its canvas, bounds, and theme. */
export class draw : public widget {
public:
    /** Records drawing commands for the widget's bounds and theme. */
    using painter = std::function<void(canvas&, rect, const aqr::theme&)>;
    /** Returns whether the supplied mouse event was handled. */
    using mouse_handler = std::function<bool(const mouse_event&, rect)>;

    /** Creates a drawing widget with the given size source and painter. */
    draw(value_source<aqr::size> auto size, painter paint)
        : widget(std::make_shared<state>(std::move(paint))) {
        node_as<state>().bind_size(as_value_factory<aqr::size>(std::move(size)));
    }

    /** Installs the mouse handler for the drawing widget. */
    draw on_mouse(mouse_handler handler) const {
        auto result = *this;
        node_as<state>().handler = std::move(handler);
        return result;
    }

private:
    struct state : detail::node {
        explicit state(painter paint) : paint_with(std::move(paint)) {}

        painter paint_with;
        mouse_handler handler;
        aqr::size size;
        std::optional<effect> size_binding;
        mutable std::optional<effect> paint_binding;
        mutable canvas* painting = nullptr;

        void inspect(diagnostics& into) const override { into.kind("draw").add("size", size, std::format("{}x{}", size.width, size.height)); }

        void bind_size(std::function<aqr::size()> fn) {
            size_binding.emplace([this, fn = std::move(fn)] {
                const auto keep_alive = shared_from_this();
                const auto next = fn();

                if (next.width == size.width && next.height == size.height) {
                    return;
                }

                size = next;
                invalidate_layout();
            });
        }

        void unmount() override {
            paint_binding.reset();
            node::unmount();
        }

        aqr::size natural_size(float) override { return size; }

        void paint(canvas& target) const override {
            painting = &target;
            paint_binding.emplace([this, updates = updates_] {
                if (!painting) {
                    updates->needs_paint = true;
                    return;
                }

                paint_with(*painting, content_bounds(), context_ ? context_->theme_source()() : default_theme());
            });
            painting = nullptr;
        }

        bool on_mouse(const mouse_event& event) override { return handler && detail::invoke_callback(handler, event, content_bounds()); }

        bool releases_anywhere() const override { return true; }
    };
};

}
