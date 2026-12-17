export module aqr.image:svg;

import std;
import aqr.core;
import :pixels;

namespace aqr {

namespace detail {
struct svg_state;
}

/**
    Coordinates use the document's units, with its viewBox applied. Shape opacity
    is part of the brushes.
*/
export struct svg_shape {
    path outline;
    std::optional<brush> fill;
    fill_rule rule = fill_rule::nonzero;
    std::optional<brush> stroke;
    aqr::stroke_style stroke_style;
};

/** Text, filters, masks and `<use>` are unsupported. The document can be used on any thread. */
export class svg_document {
public:
    /** Creates an empty document handle. */
    svg_document() = default;

    /** Parses SVG markup and returns the document or a diagnostic. */
    static std::expected<svg_document, std::string> parse(std::string_view text);

    /** Returns whether the handle has no parsed document. */
    bool empty() const { return !state_; }

    /** Dimensions use logical units. */
    aqr::size size() const { return size_; }

    /** Renders the document as an image at the given positive pixel dimensions. */
    std::expected<image, std::string> rasterize(int width, int height) const;

    /** Borrows the visible shapes in drawing order. Keep a copy of the document alive while using the view. */
    std::span<const svg_shape> shapes() const;

    const std::shared_ptr<detail::svg_state>& state() const { return state_; }

private:
    svg_document(std::shared_ptr<detail::svg_state> state, aqr::size size) : state_(std::move(state)), size_(size) {}

    std::shared_ptr<detail::svg_state> state_;
    aqr::size size_;
};

/** Reads and parses an SVG file, returning an error if it cannot be read or parsed. */
export std::expected<svg_document, std::string> load_svg(const std::filesystem::path& path);

}
