export module aqr.gfx:canvas;

import std;
import aqr.core;
import aqr.text;
import aqr.image;
import :outline;
import :external_image;

namespace aqr {

namespace detail {

struct canvas_access;
}

/** Initial size, maximum size, and per-glyph padding for a square glyph atlas. */
export struct atlas_style {
    int initial_size = 512;
    int max_size = 8192;
    /** Empty pixels around each glyph, so that sampling never touches a neighbor. */
    int padding = 1;
};

/** A glyph's pixel rectangle in the atlas and its bearings from the pen. */
export struct atlas_entry {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    int left = 0;
    int top = 0;
};

/** A cache of glyph coverage bitmaps. Atlas entries keep their pixel positions when the atlas grows. */
export class glyph_atlas {
public:
    /** Allocates an empty atlas using the requested initial size. */
    explicit glyph_atlas(atlas_style style = {}) : style_(style), size_(style.initial_size) {
        pixels_.resize(static_cast<std::size_t>(size_) * static_cast<std::size_t>(size_));
        mark_dirty({
            .x = 0,
            .y = 0,
            .width = size_,
            .height = size_,
        });
    }

    /**
        Finds or rasterizes a glyph at a device-pixel size. Returns an empty result if the glyph cannot be recorded in the atlas.
    */
    std::optional<atlas_entry> find(const font& face, std::uint32_t glyph, float pixel_size) {
        const key id{&face.state(), glyph, std::lround(pixel_size * 64.0f)};

        if (const auto found = entries_.find(id); found != entries_.end()) {
            return found->second;
        }

        std::optional<atlas_entry> entry;

        if (const auto bitmap = face.rasterize(glyph, pixel_size)) {
            if (const auto placed = reserve(bitmap->width, bitmap->height)) {
                for (int row = 0; row < bitmap->height; ++row) {
                    std::copy_n(bitmap->coverage.data() + std::ptrdiff_t{row} * bitmap->width, bitmap->width, pixels_.data() + std::ptrdiff_t{placed->y + row} * size_ + placed->x);
                }

                mark_dirty(*placed);
                entry = atlas_entry{
                    .x = placed->x,
                    .y = placed->y,
                    .width = bitmap->width,
                    .height = bitmap->height,
                    .left = bitmap->left,
                    .top = bitmap->top,
                };
            }
        }

        entries_.emplace(id, entry);
        return entry;
    }

    /** Returns the current width and height of the atlas in pixels. */
    int size() const { return size_; }
    /** Borrows the atlas's row-major 8-bit coverage pixels. */
    const std::vector<std::uint8_t>& pixels() const { return pixels_; }

    /** Returns and clears the bounds dirty since the last call, in atlas pixels. */
    std::optional<rect> take_dirty() {
        return std::exchange(dirty_, std::nullopt);
    }

private:
    friend struct detail::canvas_access;

    using key = std::tuple<const detail::font_state*, std::uint32_t, long>;

    struct pixel_rect {
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
    };

    std::optional<pixel_rect> reserve(int width, int height) {
        const int needed_width = width + style_.padding;
        const int needed_height = height + style_.padding;
        while (true) {
            if (shelf_x_ + needed_width > size_) {
                shelf_x_ = 0;
                shelf_y_ += shelf_height_;
                shelf_height_ = 0;
            }

            if (needed_width <= size_ && shelf_y_ + needed_height <= size_) {
                break;
            }

            if (size_ * 2 > style_.max_size) {
                return std::nullopt;
            }

            grow();
        }
        const pixel_rect placed{.x = shelf_x_, .y = shelf_y_, .width = width, .height = height};
        shelf_x_ += needed_width;
        shelf_height_ = std::max(shelf_height_, needed_height);
        return placed;
    }
    void grow() {
        const int doubled = size_ * 2;
        std::vector<std::uint8_t> larger(static_cast<std::size_t>(doubled) * static_cast<std::size_t>(doubled));

        for (int row = 0; row < size_; ++row) {
            std::copy_n(pixels_.data() + std::ptrdiff_t{row} * size_, size_, larger.data() + std::ptrdiff_t{row} * doubled);
        }

        pixels_ = std::move(larger);
        size_ = doubled;
        dirty_.reset();
        mark_dirty({
            .x = 0,
            .y = 0,
            .width = size_,
            .height = size_,
        });
    }
    void mark_dirty(pixel_rect region) {
        const auto left = static_cast<float>(region.x);
        const auto top = static_cast<float>(region.y);
        const auto right = static_cast<float>(region.x + region.width);
        const auto bottom = static_cast<float>(region.y + region.height);

        if (!dirty_) {
            dirty_ = rect{left, top, right - left, bottom - top};
            return;
        }

        const float merged_left = std::min(dirty_->x, left);
        const float merged_top = std::min(dirty_->y, top);
        const float merged_right = std::max(dirty_->x + dirty_->width, right);
        const float merged_bottom = std::max(dirty_->y + dirty_->height, bottom);
        dirty_ = rect{merged_left, merged_top, merged_right - merged_left, merged_bottom - merged_top};
    }

    atlas_style style_;
    int size_;
    std::vector<std::uint8_t> pixels_;
    std::map<key, std::optional<atlas_entry>> entries_;
    int shelf_x_ = 0;
    int shelf_y_ = 0;
    int shelf_height_ = 0;
    std::optional<rect> dirty_;
};

namespace detail {

export constexpr float kind_rounded_rect = 0;
export constexpr float kind_glyph = 1;
export constexpr float kind_segment = 2;
export constexpr float kind_image = 3;
export constexpr float kind_arc = 4;
export constexpr float kind_gradient = 5;
export constexpr float kind_hue = 6;
export constexpr float kind_saturation_value = 7;
constexpr float kind_checker = 8;
export constexpr float kind_path = 9;

export constexpr unsigned image_colorize = 1;
export constexpr unsigned image_nearest = 2;
export constexpr unsigned image_external = 4;

export constexpr unsigned path_even_odd = 1;
export constexpr unsigned path_gradient = 2;

constexpr int path_band_height = 16;
constexpr std::size_t path_band_edges = 64;
}

/** A recorded shape and the parameters its renderer uses. */
export struct draw_instance {
    std::array<float, 4> rect;
    std::array<float, 4> data;
    std::array<float, 4> color;
    std::array<float, 4> shape;
    /**
        Maps device pixels to target pixels. `axes` holds the basis vectors.
        `offset` holds translation, layer index, and rounded clip index. A rounded clip index of zero disables rounding.
    */
    std::array<float, 4> axes = {1, 0, 0, 1};
    std::array<float, 4> offset = {0, 0, 0, 0};
};

/** A layer transform and opacity include all parent layers. */
export struct layer_parameters {
    std::array<float, 4> axes = {1, 0, 0, 1};
    /** The offset in xy, then the opacity. */
    std::array<float, 4> offset = {0, 0, 1, 0};
};

/** Maps target pixels to a rounded clip. offset holds translation, radius, and parent index. */
export struct rounded_clip_parameters {
    std::array<float, 4> rect{};
    std::array<float, 4> axes{};
    std::array<float, 4> offset{};
};

/** A border width in logical units or a device-pixel hairline. */
export class border_width {
public:
    /** Numeric widths use logical units. Zero draws no border. */
    constexpr border_width(float logical = 0) : logical_(logical) {}

    /** Hairlines stay one device pixel wide after transforms. */
    static constexpr border_width hairline() {
        border_width result;
        result.hairline_ = true;
        return result;
    }

    /** Returns the stored width in logical units. Read `is_hairline()` to distinguish a hairline. */
    constexpr float logical() const { return logical_; }
    /** Returns whether the border uses one device pixel. */
    constexpr bool is_hairline() const { return hairline_; }
    bool operator==(const border_width&) const = default;

private:
    float logical_ = 0;
    bool hairline_ = false;
};

/** A contiguous range of draw records with a shared clip. */
export struct draw_batch {
    std::size_t first_instance;
    std::size_t instance_count;
    /** Uses recorded device pixels before layer changes. Empty selects the full render target. */
    std::optional<aqr::rect> clip;
    /** The clip as `canvas::device_clip` finds it after layers change. */
    std::optional<std::size_t> clip_entry;
};

namespace detail {

export float rounded_distance(rect bounds, float radius, point position) {
    const float qx = std::abs(position.x - bounds.x - bounds.width / 2) - bounds.width / 2 + radius;
    const float qy = std::abs(position.y - bounds.y - bounds.height / 2) - bounds.height / 2 + radius;
    return std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f) - radius;
}

float rounded_device_distance(rect bounds, float radius, point position, const aqr::transform& inverse) {
    const float x = position.x - bounds.x - bounds.width / 2;
    const float y = position.y - bounds.y - bounds.height / 2;
    const float qx = std::abs(x) - bounds.width / 2 + radius;
    const float qy = std::abs(y) - bounds.height / 2 + radius;
    const float outside = std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f));
    const float gx = (x < 0 ? -1.0f : 1.0f) * (outside > 0 ? std::max(qx, 0.0f) / outside : (qx >= qy ? 1.0f : 0.0f));
    const float gy = (y < 0 ? -1.0f : 1.0f) * (outside > 0 ? std::max(qy, 0.0f) / outside : (qx >= qy ? 0.0f : 1.0f));
    const float normal = std::hypot(inverse.a * gx + inverse.b * gy, inverse.c * gx + inverse.d * gy);
    return (outside + std::min(std::max(qx, qy), 0.0f) - radius) / std::max(normal, 1e-12f);
}

rect intersection(rect left, rect right) {
    const float x = std::max(left.x, right.x);
    const float y = std::max(left.y, right.y);
    const float right_edge = std::min(left.x + left.width, right.x + right.width);
    const float bottom = std::min(left.y + left.height, right.y + right.height);
    return {x, y, std::max(0.0f, right_edge - x), std::max(0.0f, bottom - y)};
}

export rect bounding(const aqr::transform& shown, rect bounds) {
    if (shown == aqr::transform{}) {
        return bounds;
    }

    const std::array corners{
        shown.apply({bounds.x, bounds.y}),
        shown.apply({bounds.x + bounds.width, bounds.y}),
        shown.apply({bounds.x, bounds.y + bounds.height}),
        shown.apply({bounds.x + bounds.width, bounds.y + bounds.height}),
    };
    const auto [left, right] = std::ranges::minmax(corners | std::views::transform(&point::x));
    const auto [top, bottom] = std::ranges::minmax(corners | std::views::transform(&point::y));
    return {left, top, right - left, bottom - top};
}

}

/** Selects interpolation or nearest-pixel sampling for an image. */
export enum class image_sampling {
    linear,
    nearest,
};

/** The axis along which a rectangular gradient changes color. */
export enum class gradient_direction {
    horizontal,
    vertical,
};

/** Sampling, source region, rounding, and tint for a drawn image. */
export struct image_paint {
    /** Source coordinates use image pixels. */
    std::optional<rect> source{};
    float corner_radius = 0;
    std::optional<color> colorize{};
    image_sampling sampling = image_sampling::linear;
};

/** Text ranges use UTF-8 byte offsets. */
export struct text_color {
    std::size_t start = 0;
    std::size_t end = 0;
    color fill;
};

/** Records drawing commands for a frame. Coordinates use logical units with the origin at the top left. */
export class canvas {
public:
    /** Starts a recording at the given device scale, using the supplied atlas for text. */
    canvas(glyph_atlas& atlas, float scale) : atlas_(&atlas), scale_(scale) {}

    /** Returns the current number of device pixels per logical unit. */
    float scale() const { return scale_; }

    /** Sets the frame's background color. Opaque targets ignore its alpha. */
    void clear(color with) { clear_ = with; }

    /** Intersects subsequent drawing with a rectangular clip. A rotated clip uses its upright bounding rectangle. */
    void push_clip(rect bounds) {
        detail::require(std::isfinite(bounds.x) && std::isfinite(bounds.y) && std::isfinite(bounds.width) && std::isfinite(bounds.height), "Clip bounds must be finite.");
        bounds.width = std::max(0.0f, bounds.width);
        bounds.height = std::max(0.0f, bounds.height);
        bounds = transformed(bounds);
        clip_entry entry{.bounds = bounds, .layer = current_layer(), .scale = scale_};

        if (!clip_stack_.empty()) {
            const clip_entry& parent = clip_entries_[clip_stack_.back()];
            entry.rounded = parent.rounded;

            if (parent.layer == entry.layer) {
                const float to_current = parent.scale / scale_;
                const rect outer{parent.bounds.x * to_current, parent.bounds.y * to_current, parent.bounds.width * to_current, parent.bounds.height * to_current};
                entry.bounds = detail::intersection(bounds, outer);
                entry.outer = parent.outer;
            } else {
                entry.outer = clip_stack_.back();
            }
        }

        entry.empty = entry.bounds.width <= 0 || entry.bounds.height <= 0 || (entry.outer && clip_entries_[*entry.outer].empty);
        clips_.push_back(clips_.empty() ? bounds : detail::intersection(bounds, clips_.back()));
        clip_stack_.push_back(clip_entries_.size());
        clip_entries_.push_back(entry);
    }

    /** Intersects subsequent drawing with a rounded rectangle in the current coordinates. */
    void push_rounded_clip(rect bounds, float radius) {
        detail::require(std::isfinite(radius) && radius >= 0, "Clip radius must be finite and nonnegative.");
        detail::require(std::isfinite(bounds.x) && std::isfinite(bounds.y) && std::isfinite(bounds.width) && std::isfinite(bounds.height), "Clip bounds must be finite.");
        const float left = std::round(bounds.x * scale_);
        const float top = std::round(bounds.y * scale_);
        const float width = std::max(0.0f, std::round((bounds.x + bounds.width) * scale_) - left);
        const float height = std::max(0.0f, std::round((bounds.y + bounds.height) * scale_) - top);
        push_clip({left / scale_, top / scale_, width / scale_, height / scale_});
        auto& entry = clip_entries_[clip_stack_.back()];
        auto mapping = current_transform();
        mapping.e *= scale_;
        mapping.f *= scale_;

        if (rounded_clips_.empty()) {
            rounded_clips_.emplace_back();
        }

        rounded_clips_.push_back({{left, top, width, height}, std::min(radius * scale_, std::min(width, height) / 2), entry.rounded, current_layer(), mapping});
        entry.rounded = rounded_clips_.size() - 1;
    }

    /** Removes the most recently pushed clip, if any. */
    void pop_clip() {
        if (!clips_.empty()) {
            clips_.pop_back();
            clip_stack_.pop_back();
        }
    }

    /** Returns the current rectangular clip, if any. */
    std::optional<rect> clip() const { return clips_.empty() ? std::nullopt : std::optional(clips_.back()); }

    /** Returns true when the complete rectangle fits inside every active clip. */
    bool clip_contains(rect bounds) const {
        if (clip_stack_.empty()) {
            return true;
        }

        const auto layers = layer_table();
        const auto& layer = layers[current_layer()];
        const aqr::transform outer{layer.axes[0], layer.axes[1], layer.axes[2], layer.axes[3], layer.offset[0], layer.offset[1]};
        const auto mapping = outer * device_transform();
        const auto shown = detail::bounding(mapping, bounds);
        const auto scissor = device_clip({0, 0, {}, clip_stack_.back()}, layers);

        if (scissor && (shown.x < scissor->x || shown.y < scissor->y || shown.x + shown.width > scissor->x + scissor->width || shown.y + shown.height > scissor->y + scissor->height)) {
            return false;
        }

        const auto clips = rounded_clip_table(layers);

        for (std::size_t index = clip_entries_[clip_stack_.back()].rounded; index != 0; index = static_cast<std::size_t>(clips[index].offset[3])) {
            const auto& clip = clips[index];
            const rect area{clip.rect[0], clip.rect[1], clip.rect[2], clip.rect[3]};
            const aqr::transform inverse{clip.axes[0], clip.axes[1], clip.axes[2], clip.axes[3], clip.offset[0], clip.offset[1]};

            if (area.width <= 0 || area.height <= 0) {
                return false;
            }

            for (point corner : std::array{point{bounds.x, bounds.y}, point{bounds.x + bounds.width, bounds.y}, point{bounds.x, bounds.y + bounds.height}, point{bounds.x + bounds.width, bounds.y + bounds.height}}) {
                if (detail::rounded_distance(area, clip.offset[2], inverse.apply(mapping.apply(corner))) > 1e-4f) {
                    return false;
                }
            }
        }

        return true;
    }

    /** Multiplies opacity for subsequent shapes. Overlapping shapes remain individually translucent. */
    void push_opacity(float opacity) {
        detail::require(std::isfinite(opacity), "Opacity must be finite.");
        opacities_.push_back(std::clamp(opacity, 0.0f, 1.0f) * this->opacity());
    }

    /** Removes the most recently pushed opacity multiplier, if any. */
    void pop_opacity() {
        if (!opacities_.empty()) {
            opacities_.pop_back();
        }
    }

    /** Returns the combined opacity of the current shape, independent of layer opacity. */
    float opacity() const { return opacities_.empty() ? 1.0f : opacities_.back(); }

    /** Applies another transform until popped. Text and images still use pixels at the canvas scale. */
    void push_transform(const aqr::transform& next) {
        detail::require(
            std::isfinite(next.a) && std::isfinite(next.b) && std::isfinite(next.c) && std::isfinite(next.d) && std::isfinite(next.e) && std::isfinite(next.f),
            "A transform must be finite."
        );
        transforms_.push_back(current_transform() * next);
    }

    /** Removes the most recently pushed transform, if any. */
    void pop_transform() {
        if (!transforms_.empty()) {
            transforms_.pop_back();
        }
    }

    /** Returns the combined transform currently applied to drawing. */
    aqr::transform current_transform() const { return transforms_.empty() ? aqr::transform{} : transforms_.back(); }

    /**
        Applies scale() times factor until pop_scale. Coordinates use units divided by factor. Text
        and images use the new scale. Existing clips and transforms keep their positions.
    */
    void push_scale(float factor) {
        detail::require(std::isfinite(factor) && factor > 0, "A canvas scale factor must be finite and positive.");
        const aqr::transform enlarge = aqr::transform{}.scale(factor);
        const aqr::transform reduce = aqr::transform{}.scale(1 / factor);
        scales_.push_back({.scale = scale_, .clipped = !clips_.empty()});
        scale_ *= factor;
        transforms_.push_back(reduce * current_transform() * enlarge);

        if (!clips_.empty()) {
            const rect outer = clips_.back();
            clips_.push_back({outer.x / factor, outer.y / factor, outer.width / factor, outer.height / factor});
        }
    }

    /** Restores the scale and transform saved by the most recent `push_scale()`. */
    void pop_scale() {
        if (scales_.empty()) {
            return;
        }

        const auto [scale, clipped] = scales_.back();
        scales_.pop_back();
        scale_ = scale;
        transforms_.pop_back();

        if (clipped) {
            clips_.pop_back();
        }
    }

    /**
        Records content in a layer until pop_layer. Returns its index. set_layer_opacity changes the
        recorded opacity without new draw commands. Layer opacity does not change opacity().
    */
    std::size_t push_layer(float opacity, const aqr::transform& shown = {}) {
        detail::require(std::isfinite(opacity), "Opacity must be finite.");
        const std::size_t index = layers_.size();
        layers_.push_back({.parent = current_layer(), .opacity = std::clamp(opacity, 0.0f, 1.0f), .shown = shown, .outer = device_transform()});
        layer_stack_.push_back(index);
        return index;
    }

    /** Ends recording into the current layer. */
    void pop_layer() {
        if (!layer_stack_.empty()) {
            layer_stack_.pop_back();
        }
    }

    /** Changes the opacity of an existing layer in this recording. */
    void set_layer_opacity(std::size_t layer, float opacity) {
        detail::require(layer > 0 && layer < layers_.size(), "The layer must belong to this recording.");
        detail::require(std::isfinite(opacity), "Opacity must be finite.");
        layers_[layer].opacity = std::clamp(opacity, 0.0f, 1.0f);
    }

    /** Transforms layer content in its original coordinates, within the surrounding transforms. */
    void set_layer_transform(std::size_t layer, const aqr::transform& shown) {
        detail::require(layer > 0 && layer < layers_.size(), "The layer must belong to this recording.");
        detail::require(std::isfinite(shown.a) && std::isfinite(shown.b) && std::isfinite(shown.c) && std::isfinite(shown.d) && std::isfinite(shown.e) && std::isfinite(shown.f), "A transform must be finite.");
        layers_[layer].shown = shown;
    }

    /**
        Marks the current layer and its parents as unable to follow layer transforms, as required for
        native surfaces.
    */
    void hold_in_place() {
        for (std::size_t layer = current_layer(); layer != 0; layer = layers_[layer].parent) {
            layers_[layer].holds_in_place = true;
        }
    }

    /** Returns whether the given layer contains content that needs to stay in place. */
    bool holds_in_place(std::size_t layer) const { return layer < layers_.size() && layers_[layer].holds_in_place; }

    /** Returns the resolved transform and opacity of each layer for the renderer. */
    std::vector<layer_parameters> layer_table() const {
        std::vector<layer_parameters> table(layers_.size());
        std::vector<aqr::transform> mapped(layers_.size());

        for (std::size_t index = 1; index < layers_.size(); ++index) {
            const layer_entry& entry = layers_[index];
            mapped[index] = mapped[entry.parent] * device_mapping(entry);
            const aqr::transform& shown = mapped[index];
            table[index] = {
                .axes = {shown.a, shown.b, shown.c, shown.d},
                .offset = {shown.e, shown.f, std::get<2>(table[entry.parent].offset) * entry.opacity, 0},
            };
        }

        return table;
    }

    /** Returns rounded clip records after applying the given layer transforms. */
    std::vector<rounded_clip_parameters> rounded_clip_table(std::span<const layer_parameters> layers) const {
        std::vector<rounded_clip_parameters> result(rounded_clips_.size());

        for (std::size_t index = 1; index < rounded_clips_.size(); ++index) {
            const auto& entry = rounded_clips_[index];
            const auto& layer = layers[entry.layer];
            const aqr::transform outer{layer.axes[0], layer.axes[1], layer.axes[2], layer.axes[3], layer.offset[0], layer.offset[1]};
            auto& into = result[index];
            into.offset[3] = static_cast<float>(entry.parent);

            if (const auto inverse = (outer * entry.mapping).inverse()) {
                into.rect = {entry.bounds.x, entry.bounds.y, entry.bounds.width, entry.bounds.height};
                into.axes = {inverse->a, inverse->b, inverse->c, inverse->d};
                into.offset = {inverse->e, inverse->f, entry.radius, static_cast<float>(entry.parent)};
            }
        }

        return result;
    }

    /** Where a batch's clip is in device pixels with the layers in `table`. */
    std::optional<rect> device_clip(const draw_batch& batch, std::span<const layer_parameters> table) const {
        if (!batch.clip_entry) {
            return std::nullopt;
        }

        std::optional<rect> result;

        for (std::optional<std::size_t> index = batch.clip_entry; index; index = clip_entries_[*index].outer) {
            const clip_entry& entry = clip_entries_[*index];
            const auto& [axes, offset] = table[entry.layer];
            const aqr::transform layer{.a = axes[0], .b = axes[1], .c = axes[2], .d = axes[3], .e = offset[0], .f = offset[1]};
            const rect shown = detail::bounding(layer, {entry.bounds.x * entry.scale, entry.bounds.y * entry.scale, entry.bounds.width * entry.scale, entry.bounds.height * entry.scale});
            result = result ? detail::intersection(*result, shown) : shown;
        }

        return result;
    }

    /** Fills a rounded rectangle using a radius in logical units. */
    void fill_rounded_rect(rect bounds, float radius, color fill) {
        add_rounded_rect(bounds, radius, 0, fill);
    }

    /** Fills a circle at the given center and radius. */
    void fill_circle(aqr::point center, float radius, color fill) {
        fill_rounded_rect({center.x - radius, center.y - radius, radius * 2, radius * 2}, radius, fill);
    }

    /** Strokes the inside of a rounded rectangle. A nonpositive width draws nothing. */
    void stroke_rounded_rect(rect bounds, float radius, float width, color stroke) {
        if (!(width > 0)) {
            return;
        }

        add_rounded_rect(bounds, radius, width, stroke);
    }

    /** Strokes a rounded rectangle, supporting a one-device-pixel hairline. */
    void stroke_rounded_rect(rect bounds, float radius, border_width width, color stroke) {
        detail::require(std::isfinite(width.logical()) && width.logical() >= 0, "Border width must be finite and nonnegative.");

        if (width.is_hairline()) {
            add_shape(bounds, radius, -1, stroke, {}, detail::kind_rounded_rect, 0);
        } else {
            stroke_rounded_rect(bounds, radius, width.logical(), stroke);
        }
    }

    /** Draws a straight stroke between two points. */
    void draw_line(point from, point to, float width, color stroke) {
        const float radius = width * scale_ / 2;
        const point a{from.x * scale_, from.y * scale_};
        const point b{to.x * scale_, to.y * scale_};
        const float left = std::min(a.x, b.x) - radius;
        const float top = std::min(a.y, b.y) - radius;
        add_instance({
            .rect = {left, top, std::abs(a.x - b.x) + radius * 2, std::abs(a.y - b.y) + radius * 2},
            .data = {a.x, a.y, b.x, b.y},
            .color = {stroke.r, stroke.g, stroke.b, stroke.a},
            .shape = {radius, 0, detail::kind_segment, 0},
        });
    }

    /** Angles use radians clockwise from the top. */
    void stroke_arc(point center, float radius, float start, float sweep, float width, color stroke) {
        detail::require(std::isfinite(start) && std::isfinite(sweep), "Arc angles must be finite.");

        if (sweep < 0) {
            start += sweep;
            sweep = -sweep;
        }

        const float half_width = width * scale_ / 2;
        const float ring = radius * scale_;
        const point middle{center.x * scale_, center.y * scale_};
        const float reach = ring + half_width;
        add_instance({
            .rect = {middle.x - reach, middle.y - reach, reach * 2, reach * 2},
            .data = {middle.x, middle.y, start + sweep / 2, std::min(sweep / 2, std::numbers::pi_v<float>)},
            .color = {stroke.r, stroke.g, stroke.b, stroke.a},
            .shape = {half_width, 0, detail::kind_arc, ring},
        });
    }

    /** Interpolates premultiplied colors. Transparent endpoints add no color. */
    void fill_gradient(rect bounds, float radius, color start, color end, gradient_direction direction) {
        add_shape(bounds, radius, 0, start, {end.r, end.g, end.b, end.a}, detail::kind_gradient, direction == gradient_direction::vertical ? 1.0f : 0.0f);
    }

    /** Fills a rectangle with a full hue cycle along the chosen axis. */
    void fill_hue_spectrum(rect bounds, float radius, gradient_direction direction, float alpha = 1) {
        add_shape(bounds, radius, 0, color{0, 0, 0, alpha}, {}, detail::kind_hue, direction == gradient_direction::vertical ? 1.0f : 0.0f);
    }

    /** Fills a rectangle with saturation across the width and value across the height, at the given hue. */
    void fill_saturation_value(rect bounds, float radius, float hue, float alpha = 1) {
        add_shape(bounds, radius, 0, color{0, 0, 0, alpha}, {hue - std::floor(hue), 0, 0, 0}, detail::kind_saturation_value, 0);
    }

    /** Fills a rounded rectangle with alternating colors in square cells of positive size. */
    void fill_checkerboard(rect bounds, float radius, float cell, color first, color second) {
        detail::require(std::isfinite(cell) && cell > 0, "A checkerboard's cells must have a positive size.");
        add_shape(bounds, radius, 0, first, {second.r, second.g, second.b, second.a}, detail::kind_checker, std::max(cell * scale_, 1.0f));
    }

    /** Shape text at the canvas scale before drawing it. */
    void draw_text(point origin, const shaped_text& text, color fill) {
        draw_glyphs(origin, text, [&](std::uint32_t) { return fill; });
    }

    /** Draws shaped text with byte-range color overrides. Later ranges take precedence. */
    void draw_text(point origin, const shaped_text& text, color fill, std::span<const text_color> ranges) {
        draw_glyphs(origin, text, [&](std::uint32_t cluster) {
            for (const text_color& range : ranges | std::views::reverse) {
                if (cluster >= range.start && cluster < range.end) {
                    return range.fill;
                }
            }

            return fill;
        });
    }

    /** Draws an image into a logical destination rectangle using the supplied paint options. */
    void draw_image(rect destination, const image& source, const image_paint& paint = {}) {
        if (source.empty()) {
            return;
        }

        if (add_image(destination, source.width(), source.height(), paint, 0)) {
            std::get<3>(instances_.back().shape) = static_cast<float>(image_index(source));
        }
    }

    /** Draws the frame the image shows now. Later updates need a new recording. */
    void draw_external(rect destination, const external_image& source, const image_paint& paint = {}) {
        auto frame = detail::current_frame(source);

        if (!frame) {
            return;
        }

        if (add_image(destination, frame->width, frame->height, paint, detail::image_external)) {
            std::get<3>(instances_.back().shape) = static_cast<float>(external_index(std::move(frame)));
        }
    }

    /** Fills a path with the given brush and rule. Open contours are filled as if closed. */
    void fill_path(const path& shape, const brush& fill, fill_rule rule = fill_rule::nonzero) {
        if (opacity() <= 0) {
            return;
        }

        const aqr::transform device = device_transform();
        add_path(detail::flatten(shape, device, detail::flatness), fill, rule, device);
    }

    /** Strokes a path with the given brush, width, caps, joins, and dash pattern. */
    void stroke_path(const path& shape, const stroke_style& style, const brush& stroke) {
        detail::require(std::isfinite(style.width) && style.width >= 0, "A stroke's width must be finite and not negative.");
        detail::require(std::isfinite(style.miter_limit) && style.miter_limit >= 1, "A miter limit must be at least 1.");
        detail::require(std::isfinite(style.dash_offset) && std::ranges::all_of(style.dashes, [](float length) { return std::isfinite(length) && length >= 0; }), "Dash lengths must be finite and not negative.");
        const aqr::transform device = device_transform();
        const float stretch = detail::largest_scale(device);

        if (opacity() <= 0 || !(style.width > 0) || !(stretch > 0)) {
            return;
        }

        const float tolerance = detail::flatness / stretch;
        auto lines = detail::flatten(shape, {}, tolerance);

        if (!style.dashes.empty()) {
            lines = detail::dash(lines, style.dashes, style.dash_offset);
        }

        auto outline = detail::stroke_outline(lines, style, tolerance);

        for (detail::contour& part : outline) {
            for (point& corner : part.points) {
                corner = device.apply(corner);
            }
        }

        add_path(outline, stroke, fill_rule::nonzero, device);
    }

    /**
        Draws the document's paths, clipped to the destination. colorize replaces
        each color and keeps its alpha, as for images.
    */
    void draw_svg(rect destination, const svg_document& document, std::optional<color> colorize = std::nullopt) {
        if (document.empty() || !(destination.width > 0) || !(destination.height > 0) || !visible(destination)) {
            return;
        }

        const aqr::size natural = document.size();
        push_clip(destination);
        push_transform(aqr::transform{}.translate(destination.x, destination.y).scale(destination.width / natural.width, destination.height / natural.height));

        for (const svg_shape& shape : document.shapes()) {
            if (shape.fill) {
                fill_path(shape.outline, tinted(*shape.fill, colorize), shape.rule);
            }

            if (shape.stroke) {
                stroke_path(shape.outline, shape.stroke_style, tinted(*shape.stroke, colorize));
            }
        }

        pop_transform();
        pop_clip();
    }

    /** Returns the recorded frame's background color. */
    color clear_color() const { return clear_; }
    /** Borrows the draw instances in recording order. */
    std::span<const draw_instance> instances() const { return instances_; }
    /** Borrows the batches that group instances by clip. */
    std::span<const draw_batch> batches() const { return batches_; }
    /** Borrows the raster images referenced by recorded instances. */
    std::span<const image> images() const { return images_; }
    std::span<const std::shared_ptr<const detail::external_frame>> externals() const { return externals_; }
    /** Path edges as device-pixel end points, and gradients, which path instances index. */
    std::span<const std::array<float, 4>> path_data() const { return path_data_; }
    /** Returns the glyph atlas used by this recording. */
    glyph_atlas& atlas() const { return *atlas_; }

private:
    friend struct detail::canvas_access;

    void draw_glyphs(point origin, const shaped_text& text, const auto& fill_of) {
        // Font hinting assumes whole pixel positions.
        const float pen_x = std::round(origin.x * scale_);
        const float pen_y = std::round(origin.y * scale_);

        for (const shaped_run& run : text.runs) {
            for (const shaped_glyph& glyph : run.glyphs) {
                const auto entry = atlas_->find(run.font, glyph.id, run.pixel_size);

                if (!entry || entry->width == 0 || entry->height == 0) {
                    continue;
                }

                const auto width = static_cast<float>(entry->width);
                const auto height = static_cast<float>(entry->height);
                const point pen{std::round(pen_x + glyph.x), std::round(pen_y + glyph.y)};
                const color fill = fill_of(glyph.cluster);
                const std::size_t index = instances_.size();
                add_instance({
                    .rect = {pen.x + static_cast<float>(entry->left), pen.y - static_cast<float>(entry->top), width, height},
                    .data = {static_cast<float>(entry->x), static_cast<float>(entry->y), width, height},
                    .color = {fill.r, fill.g, fill.b, fill.a},
                    .shape = {0, 0, detail::kind_glyph, 0},
                });

                if (current_layer() != 0 && instances_.size() != index) {
                    layer_glyphs_.push_back({index, run.font, glyph.id, run.pixel_size, pen});
                }
            }
        }
    }

    void add_instance(draw_instance instance) {
        if (const aqr::transform shown = current_transform(); shown != aqr::transform{}) {
            instance.axes = {shown.a, shown.b, shown.c, shown.d};
            instance.offset = {shown.e * scale_, shown.f * scale_, 0, 0};
        }

        record(instance);
    }

    void record(draw_instance instance) {
        const float faded = opacity();

        if (faded <= 0) {
            return;
        }

        std::get<3>(instance.color) *= faded;
        const float kind = std::get<2>(instance.shape);

        if (kind == detail::kind_gradient || kind == detail::kind_checker) {
            std::get<3>(instance.data) *= faded;
        }

        std::optional<rect> clip;
        std::optional<std::size_t> entry;

        if (!clips_.empty()) {
            if (clip_entries_[clip_stack_.back()].empty) {
                return;
            }

            const rect current = clips_.back();
            clip = rect{current.x * scale_, current.y * scale_, current.width * scale_, current.height * scale_};
            entry = clip_stack_.back();
        }

        const auto same_clip = [this](const draw_batch& batch, const std::optional<rect>& recorded, std::optional<std::size_t> other) {
            if (batch.clip.has_value() != recorded.has_value() || batch.clip_entry.has_value() != other.has_value()) {
                return false;
            }

            if (!recorded) {
                return true;
            }

            const auto& [left, right] = std::pair{*batch.clip, *recorded};
            return left.x == right.x && left.y == right.y && left.width == right.width && left.height == right.height &&
                   same_entry(*batch.clip_entry, *other);
        };

        if (batches_.empty() || !same_clip(batches_.back(), clip, entry)) {
            batches_.push_back({.first_instance = instances_.size(), .instance_count = 0, .clip = clip, .clip_entry = entry});
        }

        std::get<2>(instance.offset) = static_cast<float>(current_layer());
        std::get<3>(instance.offset) = clip_stack_.empty() ? 0 : static_cast<float>(clip_entries_[clip_stack_.back()].rounded);
        instances_.push_back(instance);
        ++batches_.back().instance_count;
    }

    aqr::transform device_transform() const { return aqr::transform{.a = scale_, .d = scale_} * current_transform(); }

    static brush tinted(brush shown, std::optional<color> colorize) {
        if (!colorize) {
            return shown;
        }

        const auto recolor = [&](color& value) { value = {colorize->r, colorize->g, colorize->b, value.a * colorize->a}; };

        if (auto* solid = std::get_if<color>(&shown)) {
            recolor(*solid);
        } else {
            for (gradient_stop& stop : std::get<gradient>(shown).stops) {
                recolor(stop.fill);
            }
        }

        return shown;
    }

    struct path_paint {
        color shown;
        unsigned flags = 0;
        std::size_t record = 0;
        std::size_t stops = 0;
    };

    path_paint add_paint(const brush& fill, const aqr::transform& device) {
        if (const auto* solid = std::get_if<color>(&fill)) {
            return {.shown = *solid};
        }

        const auto& shading = std::get<gradient>(fill);
        detail::require(!shading.stops.empty(), "A gradient needs at least one stop.");
        detail::require(std::ranges::all_of(shading.stops, [](const gradient_stop& stop) { return std::isfinite(stop.offset); }), "Gradient offsets must be finite.");
        const auto unit = (device * shading.placement).inverse();

        if (!unit || shading.stops.size() == 1) {
            return {.shown = shading.stops.back().fill};
        }

        const std::size_t record = path_data_.size();
        const float spread = static_cast<float>(std::to_underlying(shading.spread));
        path_data_.push_back({unit->a, unit->c, unit->e, shading.shape == gradient_shape::radial ? 1.0f : 0.0f});
        path_data_.push_back({unit->b, unit->d, unit->f, spread});
        float previous = 0;

        for (std::size_t index = 0; index < shading.stops.size(); ++index) {
            if (index % 4 == 0) {
                path_data_.push_back({});
            }

            previous = std::max(previous, std::clamp(shading.stops[index].offset, 0.0f, 1.0f));
            path_data_.back()[index % 4] = previous;
        }

        for (const gradient_stop& stop : shading.stops) {
            const color stop_color = stop.fill;
            path_data_.push_back({stop_color.r * stop_color.a, stop_color.g * stop_color.a, stop_color.b * stop_color.a, stop_color.a});
        }

        return {.shown = {1, 1, 1, 1}, .flags = detail::path_gradient, .record = record, .stops = shading.stops.size()};
    }

    void add_path(std::span<const detail::contour> contours, const brush& fill, fill_rule rule, const aqr::transform& device) {
        std::vector<std::array<float, 4>> edges;

        for (const detail::contour& part : contours) {
            const std::size_t count = part.points.size();

            for (std::size_t index = 0; count > 1 && index < count; ++index) {
                const point from = part.points[index];
                const point to = part.points[(index + 1) % count];

                if (from.y != to.y) {
                    edges.push_back({from.x, from.y, to.x, to.y});
                }
            }
        }

        if (edges.empty()) {
            return;
        }

        float top = std::numeric_limits<float>::infinity();
        float bottom = -top;

        for (const auto& edge : edges) {
            top = std::min({top, edge[1], edge[3]});
            bottom = std::max({bottom, edge[1], edge[3]});
        }

        top = std::floor(top);
        bottom = std::ceil(bottom);

        if (const auto shown = clip()) {
            top = std::max(top, std::floor(shown->y * scale_));
            bottom = std::min(bottom, std::ceil((shown->y + shown->height) * scale_));
        }

        if (!(bottom > top)) {
            return;
        }

        path_paint paint = add_paint(fill, device);

        if (rule == fill_rule::even_odd) {
            paint.flags |= detail::path_even_odd;
        }

        const auto band_height = static_cast<float>(detail::path_band_height);
        const auto band_count = static_cast<std::size_t>(std::ceil((bottom - top) / band_height));
        std::vector<std::vector<std::uint32_t>> bands(band_count);

        for (std::size_t index = 0; index < edges.size(); ++index) {
            const auto& edge = edges[index];
            const float first = std::floor((std::min(edge[1], edge[3]) - top) / band_height);
            const float last = std::ceil((std::max(edge[1], edge[3]) - top) / band_height) - 1;

            for (float band = std::max(first, 0.0f); band <= std::min(last, static_cast<float>(band_count) - 1); ++band) {
                bands[static_cast<std::size_t>(band)].push_back(static_cast<std::uint32_t>(index));
            }
        }

        for (std::size_t band = 0; band < band_count; ++band) {
            const float from = top + static_cast<float>(band) * band_height;
            add_band(edges, bands[band], from, std::min(from + band_height, bottom), paint);
        }
    }

    void add_band(std::span<const std::array<float, 4>> edges, std::span<const std::uint32_t> crossing, float top, float bottom, const path_paint& paint) {
        if (crossing.empty()) {
            return;
        }

        if (crossing.size() > detail::path_band_edges && bottom - top > 1) {
            const float middle = std::floor((top + bottom) / 2);

            for (const auto& [from, to] : {std::pair{top, middle}, std::pair{middle, bottom}}) {
                std::vector<std::uint32_t> half;

                for (const std::uint32_t index : crossing) {
                    const auto& edge = edges[index];

                    if (std::max(edge[1], edge[3]) > from && std::min(edge[1], edge[3]) < to) {
                        half.push_back(index);
                    }
                }

                add_band(edges, half, from, to, paint);
            }

            return;
        }

        float left = std::numeric_limits<float>::infinity();
        float right = -left;

        for (const std::uint32_t index : crossing) {
            const auto& edge = edges[index];

            for (const float row : {top, bottom}) {
                const float t = std::clamp((row - edge[1]) / (edge[3] - edge[1]), 0.0f, 1.0f);
                const float x = edge[0] + (edge[2] - edge[0]) * t;
                left = std::min(left, x);
                right = std::max(right, x);
            }
        }

        left = std::floor(left);
        right = std::ceil(right);

        if (const auto shown = clip()) {
            left = std::max(left, std::floor(shown->x * scale_));
            right = std::min(right, std::ceil((shown->x + shown->width) * scale_));
        }

        if (!(right > left)) {
            return;
        }

        const std::size_t first = path_data_.size();

        for (const std::uint32_t index : crossing) {
            path_data_.push_back(edges[index]);
        }

        const color shown = paint.shown;
        record({
            .rect = {left, top, right - left, bottom - top},
            .data = {static_cast<float>(paint.record), static_cast<float>(paint.stops), 0, 0},
            .color = {shown.r, shown.g, shown.b, shown.a},
            .shape = {static_cast<float>(first), static_cast<float>(crossing.size()), detail::kind_path, static_cast<float>(paint.flags)},
        });
    }

    bool add_image(rect destination, int pixel_width, int pixel_height, const image_paint& paint, unsigned flags) {
        const auto width = static_cast<float>(pixel_width);
        const auto height = static_cast<float>(pixel_height);
        const rect part = paint.source.value_or(rect{0, 0, width, height});
        detail::require(part.x >= 0 && part.y >= 0 && part.width > 0 && part.height > 0 && part.x + part.width <= width && part.y + part.height <= height, "An image's source rectangle must be inside the image.");

        const float left = std::round(destination.x * scale_);
        const float top = std::round(destination.y * scale_);
        const float right = std::round((destination.x + destination.width) * scale_);
        const float bottom = std::round((destination.y + destination.height) * scale_);

        if (right <= left || bottom <= top) {
            return false;
        }

        if (paint.colorize) {
            flags |= detail::image_colorize;
        }

        if (paint.sampling == image_sampling::nearest) {
            flags |= detail::image_nearest;
        }

        const color tint = paint.colorize.value_or(color{1, 1, 1, 1});
        const float largest_radius = std::min(right - left, bottom - top) / 2;
        const std::size_t recorded = instances_.size();
        add_instance({
            .rect = {left, top, right - left, bottom - top},
            .data = {part.x / width, part.y / height, part.width / width, part.height / height},
            .color = {tint.r, tint.g, tint.b, tint.a},
            .shape = {std::min(paint.corner_radius * scale_, largest_radius), static_cast<float>(flags), detail::kind_image, 0},
        });
        return instances_.size() > recorded;
    }

    void add_rounded_rect(rect bounds, float radius, float stroke_width, color fill) {
        add_shape(bounds, radius, stroke_width * scale_, fill, {}, detail::kind_rounded_rect, 0);
    }

    void add_shape(rect bounds, float radius, float stroke, color fill, std::array<float, 4> data, float kind, float last) {
        const float left = std::round(bounds.x * scale_);
        const float top = std::round(bounds.y * scale_);
        const float right = std::round((bounds.x + bounds.width) * scale_);
        const float bottom = std::round((bounds.y + bounds.height) * scale_);
        const float largest_radius = std::min(right - left, bottom - top) / 2;
        add_instance({
            .rect = {left, top, right - left, bottom - top},
            .data = data,
            .color = {fill.r, fill.g, fill.b, fill.a},
            .shape = {std::min(radius * scale_, largest_radius), stroke, kind, last},
        });
    }

    rect transformed(rect bounds) const { return detail::bounding(current_transform(), bounds); }

    bool visible(rect bounds) const {
        if (opacity() <= 0) {
            return false;
        }

        if (!clip_stack_.empty() && clip_entries_[clip_stack_.back()].empty) {
            return false;
        }

        const auto clip = layer_clip();

        if (!clip) {
            return true;
        }

        bounds = transformed(bounds);
        return bounds.x < clip->x + clip->width && clip->x < bounds.x + bounds.width && bounds.y < clip->y + clip->height && clip->y < bounds.y + bounds.height;
    }

    std::size_t current_layer() const { return layer_stack_.empty() ? 0 : layer_stack_.back(); }

    std::optional<rect> layer_clip() const {
        if (clip_stack_.empty()) {
            return std::nullopt;
        }

        const clip_entry& top = clip_entries_[clip_stack_.back()];
        return top.layer == current_layer() ? std::optional(top.bounds) : std::nullopt;
    }

    bool same_entry(std::size_t left, std::size_t right) const {
        for (std::optional<std::size_t> first = left, second = right; first || second;
             first = clip_entries_[*first].outer, second = clip_entries_[*second].outer) {
            if (!first || !second) {
                return false;
            }

            if (*first == *second) {
                return true;
            }

            const clip_entry& a = clip_entries_[*first];
            const clip_entry& b = clip_entries_[*second];

            if (a.layer != b.layer || a.scale != b.scale || a.rounded != b.rounded || a.bounds.x != b.bounds.x || a.bounds.y != b.bounds.y || a.bounds.width != b.bounds.width || a.bounds.height != b.bounds.height) {
                return false;
            }
        }

        return true;
    }

    static aqr::transform device_mapping(const auto& entry) {
        if (entry.shown == aqr::transform{}) {
            return {};
        }

        const auto inverse = entry.outer.inverse();
        return inverse ? entry.outer * entry.shown * *inverse : aqr::transform{};
    }

    std::size_t image_index(const image& source) {
        const auto [found, added] = image_indices_.try_emplace(source.state().get(), images_.size());

        if (added) {
            images_.push_back(source);
        }

        return found->second;
    }

    std::size_t external_index(std::shared_ptr<const detail::external_frame> frame) {
        if (const auto found = std::ranges::find(externals_, frame); found != externals_.end()) {
            return static_cast<std::size_t>(found - externals_.begin());
        }

        externals_.push_back(std::move(frame));
        return externals_.size() - 1;
    }

    glyph_atlas* atlas_;
    float scale_;
    color clear_;
    std::vector<draw_instance> instances_;
    std::vector<draw_batch> batches_;
    std::vector<rect> clips_;
    std::vector<float> opacities_;
    std::vector<aqr::transform> transforms_;

    struct scale_entry {
        float scale = 1;
        bool clipped = false;
    };

    std::vector<scale_entry> scales_;

    struct layer_entry {
        std::size_t parent = 0;
        float opacity = 1;
        aqr::transform shown;
        aqr::transform outer;
        bool holds_in_place = false;
    };

    struct clip_entry {
        rect bounds;
        std::size_t layer = 0;
        std::optional<std::size_t> outer{};
        bool empty = false;
        float scale = 1;
        std::size_t rounded = 0;
    };

    struct rounded_clip_entry {
        rect bounds;
        float radius = 0;
        std::size_t parent = 0;
        std::size_t layer = 0;
        aqr::transform mapping;
    };

    std::vector<rounded_clip_entry> rounded_clips_;

    std::vector<clip_entry> clip_entries_;
    std::vector<std::size_t> clip_stack_;

    std::vector<layer_entry> layers_{1};
    std::vector<std::size_t> layer_stack_;

    struct layer_glyph {
        std::size_t index;
        font face;
        std::uint32_t id;
        float pixel_size;
        point pen;
    };

    std::vector<layer_glyph> layer_glyphs_;
    std::vector<image> images_;
    std::vector<std::shared_ptr<const detail::external_frame>> externals_;
    std::vector<std::array<float, 4>> path_data_;
    std::unordered_map<const detail::image_pixels*, std::size_t> image_indices_;
};

namespace detail {

constexpr atlas_style magnified_atlas_style{.initial_size = 256, .max_size = 2048};

struct magnified_glyph {
    std::size_t index;
    draw_instance instance;
};

struct canvas_access {
    static std::optional<rect> atlas_dirty(const glyph_atlas& atlas) { return atlas.dirty_; }

    static void magnify_glyphs(const canvas& frame, std::span<const layer_parameters> layers, glyph_atlas& atlas, std::vector<magnified_glyph>& glyphs) {
        glyphs.clear();

        if (frame.layer_glyphs_.empty()) {
            return;
        }

        constexpr float unit_tolerance = 1.001f;
        const auto mapping = [](const layer_parameters& layer) { return transform{layer.axes[0], layer.axes[1], layer.axes[2], layer.axes[3]}; };
        const bool magnified = std::ranges::any_of(layers, [&](const layer_parameters& layer) {
            return layer.offset[2] > 0 && largest_scale(mapping(layer)) > unit_tolerance;
        });

        if (!magnified) {
            return;
        }

        constexpr std::array densities{1.5f, 2.f, 3.f, 4.f};

        for (const auto& glyph : frame.layer_glyphs_) {
            const draw_instance& original = frame.instances_[glyph.index];
            const auto& layer = layers[static_cast<std::size_t>(original.offset[2])];
            const transform outer = mapping(layer);
            const float outer_scale = largest_scale(outer);

            if (layer.offset[2] <= 0 || !(outer_scale > unit_tolerance)) {
                continue;
            }

            const transform local{original.axes[0], original.axes[1], original.axes[2], original.axes[3]};
            const float scale = local == transform{} ? outer_scale : largest_scale(outer * local);

            if (!(scale > unit_tolerance)) {
                continue;
            }

            const auto lower = std::ranges::lower_bound(densities, scale / unit_tolerance);
            const auto end = lower == densities.end() ? lower : lower + 1;

            for (const float density : std::ranges::subrange(densities.begin(), end) | std::views::reverse) {
                const float pixel_size = glyph.pixel_size * density;

                if (!(pixel_size <= magnified_atlas_style.max_size)) {
                    continue;
                }

                const auto entry = atlas.find(glyph.face, glyph.id, pixel_size);

                if (!entry || entry->width == 0 || entry->height == 0 || (entry->width <= original.data[2] && entry->height <= original.data[3])) {
                    continue;
                }

                const auto width = static_cast<float>(entry->width);
                const auto height = static_cast<float>(entry->height);
                draw_instance instance = original;
                instance.rect = {glyph.pen.x + entry->left / density, glyph.pen.y - entry->top / density, width / density, height / density};
                instance.data = {static_cast<float>(entry->x), static_cast<float>(entry->y), width, height};
                glyphs.push_back({glyph.index, instance});
                break;
            }
        }
    }
};

}

}
