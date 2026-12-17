module aqr.text:font_selection;

import std;
import :font;

namespace aqr::detail {

class font_coverage {
public:
    virtual ~font_coverage() = default;
    virtual bool contains(char32_t value) const = 0;
};

struct font_synthesis {
    bool embolden = false;
    float slant = 0;

    auto operator<=>(const font_synthesis&) const = default;
};

struct font_source {
    std::string file;
    int index = 0;
    std::shared_ptr<const font_coverage> coverage;
    font_weight weight;
    font_synthesis synthesis;
};

struct font_selection {
    font_source primary;
    std::vector<font_source> fallbacks;
};

std::expected<font_selection, std::string> select_fonts(const font_description& description);

}
