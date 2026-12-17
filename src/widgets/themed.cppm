export module aqr.widgets:themed;

import std;
import aqr.core;
import aqr.gfx;
import aqr.layout;
import :theme;
import :source;
import :widget;

namespace aqr {

/** Provides a theme to one element and its descendants. */
export class themed : public element {
public:
    /** Gives the content and its descendants the theme that a signal holds. */
    themed(signal<aqr::theme> source, element content) : element(std::make_shared<state>(std::move(content))) {
        node_as<themed::state>().source = std::move(source);
    }

    /** Gives the content and its descendants a theme supplied as a value or factory. */
    themed(value_source<aqr::theme> auto source, element content) : element(std::make_shared<state>(std::move(content))) {
        auto& current = node_as<themed::state>();

        if constexpr (!value_factory<decltype(source), aqr::theme>) {
            current.source.emplace(std::move(source));
        } else {
            current.source.emplace(default_theme());
            current.binding.emplace([state = &current, source = as_value_factory<aqr::theme>(std::move(source))] {
                const auto keep_alive = state->shared_from_this();
                state->source->set(source());
            });
        }
    }

    /** Replaces the content inside the theme scope. */
    themed content(element value) const {
        auto result = *this;
        auto& state = node_as<themed::state>();
        state.content = std::move(value);
        state.remount();
        return result;
    }

private:
    struct state : detail::node {
        explicit state(element content) : content(std::move(content)) {}

        std::optional<signal<aqr::theme>> source;
        std::optional<effect> binding;
        element content;

        void remount() {
            if (context_) {
                const auto context = *context_;
                mount(context);
            }

            invalidate_layout();
        }

        void mount(const detail::mount_context& context) override {
            auto local = context;

            if (source) {
                local.inherited = context.inherited.with(*source);
            }

            node::mount(context);
            detail::element_access::mount(content, local);
        }

        void for_each_child(const std::function<void(const element&)>& visit) const override { visit(content); }

        void inspect(diagnostics& into) const override { into.kind("themed").child(content); }

        void prepare() override { detail::element_access::prepare(content); }

        void unmount() override {
            detail::element_access::unmount(content);
            node::unmount();
        }

        bool participates_in_layout() const override { return detail::element_access::participates_in_layout(content); }

        axis_constraints measure_width(float scale) override { return content.measure_width(scale); }

        axis_constraints measure_height(float width, float scale) override { return content.measure_height(width, scale); }

        void collect_layout_items(detail::layout_collector& items) override {
            detail::element_access::collect_layout_items(content, items);
        }

        void arrange(rect bounds) override {
            node::arrange(bounds);
            detail::element_access::arrange(content, content_bounds());
        }

        void paint(canvas& target) const override { content.paint(target); }

        std::shared_ptr<detail::node> hit_test(point position) override { return content.hit_test(position); }

        bool hit_path(point position, std::vector<std::shared_ptr<detail::node>>& path) override {
            path.push_back(shared_from_this());

            if (content.hit_path(position, path)) {
                return true;
            }

            path.pop_back();
            return false;
        }
    };
};

}
