export module aqr.core:utf8;

import std;

namespace aqr::detail {

export bool valid_utf8(std::string_view text) {
    for (std::size_t index = 0; index < text.size();) {
        const auto lead = static_cast<unsigned char>(text[index]);
        std::size_t length = 0;
        char32_t value = 0;

        if (lead < 0x80) {
            ++index;
            continue;
        }

        if (lead >= 0xc2 && lead <= 0xdf) {
            length = 2;
            value = lead & 0x1f;
        } else if (lead >= 0xe0 && lead <= 0xef) {
            length = 3;
            value = lead & 0x0f;
        } else if (lead >= 0xf0 && lead <= 0xf4) {
            length = 4;
            value = lead & 0x07;
        } else {
            return false;
        }

        if (text.size() - index < length) {
            return false;
        }

        for (std::size_t offset = 1; offset < length; ++offset) {
            const auto next = static_cast<unsigned char>(text[index + offset]);

            if ((next & 0xc0) != 0x80) {
                return false;
            }

            value = (value << 6) | (next & 0x3f);
        }

        const char32_t smallest = length == 3 ? 0x800 : length == 4 ? 0x10000
                                                                    : 0x80;

        if (value < smallest || value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff)) {
            return false;
        }

        index += length;
    }

    return true;
}

}
