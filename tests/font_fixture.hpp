#pragma once

inline aqr::font test_font() {
    auto face = aqr::font::find("sans-serif");

    if (!face) {
        SKIP("No font: " << face.error());
    }

    return std::move(*face);
}
