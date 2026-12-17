export module aqr.widgets:content_node;

import std;
import aqr.gfx;
import aqr.layout;
import :widget;

namespace aqr::detail {

struct content_node : node {
    ~content_node() override { clear_content(); }

    element content;
    std::size_t content_version = 0;

    void clear_content() { element_access::unmount(std::exchange(content, {})); }

    void mount_content() {
        if (context_) {
            const auto current = *context_;
            element_access::mount(content, current);
        }
    }

    void replace_content(element replacement, bool mount_now = true) {
        if (element_access::node_of(content) == element_access::node_of(replacement)) {
            return;
        }

        auto previous = std::exchange(content, std::move(replacement));
        const auto version = ++content_version;
        invalidate_layout();
        element_access::unmount(std::move(previous));

        if (mount_now && content_version == version) {
            mount_content();
        }
    }

    void unmount() override {
        ++content_version;
        element_access::unmount(content);
        node::unmount();
    }

    virtual bool accepts_content_input() const { return true; }

    void for_each_child(const std::function<void(const element&)>& visit) const override { visit(content); }

    void for_each_focus_child(const std::function<void(const element&)>& visit) const override {
        if (accepts_content_input()) {
            visit(content);
        }
    }

    bool participates_in_layout() const override { return element_access::participates_in_layout(content); }

    void prepare() override { element_access::prepare(content); }

    axis_constraints measure_width(float scale) override { return content.measure_width(scale); }

    axis_constraints measure_height(float width, float scale) override { return content.measure_height(width, scale); }

    void collect_layout_items(layout_collector& items) override { element_access::collect_layout_items(content, items); }

    void arrange(rect bounds) override {
        node::arrange(bounds);
        element_access::arrange(content, content_bounds());
    }

    void paint(canvas& target) const override { content.paint(target); }

    std::shared_ptr<node> hit_test(point position) override { return accepts_content_input() ? content.hit_test(position) : nullptr; }

    bool hit_path(point position, std::vector<std::shared_ptr<node>>& path) override {
        if (!accepts_content_input()) {
            return false;
        }

        path.push_back(shared_from_this());

        if (content.hit_path(position, path)) {
            return true;
        }

        path.pop_back();
        return false;
    }
};

}
