export module aqr.image:content;

import std;
import :pixels;
import :svg;

namespace aqr {

/** Raster or SVG content that a widget or canvas can draw. */
export using image_content = std::variant<image, svg_document>;

/** Compares shared content identity. Raster images must also have the same scale. */
export bool same_content(const image_content& left, const image_content& right) {
    if (left.index() != right.index()) {
        return false;
    }

    if (const auto* shown = std::get_if<image>(&left)) {
        const auto& other = std::get<image>(right);
        return shown->state() == other.state() && shown->scale() == other.scale();
    }

    return std::get<svg_document>(left).state() == std::get<svg_document>(right).state();
}

/** Returns whether the image or SVG document contains no drawable content. */
export bool content_empty(const image_content& shown) {
    return std::visit([](const auto& value) { return value.empty(); }, shown);
}

}
