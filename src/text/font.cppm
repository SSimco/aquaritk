export module aqr.text:font;

import std;

namespace aqr {

namespace detail {
export struct font_state;
}

/** Glyph rows run from top to bottom and use 8-bit coverage. */
export struct glyph_bitmap {
    int width = 0;
    int height = 0;
    /** Offsets run from the pen to the left edge and upward to the top edge. */
    int left = 0;
    int top = 0;
    std::vector<std::uint8_t> coverage;
};

/** Weights use the OpenType scale, from 1 to 1000. */
export struct font_weight {
    int value = 400;

    static const font_weight thin;
    static const font_weight extra_light;
    static const font_weight light;
    static const font_weight normal;
    static const font_weight medium;
    static const font_weight semi_bold;
    static const font_weight bold;
    static const font_weight extra_bold;
    static const font_weight black;

    auto operator<=>(const font_weight&) const = default;
};

inline constexpr font_weight font_weight::thin{100};
inline constexpr font_weight font_weight::extra_light{200};
inline constexpr font_weight font_weight::light{300};
inline constexpr font_weight font_weight::normal{400};
inline constexpr font_weight font_weight::medium{500};
inline constexpr font_weight font_weight::semi_bold{600};
inline constexpr font_weight font_weight::bold{700};
inline constexpr font_weight font_weight::extra_bold{800};
inline constexpr font_weight font_weight::black{900};

/**
    The family may be a list or a Fontconfig pattern. The weight and slant here replace any it names.
    A face that lacks the weight or slant is emboldened or slanted.
*/
export struct font_description {
    std::string family;
    font_weight weight = font_weight::normal;
    bool italic = false;

    auto operator<=>(const font_description&) const = default;
};

/** A font and its fallback faces for shaping and rasterizing text. Use it only on the UI thread. */
export class font {
public:
    /** Finds a font using the requested family, weight, and slant, or returns an error. */
    static std::expected<font, std::string> find(const font_description& description);
    /** Finds a font by family using the default weight and slant. */
    static std::expected<font, std::string> find(const std::string& family);

    /** Rasterizes a glyph ID at the requested device pixel size, returning coverage and bearings. */
    std::expected<glyph_bitmap, std::string> rasterize(std::uint32_t glyph, float pixel_size) const;

    detail::font_state& state() const { return *state_; }

private:
    friend struct detail::font_state;

    explicit font(std::shared_ptr<detail::font_state> state) : state_(std::move(state)) {}

    std::shared_ptr<detail::font_state> state_;
};

}
