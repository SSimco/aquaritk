export module aqr.image:pixels;

import std;
import aqr.core;

namespace aqr {

namespace detail {

export struct image_pixels {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;
};

}

/**
    Stores immutable, shared pixels as premultiplied 8-bit RGBA, with rows from top to bottom. Images
    support construction on any thread.
*/
export class image {
public:
    /** Creates an image with no pixel data. */
    image() = default;

    /** Creates an image from RGBA pixels with straight alpha. Provide four bytes per pixel in row order. */
    static image from_rgba(int width, int height, std::vector<std::uint8_t> rgba) {
        check_size(width, height, rgba.size());

        for (std::size_t i = 0; i < rgba.size(); i += 4) {
            const unsigned alpha = rgba[i + 3];

            for (std::size_t channel = 0; channel < 3; ++channel) {
                rgba[i + channel] = static_cast<std::uint8_t>((rgba[i + channel] * alpha + 127) / 255);
            }
        }

        return image(width, height, std::move(rgba));
    }

    /** Creates an image from premultiplied RGBA pixels. Color channels must not exceed alpha. */
    static image from_premultiplied_rgba(int width, int height, std::vector<std::uint8_t> rgba) {
        check_size(width, height, rgba.size());
        return image(width, height, std::move(rgba));
    }

    /** Returns a copy at the given density, such as 2 for a 2x asset. The density must be positive and finite. */
    image with_scale(float pixels_per_unit) const {
        detail::require(std::isfinite(pixels_per_unit) && pixels_per_unit > 0, "An image's scale must be positive.");
        auto result = *this;
        result.scale_ = pixels_per_unit;
        return result;
    }

    /** Returns whether the image has no pixels. */
    bool empty() const { return !pixels_; }
    /** Returns the width in pixels, or zero for an empty image. */
    int width() const { return pixels_ ? pixels_->width : 0; }
    /** Returns the height in pixels, or zero for an empty image. */
    int height() const { return pixels_ ? pixels_->height : 0; }
    /** Returns the number of image pixels per logical unit. */
    float scale() const { return scale_; }

    /** Returns the image size in logical units at its current scale. */
    aqr::size size() const {
        return {static_cast<float>(width()) / scale_, static_cast<float>(height()) / scale_};
    }

    /** Borrows the premultiplied RGBA pixels. Keep a copy of the image alive while using the view. */
    std::span<const std::uint8_t> rgba() const {
        if (!pixels_) {
            return {};
        }

        return pixels_->rgba;
    }

    const std::shared_ptr<const detail::image_pixels>& state() const { return pixels_; }

private:
    image(int width, int height, std::vector<std::uint8_t> rgba)
        : pixels_(std::make_shared<const detail::image_pixels>(width, height, std::move(rgba))) {}

    static void check_size(int width, int height, std::size_t bytes) {
        detail::require(width > 0 && height > 0, "An image needs a positive width and height.");
        const auto pixels = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
        detail::require(bytes / 4 == pixels && bytes % 4 == 0, "An image needs 4 bytes for each pixel.");
    }

    std::shared_ptr<const detail::image_pixels> pixels_;
    float scale_ = 1;
};

/** One frame of an animation, composited with the frames before it. */
export struct animation_frame {
    image picture;
    std::chrono::milliseconds duration{};
};

namespace detail {

struct animation_frames {
    std::vector<animation_frame> frames;
    int plays = 0;
};
}

/**
    Holds the frames of an animated image, all of one size, which copies share. Animated images
    support construction on any thread.
*/
export class animated_image {
public:
    /** Creates an animation with no frames. */
    animated_image() = default;

    /**
        Creates an animation from at least one frame. All frames need the same size and scale.
        Use positive durations for a multi-frame animation. A play count of zero repeats it indefinitely.
    */
    static animated_image from_frames(std::vector<animation_frame> frames, int plays = 0) {
        detail::require(!frames.empty(), "An animated image needs a frame.");
        detail::require(plays >= 0, "An animated image can't play a negative number of times.");
        const image& first = frames.front().picture;

        for (const auto& frame : frames) {
            detail::require(!frame.picture.empty(), "An animated image's frames need pixels.");
            detail::require(
                frame.picture.width() == first.width() && frame.picture.height() == first.height() && frame.picture.scale() == first.scale(),
                "An animated image's frames need one size and scale."
            );
            detail::require(frames.size() == 1 || frame.duration > std::chrono::milliseconds::zero(), "An animated image's frames need positive durations.");
        }

        animated_image result;
        result.frames_ = std::make_shared<const detail::animation_frames>(std::move(frames), plays);
        return result;
    }

    /** Returns whether the animation has no frames. */
    bool empty() const { return !frames_; }

    /** Borrows the frames in playback order. Keep a copy of the animation alive while using the view. */
    std::span<const animation_frame> frames() const {
        if (!frames_) {
            return {};
        }

        return frames_->frames;
    }

    /** Returns the number of times the frames play. Zero means continuous playback for a nonempty animation. */
    int plays() const { return frames_ ? frames_->plays : 0; }
    /** Returns the frame width in pixels, or zero for an empty animation. */
    int width() const { return frames_ ? frames_->frames.front().picture.width() : 0; }
    /** Returns the frame height in pixels, or zero for an empty animation. */
    int height() const { return frames_ ? frames_->frames.front().picture.height() : 0; }
    /** Returns the frame size in logical units. */
    aqr::size size() const { return frames_ ? frames_->frames.front().picture.size() : aqr::size{}; }

    const std::shared_ptr<const detail::animation_frames>& state() const { return frames_; }

private:
    std::shared_ptr<const detail::animation_frames> frames_;
};
}
