export module aqr.widgets:adaptive;

import std;
import aqr.core;
import aqr.gfx;
import aqr.layout;
import :source;
import :widget;

namespace aqr {

/**
    Which of an `aqr::adaptive`'s widths applies: 0 below its first breakpoint, and `n` from its
    `n`th breakpoint.
*/
export struct adaptive_range {
    std::size_t index = 0;

    bool operator==(const adaptive_range&) const = default;
};

/**
    Chooses content from the width offered by the parent, subject to `min_width`. Its width
    is independent of its content. Breakpoint changes take effect before paint. Style functions
    can read the range with `aqr::inherited<adaptive_range>()`.
*/
export class adaptive : public element {
public:
    /** Creates new content on each entry into the range below the first breakpoint. */
    template <value_factory<element> Factory>
    explicit adaptive(Factory narrowest) : element(std::make_shared<state>()) {
        node_as<state>().factories.push_back(as_value_factory<element>(std::move(narrowest)));
    }

    /** Creates content once and passes it a signal for the current range, preserving its state across breakpoints. */
    template <class Factory>
        requires(!value_factory<Factory, element>) && value_factory<Factory, element, read_only_signal<adaptive_range>>
    explicit adaptive(Factory content) : element(std::make_shared<state>()) {
        node_as<state>().content_factory = std::move(content);
    }

    /** Creates new content with `factory` on each entry into this range. Supply breakpoints in increasing order. */
    adaptive at_least(float width, value_factory<element> auto factory) const {
        auto& current = node_as<state>();
        detail::require(!current.content_factory, "An adaptive with one content takes breakpoints without factories");
        current.add_breakpoint(width);
        current.factories.push_back(as_value_factory<element>(std::move(factory)));
        current.changed();
        return *this;
    }

    /** Starts a range at `width`, for an adaptive with one content. Breakpoints increase. */
    adaptive at_least(float width) const {
        auto& current = node_as<state>();
        detail::require(static_cast<bool>(current.content_factory), "An adaptive with a factory for each range takes a factory for each breakpoint");
        current.add_breakpoint(width);
        current.changed();
        return *this;
    }

    /** Sets the minimum width requested from the parent. */
    adaptive min_width(float width) const {
        detail::require(std::isfinite(width) && width >= 0, "An adaptive's minimum width must be finite and nonnegative");
        auto& current = node_as<state>();
        current.least = width;
        current.invalidate_layout();
        return *this;
    }

private:
    struct state : detail::node {
        ~state() override { detail::element_access::unmount(std::exchange(content, {})); }

        std::vector<float> breakpoints;
        std::vector<std::function<element()>> factories;
        std::function<element(read_only_signal<adaptive_range>)> content_factory;
        signal<adaptive_range> range{adaptive_range{}};
        float least = 0;
        element content;
        bool chosen = false;
        std::optional<std::size_t> shown;
        std::size_t version = 0;
        std::size_t shown_version = 0;
        std::size_t content_version = 0;

        void add_breakpoint(float width) {
            detail::require(std::isfinite(width) && width > (breakpoints.empty() ? 0.0f : breakpoints.back()), "Adaptive breakpoints must be finite, positive and increasing");
            breakpoints.push_back(width);
        }

        void changed() {
            ++version;
            invalidate_layout();
        }

        std::size_t range_at(float width) const {
            return static_cast<std::size_t>(std::ranges::upper_bound(breakpoints, width) - breakpoints.begin());
        }

        detail::mount_context content_context() const {
            auto local = *context_;
            local.inherited = context_->inherited.with(range);
            return local;
        }

        void mount_content() {
            if (context_) {
                detail::element_access::mount(content, content_context());
            }
        }

        void show_range(float width) {
            chosen = true;
            const std::size_t next = range_at(width);
            bool switched = false;

            if (content_factory) {
                switched = untracked(range).index != next;
            } else if (shown != next || shown_version != version) {
                replace(next);
                switched = true;
            }

            range.set({next});

            if (switched && context_) {
                updates_->needs_relayout = true;
                detail::layout_wrote_signals = true;
            }
        }

        void replace(std::size_t next) {
            auto replacement = factories.at(next)();

            if (const auto focused = updates_->focused.lock(); focused && !detail::path_to(content, focused.get()).empty()) {
                detail::set_focus(*updates_, nullptr);
            }

            shown = next;
            shown_version = version;
            auto previous = std::exchange(content, std::move(replacement));
            const auto current = ++content_version;
            invalidate_layout();
            detail::element_access::unmount(std::move(previous));

            if (content_version == current) {
                mount_content();
            }
        }

        void mount(const detail::mount_context& context) override {
            const auto keep_alive = shared_from_this();
            const auto current = context;
            node::mount(current);

            if (content_factory && !detail::element_access::node_of(content)) {
                content = untracked([&] { return content_factory(read_only_signal<adaptive_range>(range)); });
            }

            untracked([&] { mount_content(); });
        }

        void unmount() override {
            ++content_version;
            detail::element_access::unmount(content);
            node::unmount();
        }

        void prepare() override { detail::element_access::prepare(content); }

        axis_constraints measure_width(float) override { return {.min = least, .preferred = least, .stretch = 1}; }

        axis_constraints measure_height(float width, float scale) override {
            if (!chosen) {
                untracked([&] { show_range(width); });
            }

            return content.measure_height(width, scale);
        }

        void arrange(rect bounds) override {
            const auto keep_alive = shared_from_this();
            const float scale = layout_scale();
            node::arrange(bounds);
            const rect area = content_bounds();
            const auto before = content_version;
            untracked([&] { show_range(area.width); });

            if (!context_) {
                return;
            }

            if (content_version != before) {
                detail::element_access::prepare(content);
                content.measure_height(area.width, scale);
            }

            detail::element_access::arrange(content, area);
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

        void for_each_child(const std::function<void(const element&)>& visit) const override { visit(content); }

        void inspect(diagnostics& into) const override {
            into.kind("adaptive");

            if (chosen) {
                into.child(std::format("{}", untracked(range).index), content);
            } else {
                into.child(content);
            }
        }
    };
};

}
