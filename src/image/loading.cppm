export module aqr.image:loading;

import std;
import aqr.core;
import :pixels;
import :decode;
import :svg;

namespace aqr {

/** The result of a background load. Empty is pending, and a completed load contains either the value or an error. */
export template <class T>
using load_result = std::optional<std::expected<T, std::string>>;

namespace detail {

export template <class T>
struct load_state {
    signal<load_result<T>> result{std::nullopt};
    std::shared_ptr<const bool> wanted = std::make_shared<const bool>(true);
};

}

/**
    Loads a file on a background thread. Copies share the load. Equal file paths and options share a
    load while a copy exists. Use only on the UI thread.
*/
export template <class T>
class loading {
public:
    /** Empty until the load finishes, then the value or an error. Reading it in an effect tracks it. */
    const load_result<T>& operator()() const { return state_->result(); }

    /** Returns an empty value until the load finishes or if it fails. */
    T value_or_empty() const {
        const auto& result = (*this)();
        return result && *result ? **result : T{};
    }

    bool operator==(const loading&) const = default;

    explicit loading(std::shared_ptr<detail::load_state<T>> state) : state_(std::move(state)) {}

private:
    std::shared_ptr<detail::load_state<T>> state_;
};

/** Starts a raster image load on the UI thread. Completion is delivered by the UI event loop. */
export loading<image> load_image_async(const std::filesystem::path& path, const decode_options& options = {});

/** Starts an SVG load on the UI thread. Observe the returned handle for the parsed document or an error. */
export loading<svg_document> load_svg_async(const std::filesystem::path& path);

/** Starts an animated image load on the UI thread. Observe the returned handle for its frames or an error. */
export loading<animated_image> load_animation_async(const std::filesystem::path& path, const decode_options& options = {});

namespace detail {

export void decode_image_async(std::vector<std::byte> bytes, move_only_function<void(std::expected<image, std::string>)> on_decoded);

}

}
