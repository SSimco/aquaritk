export module aqr.layout:place;

import std;
import aqr.core;
import :flex;

namespace aqr {

/** A stack's content size and the child's position, passed to explicit placement functions. */
export struct placement {
    aqr::size parent;
    float x = 0;
    float y = 0;
};

/** A share of the available size expressed as a percentage, with 100 representing the full size. */
export struct percent {
    float value = 0;
};

/**
    Places a child in one axis using explicit position or length when supplied, and alignment and constraints otherwise.
*/
export span place_in(
    const axis_constraints& item, std::optional<float> position, std::optional<float> length, cross_alignment alignment, float available
) {
    if (!position) {
        if (length) {
            const axis_constraints fixed{.min = *length, .preferred = *length, .max = *length};
            return arrange_across(fixed, alignment == cross_alignment::stretch ? cross_alignment::start : alignment, available);
        }

        return arrange_across(item, alignment, available);
    }

    if (length) {
        return {*position, *length};
    }

    return {*position, alignment == cross_alignment::stretch ? clamp_to(item, available - *position) : bounded_preferred(item)};
}

}
