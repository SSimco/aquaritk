export module aqr.widgets:provide;

import std;
import aqr.core;
import aqr.i18n;
import aqr.gfx;
import aqr.layout;
import :inherited;
import :widget;

namespace aqr {

/**
    Gives `content` and its descendants `source` as their nearest value of type `T`, which style
    functions read with `aqr::inherited<T>()` and widget nodes with `widget_node::inherited<T>()`.
*/
export template <class T>
class provide : public element {
public:
    /** Makes the supplied signal the nearest value of its type for the child subtree. */
    provide(signal<T> source, element content) : element(std::make_shared<state>(std::move(source), std::move(content))) {}

private:
    struct state : detail::node {
        state(signal<T> source, element content) : source(std::move(source)), content(std::move(content)) {
            if constexpr (std::same_as<T, translation_overrides>) {
                this->add_effect([this] {
                    std::ignore = this->source();
                    this->invalidate_accessibility();
                });
            }
        }

        signal<T> source;
        element content;

        void mount(const detail::mount_context& context) override {
            auto local = context;
            local.inherited = context.inherited.with(source);
            node::mount(context);
            detail::element_access::mount(content, local);
        }

        void for_each_child(const std::function<void(const element&)>& visit) const override { visit(content); }

        void inspect(diagnostics& into) const override { into.kind("provide").child(content); }

        void prepare() override { detail::element_access::prepare(content); }

        void unmount() override {
            detail::element_access::unmount(content);
            node::unmount();
        }

        bool participates_in_layout() const override { return detail::element_access::participates_in_layout(content); }

        axis_constraints measure_width(float scale) override { return content.measure_width(scale); }

        axis_constraints measure_height(float width, float scale) override { return content.measure_height(width, scale); }

        void collect_layout_items(detail::layout_collector& items) override { detail::element_access::collect_layout_items(content, items); }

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
