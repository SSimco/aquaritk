export module aqr.layout:box;

import aqr.core;

namespace aqr {

/** Space on the four sides of a box. Start and end swap sides in a right-to-left layout. */
export struct insets {
    float start = 0;
    float top = 0;
    float end = 0;
    float bottom = 0;

    bool operator==(const insets&) const = default;

    /** Uses the same inset on all four sides. */
    static constexpr insets uniform(float value) {
        return {value, value, value, value};
    }

    /** Uses one inset for start and end and another for top and bottom. */
    static constexpr insets horizontal_vertical(float horizontal, float vertical) {
        return {horizontal, vertical, horizontal, vertical};
    }

    /** Uses the inset on start and end, leaving top and bottom zero. */
    static constexpr insets horizontal(float value) {
        return {value, 0, value, 0};
    }

    /** Uses the inset on top and bottom, leaving start and end zero. */
    static constexpr insets vertical(float value) {
        return {0, value, 0, value};
    }
};

/** Adds the horizontal and vertical insets to the content size. */
export constexpr size grown_by(size content, const insets& by) {
    return {content.width + by.start + by.end, content.height + by.top + by.bottom};
}

/** Moves the outer rectangle's edges inward by the insets, resolving start and end in the given direction. */
export constexpr rect shrunk_by(rect outer, const insets& by, layout_direction direction) {
    const float left = direction == layout_direction::left_to_right ? by.start : by.end;
    return {outer.x + left, outer.y + by.top, outer.width - by.start - by.end, outer.height - by.top - by.bottom};
}

/** Reflects a rectangle across the vertical center line of an area. */
export constexpr rect mirrored(rect place, rect area) {
    return {area.x + area.x + area.width - place.x - place.width, place.y, place.width, place.height};
}

/** Mirrors a rectangle placed for a left-to-right layout when the layout runs right to left. */
export constexpr rect directed(rect place, rect area, layout_direction direction) {
    return direction == layout_direction::left_to_right ? place : mirrored(place, area);
}

}
