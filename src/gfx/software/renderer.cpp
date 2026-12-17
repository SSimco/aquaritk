module;

#if defined(__linux__)
#include <cerrno>
#include <linux/dma-buf.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#endif

module aqr.gfx;

import std;
import :backend;
import :software_kernels;

namespace aqr::detail {

void software_force_scalar(bool enabled) { use_scalar_kernels(enabled); }

void software_compose(std::span<std::uint8_t> destination, std::span<const float> source, bool bgra, bool scalar) {
    compose_with_kernels(destination, source, bgra, scalar);
}

namespace {

using rgba = std::array<float, 4>;
float saturate(float value) { return std::clamp(value, 0.0f, 1.0f); }
float fraction(float value) { return value - std::floor(value); }
rgba premultiply(rgba value) {
    for (int channel = 0; channel < 3; ++channel) {
        value[channel] *= value[3];
    }

    return value;
}
rgba multiply(rgba value, float factor) {
    for (float& channel : value) {
        channel *= factor;
    }

    return value;
}
rgba mix(rgba from, rgba to, float amount) {
    for (int channel = 0; channel < 4; ++channel) {
        from[channel] += (to[channel] - from[channel]) * amount;
    }

    return from;
}
rgba hue(float value) {
    return {saturate(std::abs(fraction(value + 1) * 6 - 3) - 1), saturate(std::abs(fraction(value + 2.0f / 3) * 6 - 3) - 1), saturate(std::abs(fraction(value + 1.0f / 3) * 6 - 3) - 1), 1};
}
float integral(float value) { return value <= 0 ? 0 : value < 1 ? value * value / 2
                                                                : value - 0.5f; }

float path_area(const canvas& frame, const draw_instance& instance, float x, float y) {
    x = std::floor(x);
    y = std::floor(y);
    float area = 0;
    const auto first = static_cast<std::size_t>(instance.shape[0]);
    const auto count = static_cast<std::size_t>(instance.shape[1]);

    for (const auto& edge : frame.path_data().subspan(first, count)) {
        const float top = std::max(std::min(edge[1], edge[3]) - y, 0.0f);
        const float bottom = std::min(std::max(edge[1], edge[3]) - y, 1.0f);

        if (bottom <= top) {
            continue;
        }

        const float slope = (edge[2] - edge[0]) / (edge[3] - edge[1]);
        const float a = edge[0] - x + (top - edge[1] + y) * slope;
        const float b = edge[0] - x + (bottom - edge[1] + y) * slope;
        const float run = b - a;
        const float left = std::abs(run) > 1e-4f ? (integral(b) - integral(a)) / run : saturate((a + b) / 2);
        area += (edge[3] > edge[1] ? 1 : -1) * (bottom - top) * (1 - left);
    }

    return area;
}
float path_cover(float area, unsigned flags) {
    return flags & path_even_odd ? std::abs(area - 2 * std::round(area / 2)) : std::min(std::abs(area), 1.0f);
}
rgba path_paint(const canvas& frame, const draw_instance& instance, float x, float y) {
    const auto data = frame.path_data();
    const auto record = static_cast<std::size_t>(instance.data[0]);
    const auto count = static_cast<std::size_t>(instance.data[1]);
    const auto to_x = data[record];
    const auto to_y = data[record + 1];
    const float u = to_x[0] * x + to_x[1] * y + to_x[2];
    const float v = to_y[0] * x + to_y[1] * y + to_y[2];
    float t = to_x[3] == 1 ? std::hypot(u, v) : u;
    t = to_y[3] == 2 ? fraction(t) : to_y[3] == 1 ? 1 - std::abs(fraction(t / 2) * 2 - 1)
                                                  : saturate(t);
    const auto offsets = record + 2;
    const auto colors = offsets + (count + 3) / 4;
    const auto offset = [&](std::size_t index) { return data[offsets + index / 4][index % 4]; };

    if (t <= offset(0)) {
        return data[colors];
    }

    for (std::size_t index = 1; index < count; ++index) {
        const float end = offset(index);

        if (t <= end) {
            const float start = offset(index - 1);
            return mix(data[colors + index - 1], data[colors + index], end > start ? (t - start) / (end - start) : 1);
        }
    }

    return data[colors + count - 1];
}
float rounded_distance(const draw_instance& instance, float x, float y) {
    const float radius = instance.shape[0];
    const float qx = std::abs(x - instance.rect[0] - instance.rect[2] / 2) - instance.rect[2] / 2 + radius;
    const float qy = std::abs(y - instance.rect[1] - instance.rect[3] / 2) - instance.rect[3] / 2 + radius;
    return std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f) - radius;
}
struct texels {
    std::span<const std::uint8_t> pixels;
    int width = 0;
    int height = 0;
    int channels = 4;
    std::size_t stride = static_cast<std::size_t>(width) * channels;
    pixel_format format = pixel_format::rgba8_premultiplied;
};

rgba sample(const texels& source, float x, float y, bool nearest) {
    const auto texel = [&](float column, float row) {
        const int ix = static_cast<int>(std::clamp(column, 0.0f, static_cast<float>(source.width - 1)));
        const int iy = static_cast<int>(std::clamp(row, 0.0f, static_cast<float>(source.height - 1)));
        const auto* at = source.pixels.data() + static_cast<std::size_t>(iy) * source.stride + static_cast<std::size_t>(ix) * source.channels;

        if (source.channels == 1) {
            return rgba{0, 0, 0, at[0] / 255.0f};
        }

        switch (source.format) {
        case pixel_format::rgba8_premultiplied:
            return rgba{at[0] / 255.0f, at[1] / 255.0f, at[2] / 255.0f, at[3] / 255.0f};
        case pixel_format::bgra8_premultiplied:
            return rgba{at[2] / 255.0f, at[1] / 255.0f, at[0] / 255.0f, at[3] / 255.0f};
        case pixel_format::bgrx8:
            return rgba{at[2] / 255.0f, at[1] / 255.0f, at[0] / 255.0f, 1};
        case pixel_format::rgbx8:
            break;
        }

        return rgba{at[0] / 255.0f, at[1] / 255.0f, at[2] / 255.0f, 1};
    };

    if (nearest) {
        return texel(std::floor(x), std::floor(y));
    }

    x -= 0.5f;
    y -= 0.5f;
    const float left = std::floor(x), top = std::floor(y);
    return mix(mix(texel(left, top), texel(left + 1, top), x - left), mix(texel(left, top + 1), texel(left + 1, top + 1), x - left), y - top);
}

struct prepared {
    const draw_instance* instance;
    aqr::transform inverse;
    float scale;
    float opacity;
    int left, top, right, bottom;
    bool upright;
    bool magnified;
};

class dmabuf_mapping {
public:
    explicit dmabuf_mapping(const external_frame& source) {
#if defined(__linux__)
        if (source.modifier != drm_mod_linear || source.planes.size() != 1) {
            return;
        }

        const dmabuf_plane& plane = source.planes.front();
        size_ = static_cast<std::size_t>(plane.offset) + static_cast<std::size_t>(plane.stride) * static_cast<std::size_t>(source.height);
        void* mapped = mmap(nullptr, size_, PROT_READ, MAP_SHARED, plane.fd, 0);

        if (mapped == MAP_FAILED) {
            return;
        }

        fd_ = plane.fd;
        data_ = static_cast<const std::uint8_t*>(mapped);
        sync(DMA_BUF_SYNC_START);
        pixels_ = {.pixels = std::span(data_ + plane.offset, size_ - plane.offset), .width = source.width, .height = source.height, .stride = plane.stride, .format = source.format};
#else
        std::ignore = source;
#endif
    }

    dmabuf_mapping(dmabuf_mapping&& other) noexcept
        : fd_(std::exchange(other.fd_, -1)), data_(std::exchange(other.data_, nullptr)), size_(other.size_), pixels_(other.pixels_) {}
    dmabuf_mapping& operator=(dmabuf_mapping&&) = delete;

    ~dmabuf_mapping() {
#if defined(__linux__)
        if (data_) {
            sync(DMA_BUF_SYNC_END);
            munmap(const_cast<std::uint8_t*>(data_), size_);
        }
#endif
    }

    const std::optional<texels>& pixels() const { return pixels_; }

private:
#if defined(__linux__)
    void sync(std::uint64_t phase) const {
        dma_buf_sync request = {.flags = phase | DMA_BUF_SYNC_READ};

        while (ioctl(fd_, DMA_BUF_IOCTL_SYNC, &request) != 0 && errno == EINTR) {
        }
    }
#endif

    int fd_ = -1;
    const std::uint8_t* data_ = nullptr;
    std::size_t size_ = 0;
    std::optional<texels> pixels_;
};

rgba shade(const canvas& frame, const glyph_atlas& magnified_atlas, std::span<const std::optional<texels>> externals, const prepared& item, float kind, float x, float y, float path_coverage = -1) {
    const auto& instance = *item.instance;
    const float ax = saturate((x - instance.rect[0]) / instance.rect[2]);
    const float ay = saturate((y - instance.rect[1]) / instance.rect[3]);

    if (kind == kind_path) {
        const auto flags = static_cast<unsigned>(instance.shape[3]);
        const float coverage = path_coverage >= 0 ? path_coverage : path_cover(path_area(frame, instance, x, y), flags);
        const auto fill = flags & path_gradient ? multiply(path_paint(frame, instance, x, y), instance.color[3]) : premultiply(instance.color);
        return multiply(fill, coverage * item.opacity);
    }

    if (kind == kind_image) {
        const auto flags = static_cast<unsigned>(instance.shape[1]);
        const auto index = static_cast<std::size_t>(instance.shape[3]);
        texels source;

        if (flags & image_external) {
            if (!externals[index]) {
                return {};
            }

            source = *externals[index];
        } else {
            const auto& image = frame.images()[index];
            source = {.pixels = image.rgba(), .width = image.width(), .height = image.height()};
        }

        auto texel = sample(source, (instance.data[0] + ax * instance.data[2]) * source.width, (instance.data[1] + ay * instance.data[3]) * source.height, flags & image_nearest);

        if (flags & image_colorize) {
            texel = multiply({instance.color[0], instance.color[1], instance.color[2], 1}, texel[3]);
        }

        return multiply(texel, instance.color[3] * saturate(0.5f - rounded_distance(instance, x, y) * item.scale) * item.opacity);
    }

    float coverage = 0;

    if (kind == kind_glyph) {
        const auto& atlas = item.magnified ? magnified_atlas : frame.atlas();
        coverage = sample({.pixels = atlas.pixels(), .width = atlas.size(), .height = atlas.size(), .channels = 1, .stride = static_cast<std::size_t>(atlas.size())}, instance.data[0] + ax * instance.data[2], instance.data[1] + ay * instance.data[3], false)[3];
    } else {
        float distance = 0;

        if (kind == kind_segment) {
            const float dx = instance.data[2] - instance.data[0], dy = instance.data[3] - instance.data[1];
            const float squared = dx * dx + dy * dy;
            const float t = squared > 0 ? saturate(((x - instance.data[0]) * dx + (y - instance.data[1]) * dy) / squared) : 0;
            distance = std::hypot(x - instance.data[0] - dx * t, y - instance.data[1] - dy * t) - instance.shape[0];
        } else if (kind == kind_arc) {
            const float dx = x - instance.data[0], dy = y - instance.data[1];
            const float a = std::sin(instance.data[2]), b = -std::cos(instance.data[2]);
            const float fx = std::abs(dx * -b + dy * a), fy = dx * a + dy * b;
            const float ex = std::sin(instance.data[3]), ey = std::cos(instance.data[3]);
            distance = (ey * fx > ex * fy ? std::hypot(fx - ex * instance.shape[3], fy - ey * instance.shape[3]) : std::abs(std::hypot(dx, dy) - instance.shape[3])) - instance.shape[0];
        } else {
            distance = rounded_distance(instance, x, y);
        }

        if (kind == kind_rounded_rect && instance.shape[1] < 0) {
            const rect bounds{instance.rect[0], instance.rect[1], instance.rect[2], instance.rect[3]};
            distance = rounded_device_distance(bounds, instance.shape[0], {x, y}, item.inverse);
            coverage = saturate(0.5f - (std::abs(distance + 0.5f) - 0.5f));
        } else {
            if (instance.shape[1] > 0) {
                distance = std::abs(distance + instance.shape[1] / 2) - instance.shape[1] / 2;
            }

            coverage = saturate(0.5f - distance * item.scale);
        }
    }

    rgba fill = premultiply(instance.color);
    const float t = instance.shape[3] == 1 ? ay : ax;

    if (kind == kind_gradient) {
        fill = mix(fill, premultiply(instance.data), t);
    } else if (kind == kind_hue) {
        fill = multiply(hue(t), instance.color[3]);
    } else if (kind == kind_saturation_value) {
        fill = multiply(mix({1, 1, 1, 1}, hue(instance.data[0]), ax), instance.color[3]);

        for (int c = 0; c < 3; ++c) {
            fill[c] *= 1 - ay;
        }
    } else if (kind == kind_checker) {
        const float cell = std::floor((x - instance.rect[0]) / instance.shape[3]) + std::floor((y - instance.rect[1]) / instance.shape[3]);
        fill = premultiply(std::fmod(cell, 2) == 0 ? instance.color : instance.data);
    }

    return multiply(fill, coverage * item.opacity);
}

class software_renderer final : public renderer_backend {
public:
    explicit software_renderer(unsigned threads) : thread_count_(threads ? threads : std::max(1u, std::min(4u, std::thread::hardware_concurrency()))), composite_(software_compositor()) {}
    ~software_renderer() override {
        {
            std::lock_guard lock(mutex_);
            stopping_ = true;
        }
        ready_.notify_all();

        for (auto& worker : workers_) {
            worker.join();
        }
    }
    std::expected<pixel_image, std::string> render_to_image(const canvas& frame, int width, int height) override {
        pixel_image result{width, height, std::vector<std::uint8_t>(static_cast<std::size_t>(width) * height * 4)};
        rasterize(frame, {width, height, static_cast<std::size_t>(width) * 4, result.rgba, false}, false);
        return result;
    }
    std::expected<std::unique_ptr<presentation_backend>, std::string> create_surface(const native_surface&, surface_alpha) override;

    render_timings timings() const override { return timings_; }

    std::vector<dmabuf_format> dmabuf_formats() const override {
#if defined(__linux__)
        return {{drm_argb8888, drm_mod_linear}, {drm_xrgb8888, drm_mod_linear}, {drm_abgr8888, drm_mod_linear}, { drm_xbgr8888,
                                                                                                                  drm_mod_linear }};
#else
        return {};
#endif
    }

    void rasterize(const canvas& frame, software_buffer target, bool transparent) {
        const auto started = std::chrono::steady_clock::now();
        std::vector<dmabuf_mapping> mappings;
        externals_.clear();

        for (const auto& external : frame.externals()) {
            if (external->planes.empty()) {
                const auto bytes = std::span(reinterpret_cast<const std::uint8_t*>(external->pixels.data()), external->pixels.size());
                externals_.push_back(texels{.pixels = bytes, .width = external->width, .height = external->height, .stride = external->stride, .format = external->format});
            } else {
                externals_.push_back(mappings.emplace_back(*external).pixels());
            }
        }

        auto& items = prepared_;
        items.clear();
        const auto layers = frame.layer_table();
        canvas_access::magnify_glyphs(frame, layers, magnified_atlas_, magnified_glyphs_);
        const auto instances = frame.instances();
        auto glyph = magnified_glyphs_.begin();
        const int bands = (target.height + band_height - 1) / band_height;
        bins_.resize(bands);

        for (auto& bin : bins_) {
            bin.clear();
        }

        std::size_t estimated_pixel_visits = static_cast<std::size_t>(target.width) * target.height;
        const auto bound = [](float value, int maximum, bool upper) { return static_cast<int>(std::clamp(upper ? std::ceil(value) : std::floor(value), 0.0f, static_cast<float>(maximum))); };

        for (const auto& batch : frame.batches()) {
            const auto clip = frame.device_clip(batch, layers);

            for (std::size_t index = batch.first_instance; index < batch.first_instance + batch.instance_count; ++index) {
                const bool magnified = glyph != magnified_glyphs_.end() && glyph->index == index;
                const auto& instance = magnified ? (glyph++)->instance : instances[index];
                const auto& layer = layers[static_cast<std::size_t>(instance.offset[2])];
                const aqr::transform outer{layer.axes[0], layer.axes[1], layer.axes[2], layer.axes[3], layer.offset[0], layer.offset[1]};
                const aqr::transform local{instance.axes[0], instance.axes[1], instance.axes[2], instance.axes[3], instance.offset[0], instance.offset[1]};
                const auto mapping = outer * local;
                const auto inverse = mapping.inverse();
                const float scale = std::sqrt(std::abs(mapping.a * mapping.d - mapping.b * mapping.c));

                if (!inverse || !(scale > 0) || layer.offset[2] <= 0 || instance.rect[2] <= 0 || instance.rect[3] <= 0) {
                    continue;
                }

                const bool exact = instance.shape[2] == kind_glyph || instance.shape[2] == kind_path;
                const bool hairline = instance.shape[2] == kind_rounded_rect && instance.shape[1] < 0;
                const float margin = exact ? 0 : hairline ? std::max({1.0f, std::hypot(inverse->a, inverse->c), std::hypot(inverse->b, inverse->d)})
                                                          : std::max(1.0f, 1 / std::max(scale, 1e-6f));
                auto bounds = bounding(mapping, {instance.rect[0] - margin, instance.rect[1] - margin, instance.rect[2] + 2 * margin, instance.rect[3] + 2 * margin});

                if (!std::isfinite(bounds.x) || !std::isfinite(bounds.y) || !std::isfinite(bounds.width) || !std::isfinite(bounds.height)) {
                    continue;
                }

                int left = bound(bounds.x, target.width, false), top = bound(bounds.y, target.height, false);
                int right = bound(bounds.x + bounds.width, target.width, true), bottom = bound(bounds.y + bounds.height, target.height, true);

                if (clip) {
                    left = std::max(left, bound(clip->x, target.width, false));
                    top = std::max(top, bound(clip->y, target.height, false));
                    right = std::min(right, bound(clip->x + clip->width, target.width, true));
                    bottom = std::min(bottom, bound(clip->y + clip->height, target.height, true));
                }

                if (right <= left || bottom <= top) {
                    continue;
                }

                const std::size_t item_index = items.size();
                items.push_back({&instance, *inverse, scale, layer.offset[2], left, top, right, bottom, mapping.a == 1 && mapping.d == 1 && mapping.b == 0 && mapping.c == 0, magnified});

                for (int band = top / band_height; band <= (bottom - 1) / band_height; ++band) {
                    bins_[band].push_back(item_index);
                }

                estimated_pixel_visits += static_cast<std::size_t>(right - left) * (bottom - top);
            }
        }

        const auto rounded_clips = frame.rounded_clip_table(layers);
        const auto clip_coverage = [&](std::size_t index, point position) {
            float coverage = 1;

            while (index != 0) {
                const auto& clip = rounded_clips[index];

                if (clip.rect[2] <= 0 || clip.rect[3] <= 0) {
                    return 0.0f;
                }

                const aqr::transform inverse{clip.axes[0], clip.axes[1], clip.axes[2], clip.axes[3], clip.offset[0], clip.offset[1]};
                const rect bounds{clip.rect[0], clip.rect[1], clip.rect[2], clip.rect[3]};
                const float distance = rounded_device_distance(bounds, clip.offset[2], inverse.apply(position), inverse);
                coverage = std::min(coverage, saturate(0.5f - distance));
                index = static_cast<std::size_t>(clip.offset[3]);
            }

            return coverage;
        };
        const color clear = frame.clear_color();
        const float alpha = transparent ? clear.a : 1;
        const rgba background{clear.r * alpha, clear.g * alpha, clear.b * alpha, alpha};
        const auto draw_band = [&](int band, std::vector<float>& pixels, std::vector<float>& coverage) {
            const int first = band * band_height, last = std::min(first + band_height, target.height);
            pixels.resize(static_cast<std::size_t>(target.width) * 4);

            for (int x = 0; x < target.width; ++x) {
                std::copy(background.begin(), background.end(), pixels.begin() + x * 4);
            }

            for (int y = first; y < last; ++y) {
                auto* destination = target.pixels.data() + target.stride * y;
                std::fill_n(destination, static_cast<std::size_t>(target.width) * 4, std::uint8_t{0});
                composite_(destination, pixels.data(), target.width, target.bgra);
            }

            for (const auto index : bins_[band]) {
                const auto& item = items[index];
                const auto& instance = *item.instance;
                const int kind = static_cast<int>(instance.shape[2]);

                if (kind == kind_rounded_rect && instance.offset[3] == 0 && item.upright && instance.shape[0] == 0 && instance.shape[1] == 0 && instance.color[3] * item.opacity == 1 && std::floor(item.inverse.e) == item.inverse.e && std::floor(item.inverse.f) == item.inverse.f) {
                    const int left = std::max(item.left, static_cast<int>(std::clamp(instance.rect[0] - item.inverse.e, 0.0f, static_cast<float>(target.width))));
                    const int right = std::min(item.right, static_cast<int>(std::clamp(instance.rect[0] + instance.rect[2] - item.inverse.e, 0.0f, static_cast<float>(target.width))));
                    const int top = std::max({first, item.top, static_cast<int>(std::clamp(instance.rect[1] - item.inverse.f, 0.0f, static_cast<float>(target.height)))});
                    const int bottom = std::min({last, item.bottom, static_cast<int>(std::clamp(instance.rect[1] + instance.rect[3] - item.inverse.f, 0.0f, static_cast<float>(target.height)))});
                    std::array<std::uint8_t, 4> color;

                    for (int channel = 0; channel < 4; ++channel) {
                        color[channel] = static_cast<std::uint8_t>(std::floor(saturate(instance.color[target.bgra && channel < 3 ? 2 - channel : channel]) * 255 + 0.5f));
                    }

                    for (int y = top; y < bottom; ++y) {
                        auto* destination = target.pixels.data() + target.stride * y;

                        for (int x = left; x < right; ++x) {
                            std::copy(color.begin(), color.end(), destination + x * 4);
                        }
                    }

                    continue;
                }

                const auto rows = [&](float draw_kind) {
                    const bool path = draw_kind == kind_path && item.upright;
                    const bool exact = draw_kind == kind_glyph || draw_kind == kind_path;
                    const bool hairline = draw_kind == kind_rounded_rect && instance.shape[1] < 0;
                    const float margin = exact ? 0 : hairline ? std::max({1.0f, std::hypot(item.inverse.a, item.inverse.c), std::hypot(item.inverse.b, item.inverse.d)})
                                                              : std::max(1.0f, 1 / std::max(item.scale, 1e-6f));

                    for (int y = std::max(first, item.top); y < std::min(last, item.bottom); ++y) {
                        if (path) {
                            path_row(frame, item, y, coverage);
                        }

                        for (int x = item.left; x < item.right; ++x) {
                            const auto point = item.inverse.apply({x + 0.5f, y + 0.5f});
                            rgba shown{};

                            if (point.x >= instance.rect[0] - margin && point.y >= instance.rect[1] - margin && point.x < instance.rect[0] + instance.rect[2] + margin && point.y < instance.rect[1] + instance.rect[3] + margin) {
                                shown = shade(frame, magnified_atlas_, externals_, item, draw_kind, point.x, point.y, path ? coverage[x - item.left] : -1);

                                if (instance.offset[3] != 0) {
                                    shown = multiply(shown, clip_coverage(static_cast<std::size_t>(instance.offset[3]), {x + 0.5f, y + 0.5f}));
                                }
                            }

                            std::copy(shown.begin(), shown.end(), pixels.begin() + static_cast<std::ptrdiff_t>(x - item.left) * 4);
                        }

                        composite_(target.pixels.data() + target.stride * y + static_cast<std::size_t>(item.left) * 4, pixels.data(), item.right - item.left, target.bgra);
                    }
                };
                rows(static_cast<float>(kind));
            }
        };
        const auto prepared_at = std::chrono::steady_clock::now();
        std::atomic<int> next{0};
        const auto execute = [&](std::vector<float>& pixels, std::vector<float>& coverage) { for (int band = next.fetch_add(1); band < bands; band = next.fetch_add(1)) { draw_band(band, pixels, coverage); } };

        if (estimated_pixel_visits >= minimum_parallel_pixel_visits && bands >= minimum_parallel_bands && thread_count_ > 1) {
            start_workers();
            {
                std::lock_guard lock(mutex_);
                job_ = execute;
                pending_ = workers_.size();
                ++generation_;
            }
            ready_.notify_all();
            execute(pixels_, coverage_);
            std::unique_lock lock(mutex_);
            done_.wait(lock, [&] { return pending_ == 0; });
            job_ = {};
        } else {
            execute(pixels_, coverage_);
        }

        const auto finished = std::chrono::steady_clock::now();
        timings_ = {std::chrono::duration<double, std::milli>(prepared_at - started).count(), std::chrono::duration<double, std::milli>(finished - prepared_at).count()};
    }

private:
    static void path_row(const canvas& frame, const prepared& item, int y, std::vector<float>& coverage) {
        const auto& instance = *item.instance;
        const int count = item.right - item.left;
        coverage.assign(static_cast<std::size_t>(count) + 1, 0);
        const float row = std::floor(item.inverse.apply({0, y + 0.5f}).y);
        const float first_x = std::floor(item.inverse.apply({item.left + 0.5f, y + 0.5f}).x);

        for (const auto& edge : frame.path_data().subspan(static_cast<std::size_t>(instance.shape[0]), static_cast<std::size_t>(instance.shape[1]))) {
            const float top = std::max(std::min(edge[1], edge[3]) - row, 0.0f);
            const float bottom = std::min(std::max(edge[1], edge[3]) - row, 1.0f);

            if (bottom <= top) {
                continue;
            }

            const float slope = (edge[2] - edge[0]) / (edge[3] - edge[1]);
            const float a = edge[0] + (top - edge[1] + row) * slope;
            const float b = edge[0] + (bottom - edge[1] + row) * slope;
            const float weight = (edge[3] > edge[1] ? 1 : -1) * (bottom - top);
            const int start = static_cast<int>(std::clamp(std::floor(std::min(a, b)) - first_x, 0.0f, static_cast<float>(count)));
            const int end = static_cast<int>(std::clamp(std::ceil(std::max(a, b)) - first_x, 0.0f, static_cast<float>(count)));
            float previous = 0;

            for (int x = start; x < end; ++x) {
                const float from = a - first_x - x, to = b - first_x - x;
                const float run = to - from;
                const float value = weight * (1 - (std::abs(run) > 1e-4f ? (integral(to) - integral(from)) / run : saturate((from + to) / 2)));
                coverage[x] += value - previous;
                previous = value;
            }

            coverage[end] += weight - previous;
        }

        float sum = 0;

        for (int x = 0; x < count; ++x) {
            sum += coverage[x];
            coverage[x] = path_cover(sum, static_cast<unsigned>(instance.shape[3]));
        }
    }
    void start_workers() {
        if (!workers_.empty()) {
            return;
        }

        for (unsigned index = 1; index < thread_count_; ++index) {
            workers_.emplace_back([this] {
                std::vector<float> pixels, coverage;
                std::size_t seen = 0;
                std::unique_lock lock(mutex_);

                for (;;) {
                    ready_.wait(lock, [&] { return stopping_ || generation_ != seen; });

                    if (stopping_) {
                        return;
                    }

                    seen = generation_;
                    auto job = job_;
                    lock.unlock();
                    job(pixels, coverage);
                    lock.lock();

                    if (--pending_ == 0) {
                        done_.notify_one();
                    }
                }
            });
        }
    }
    static constexpr int band_height = 32;
    static constexpr std::size_t minimum_parallel_pixel_visits = 512 * 512;
    static constexpr int minimum_parallel_bands = 4;
    render_timings timings_;
    unsigned thread_count_;
    composite_span composite_;
    glyph_atlas magnified_atlas_{magnified_atlas_style};
    std::vector<magnified_glyph> magnified_glyphs_;
    std::vector<prepared> prepared_;
    std::vector<std::optional<texels>> externals_;
    std::vector<std::vector<std::size_t>> bins_;
    std::vector<float> pixels_, coverage_;
    std::vector<std::thread> workers_;
    std::mutex mutex_;
    std::condition_variable ready_, done_;
    bool stopping_ = false;
    std::size_t generation_ = 0, pending_ = 0;
    std::function<void(std::vector<float>&, std::vector<float>&)> job_;
};

class software_presentation final : public presentation_backend {
public:
    software_presentation(software_renderer& renderer, std::unique_ptr<software_surface_backend> native, bool alpha) : renderer_(renderer), native_(std::move(native)), alpha_(alpha) {}
    void on_ready(std::function<void()> handler) override { native_->on_ready(std::move(handler)); }
    std::expected<presentation_result, std::string> present(native_surface& window, const canvas& frame) override {
        const auto size = window.size();
        const float width = size.width * window.scale(), height = size.height * window.scale();

        if (!window.configured() || width <= 0 || height <= 0) {
            return presentation_result::deferred;
        }

        constexpr auto max_dimension = static_cast<float>(std::numeric_limits<int>::max() / 4);

        if (!std::isfinite(width) ||
            !std::isfinite(height) ||
            width > max_dimension ||
            height > max_dimension) {
            return std::unexpected("Surface dimensions are invalid.");
        }

        window.set_buffer_scale(window.scale());
        auto buffer = native_->acquire(
            std::max(1L, std::lround(width)),
            std::max(1L, std::lround(height))
        );

        if (!buffer) {
            return std::unexpected(buffer.error());
        }

        if (!*buffer) {
            return presentation_result::deferred;
        }

        renderer_.rasterize(frame, **buffer, alpha_ && native_->supports_alpha());

        if (auto submitted = native_->submit(); !submitted) {
            return std::unexpected(submitted.error());
        }

        return presentation_result::presented;
    }

private:
    software_renderer& renderer_;
    std::unique_ptr<software_surface_backend> native_;
    bool alpha_;
};

std::expected<std::unique_ptr<presentation_backend>, std::string> software_renderer::create_surface(const native_surface& window, surface_alpha alpha) {
    auto native = window.create_software_surface(alpha == surface_alpha::transparent);

    if (!native) {
        return std::unexpected(native.error());
    }

    return std::make_unique<software_presentation>(*this, *std::move(native), alpha == surface_alpha::transparent);
}

}

std::expected<std::unique_ptr<renderer_backend>, std::string> create_software_renderer(unsigned threads) {
    if (threads > 256) {
        return std::unexpected("The software renderer supports at most 256 threads.");
    }

    return std::make_unique<software_renderer>(threads);
}

}
