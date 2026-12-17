export module aqr.controls:pane;

import std;
import aqr.core;
import aqr.layout;
import aqr.widgets;

namespace aqr::detail {

class pane_node : public widget_node {
public:
    explicit pane_node(element content) : content_(std::move(content)) { attach_child(content_); }

    void inspect(diagnostics& into) const override { into.child(content_); }

    const element& content() const { return content_; }

protected:
    void for_each_child(const std::function<void(const element&)>& visit) const override { visit(content_); }
    bool hit(point) const override { return false; }
    axis_constraints measure_width(float scale) override { return content_.measure_width(scale); }
    axis_constraints measure_height(float width, float scale) override { return content_.measure_height(width, scale); }
    std::optional<float> baseline(aqr::size outer) override { return content_.baseline(outer); }
    void arrange(rect content) override { arrange_child(content_, content); }

private:
    element content_;
};

}
