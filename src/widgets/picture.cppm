export module aqr.widgets:picture;

import std;
import aqr.core;
import aqr.gfx;
import aqr.gui;
import :theme;
import :source;
import :widget;
import :icon;

namespace aqr {

/** Controls how an image is sized and cropped within its widget. */
export enum class image_fit {
    contain,
    cover,
    fill,
    none,
    scale_down,
};

/** Rounding, sampling, and placeholder appearance for pictures. */
export struct picture_style {
    float corner_radius = 0;
    image_sampling sampling = image_sampling::linear;
    std::optional<color> placeholder{};

    bool operator==(const picture_style&) const = default;
    /** Lists picture style fields that can change without relayout. */
    static constexpr auto paint_fields() { return std::tuple{&picture_style::corner_radius, &picture_style::sampling, &picture_style::placeholder}; }
};

/** Returns the style unchanged because its fields do not use theme defaults. */
export picture_style resolve_style(picture_style style, const theme&) {
    return style;
}

namespace detail {

struct fitted_image {
    rect destination;
    rect source;
};

aqr::size fit_scale(aqr::size natural, rect area, image_fit fit) {
    const float wide = area.width / natural.width;
    const float tall = area.height / natural.height;
    float scale_x = 1;
    float scale_y = 1;
    switch (fit) {
    case image_fit::contain:
        scale_x = scale_y = std::min(wide, tall);
        break;
    case image_fit::cover:
        scale_x = scale_y = std::max(wide, tall);
        break;
    case image_fit::fill:
        scale_x = wide;
        scale_y = tall;
        break;
    case image_fit::none:
        break;
    case image_fit::scale_down:
        scale_x = scale_y = std::min({wide, tall, 1.0f});
        break;
    }
    return {scale_x, scale_y};
}

export fitted_image fit_content(aqr::size natural, aqr::size density, rect area, image_fit fit) {
    const aqr::size scale = fit_scale(natural, area, fit);

    struct span {
        float start;
        float length;
        float source_start;
        float source_length;
    };
    const auto place = [&](float start, float length, float natural_length, float pixels_per_unit, float scale) -> span {
        const float pixels = natural_length * pixels_per_unit;
        const float drawn = natural_length * scale;

        if (drawn <= length) {
            return {start + (length - drawn) / 2, drawn, 0, pixels};
        }

        const float visible = std::min(length / scale * pixels_per_unit, pixels);
        return {start, length, (pixels - visible) / 2, visible};
    };
    const span x = place(area.x, area.width, natural.width, density.width, scale.width);
    const span y = place(area.y, area.height, natural.height, density.height, scale.height);
    return {
        .destination = {x.start, y.start, x.length, y.length},
        .source = {x.source_start, y.source_start, x.source_length, y.source_length},
    };
}

export fitted_image fit_image(const image& shown, rect area, image_fit fit) {
    return fit_content(shown.size(), {shown.scale(), shown.scale()}, area, fit);
}

}

/** Displays a raster image, SVG, or animation. */
export class picture : public styled_widget<picture, picture_style> {
public:
    /** Creates a picture from a source of raster images or SVG documents. */
    explicit picture(value_source<image_content> auto source)
        : styled_widget(std::make_shared<state>([]() { return picture_style{}; })) {
        node_as<state>().bind_content([fn = as_value_factory<image_content>(std::move(source))] {
            return std::visit([](auto value) { return content(std::move(value)); }, fn());
        });
    }

    /**
        Plays the animation while the picture shows, and shows its first frame while the system
        asks for reduced motion.
    */
    explicit picture(value_source<animated_image> auto source)
        : styled_widget(std::make_shared<state>([]() { return picture_style{}; })) {
        node_as<state>().bind_content([fn = as_value_factory<animated_image>(std::move(source))] { return content(fn()); });
    }

    /** Shows the placeholder until the load finishes, and after an error. */
    template <class T>
        requires std::same_as<T, image> || std::same_as<T, svg_document> || std::same_as<T, animated_image>
    explicit picture(loading<T> source)
        : picture([source] { return source.value_or_empty(); }) {}

    /** Controls how the image fits into the space allotted to the picture. */
    picture fit(value_source<image_fit> auto source) const {
        auto result = *this;
        node_as<picture::state>().bind_fit(as_value_factory<image_fit>(std::move(source)));
        return result;
    }

    /**
        Pauses an animation on its current frame while false. An animation that has finished its
        plays starts again when this becomes true.
    */
    picture playing(value_source<bool> auto source) const {
        auto result = *this;
        auto& state = node_as<picture::state>();
        state.playing.bind(state, as_value_factory<bool>(std::move(source)), [&state](bool now) { state.playing_changed(now); });
        return result;
    }

private:
    using content = std::variant<image, svg_document, animated_image>;

    static aqr::size content_size(const content& shown) {
        return std::visit([](const auto& value) { return value.size(); }, shown);
    }

    static bool content_empty(const content& shown) {
        return std::visit([](const auto& value) { return value.empty(); }, shown);
    }

    static bool same_content(const content& left, const content& right) {
        if (left.index() != right.index()) {
            return false;
        }

        return std::visit(
            [&]<class T>(const T& value) {
                const T& other = std::get<T>(right);

                if constexpr (std::same_as<T, image>) {
                    return value.state() == other.state() && value.scale() == other.scale();
                } else {
                    return value.state() == other.state();
                }
            },
            left
        );
    }

    static constexpr float most_raster_shrink = 0.5f;
    static constexpr float most_raster_stretch = 1.25f;

    struct raster_size {
        int width = 0;
        int height = 0;

        bool operator==(const raster_size&) const = default;
    };

    struct state : detail::styled_node<picture_style> {
        explicit state(std::function<picture_style()> style) : styled_node(std::move(style)) {
            reduced_motion.bind(*this, [] { return system_preferences().reduced_motion(); });
        }

        content shown;
        image_fit fit = image_fit::contain;
        std::optional<effect> content_binding;
        std::optional<effect> fit_binding;
        node_property<bool, invalidation::paint> playing{true};
        node_property<bool, invalidation::paint> reduced_motion;

        mutable image raster;
        mutable bool exact_raster_due = false;
        mutable raster_size painted_raster_size;
        mutable std::optional<raster_size> ticked_raster_size;
        ticker settle{[this](std::chrono::steady_clock::time_point) {
            if (std::exchange(ticked_raster_size, painted_raster_size) != painted_raster_size) {
                return true;
            }

            exact_raster_due = true;
            invalidate_paint();
            return false;
        }};

        std::size_t frame = 0;
        int played = 0;
        bool finished = false;
        mutable bool painted = false;
        mutable timer next_frame;
        mutable detail::timer_clock::time_point frame_due;
        std::function<void()> on_frame_due = [this] { advance_frame(); };

        void inspect(diagnostics& into) const override { into.kind("picture").add("content", diagnostic_symbol{shown_outline()}); }

        std::string shown_outline() const {
            if (content_empty(shown)) {
                return "empty";
            }

            if (const auto* still = std::get_if<image>(&shown)) {
                return std::format("{}x{}", still->width(), still->height());
            }

            if (const auto* animation = std::get_if<animated_image>(&shown)) {
                return std::format("animated {}x{}, {} frames", animation->width(), animation->height(), animation->frames().size());
            }

            const aqr::size natural = content_size(shown);
            return std::format("svg {}x{}", natural.width, natural.height);
        }

        void bind_content(std::function<content()> fn) {
            content_binding.emplace([this, fn = std::move(fn)] {
                const auto keep_alive = shared_from_this();
                auto next = fn();

                if (same_content(next, shown)) {
                    return;
                }

                const aqr::size before = content_size(shown);
                shown = std::move(next);
                const aqr::size after = content_size(shown);
                raster = {};
                settle.stop();
                restart_animation();

                if (!has_fixed_size() && (before.width != after.width || before.height != after.height)) {
                    invalidate_layout();
                } else {
                    invalidate_paint();
                }
            });
        }

        void bind_fit(std::function<image_fit()> fn) {
            fit_binding.reset();
            fit_binding.emplace([this, fn = std::move(fn)] {
                const auto keep_alive = shared_from_this();
                const image_fit next = fn();

                if (next == fit) {
                    return;
                }

                fit = next;
                invalidate_paint();
            });
        }

        void playing_changed(bool now) {
            if (now && finished) {
                restart_animation();
            }
        }

        void restart_animation() {
            frame = 0;
            played = 0;
            finished = false;
            painted = false;
            next_frame.stop();
        }

        void unmount() override {
            settle.stop();
            next_frame.stop();
            styled_node::unmount();
        }

        aqr::size natural_size(float) override { return content_size(shown); }

        void paint(canvas& target) const override {
            const rect area = content_bounds();

            if (content_empty(shown)) {
                if (style.placeholder) {
                    target.fill_rounded_rect(area, style.corner_radius, *style.placeholder);
                }

                return;
            }

            if (area.width <= 0 || area.height <= 0) {
                return;
            }

            const image_paint paint{.corner_radius = style.corner_radius, .sampling = style.sampling};

            if (const auto* still = std::get_if<image>(&shown)) {
                draw_raster(target, *still, paint, area);
            } else if (const auto* animation = std::get_if<animated_image>(&shown)) {
                paint_animation(target, *animation, paint, area);
            } else {
                paint_document(target, std::get<svg_document>(shown), paint, area);
            }
        }

        void draw_raster(canvas& target, const image& bitmap, image_paint paint, rect area) const {
            const auto fitted = detail::fit_image(bitmap, area, fit);
            paint.source = fitted.source;
            target.draw_image(fitted.destination, bitmap, paint);
        }

        void paint_animation(canvas& target, const animated_image& animation, const image_paint& paint, rect area) const {
            const auto frames = animation.frames();

            if (*reduced_motion) {
                next_frame.stop();
                draw_raster(target, frames.front().picture, paint, area);
                return;
            }

            if (frames.size() > 1 && *playing && !finished) {
                painted = true;

                if (!next_frame.running()) {
                    schedule_frame(detail::timer_now(), frames[frame].duration);
                }
            } else {
                next_frame.stop();
            }

            draw_raster(target, frames[frame].picture, paint, area);
        }

        void schedule_frame(detail::timer_clock::time_point now, std::chrono::milliseconds duration) const {
            frame_due = now + duration;
            next_frame = after(duration, on_frame_due);
        }

        void advance_frame() {
            if (!std::exchange(painted, false)) {
                return;
            }

            const auto frames = std::get<animated_image>(shown).frames();
            const int plays = std::get<animated_image>(shown).plays();

            if (frame + 1 == frames.size()) {
                ++played;

                if (plays != 0 && played >= plays) {
                    finished = true;
                    return;
                }
            }

            frame = (frame + 1) % frames.size();
            invalidate_paint();
            const auto now = detail::timer_now();
            const auto due = frame_due + frames[frame].duration;

            if (due > now) {
                frame_due = due;
                next_frame = after(due - now, on_frame_due);
            } else {
                schedule_frame(now, frames[frame].duration);
            }
        }

        void paint_document(canvas& target, const svg_document& document, image_paint paint, rect area) const {
            const aqr::size natural = document.size();
            const aqr::size scale = detail::fit_scale(natural, area, fit);
            const raster_size wanted{
                std::max(1, static_cast<int>(std::lround(natural.width * scale.width * target.scale()))),
                std::max(1, static_cast<int>(std::lround(natural.height * scale.height * target.scale()))),
            };

            if (!reuse_raster(wanted)) {
                auto made = document.rasterize(wanted.width, wanted.height);

                if (!made) {
                    return;
                }

                raster = *std::move(made);
                exact_raster_due = false;
            }

            const aqr::size density = {static_cast<float>(raster.width()) / natural.width, static_cast<float>(raster.height()) / natural.height};
            const auto fitted = detail::fit_content(natural, density, area, fit);
            paint.source = fitted.source;
            target.draw_image(fitted.destination, raster, paint);
        }

        bool reuse_raster(raster_size wanted) const {
            if (raster.empty() || exact_raster_due) {
                return false;
            }

            painted_raster_size = wanted;

            if (wanted == raster_size{raster.width(), raster.height()}) {
                return true;
            }

            const auto within = [](int shown, int rasterized) {
                const float ratio = static_cast<float>(shown) / static_cast<float>(rasterized);
                return ratio >= most_raster_shrink && ratio <= most_raster_stretch;
            };

            if (!within(wanted.width, raster.width()) || !within(wanted.height, raster.height())) {
                return false;
            }

            if (!settle.running()) {
                ticked_raster_size.reset();
                settle.start();
            }

            return settle.running();
        }
    };
};

}
