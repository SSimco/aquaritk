export module aqr.widgets:rich_text;

import std;
import aqr.core;
import aqr.a11y;
import aqr.gfx;
import aqr.text;
import :theme;
import :source;
import :widget;
import :icon;

namespace aqr {

/** Settings left empty come from the widget's style. */
export struct span_style {
    /** A family list or Fontconfig pattern, as in `text_style`. */
    std::optional<std::string> family{};
    std::optional<font_weight> weight{};
    std::optional<bool> italic{};
    /** Multiplies the label's text size. */
    std::optional<float> scale{};
    /** Takes the place of a link's colors. */
    std::optional<color> fill{};
    std::optional<color> background{};
    bool underline = false;
    bool strikethrough = false;

    bool operator==(const span_style&) const = default;
};

/** A span setting takes a value, a function, or a signal. */
export template <class Source, class Value>
concept span_source = value_source<Source, Value>;

namespace detail {

struct span_bindings {
    std::function<std::string()> family;
    std::function<font_weight()> weight;
    std::function<bool()> italic;
    std::function<float()> scale;
    std::function<color()> fill;
    std::function<color()> background;
    std::function<bool()> underline;
    std::function<bool()> strikethrough;

    bool empty() const { return !family && !weight && !italic && !scale && !fill && !background && !underline && !strikethrough; }
};

export void require_weight(font_weight value) {
    require(value.value >= 1 && value.value <= 1000, "Font weights run from 1 to 1000.");
}

export void require_scale(float factor) {
    require(std::isfinite(factor) && factor > 0, "A span's scale must be positive.");
}

}

/** An image placed in a text line, with optional dimensions and alternative text. */
export struct inline_image {
    image_content content;
    /** Empty for an icon, which is a square the size of the text, tinted with the span's color. */
    std::optional<aqr::size> size;
    inline_alignment alignment = inline_alignment::center;
    /** Used in the label's accessible name. An empty value marks a decorative image. */
    std::string alternative_text;

    /** Compares shared image content, dimensions, alignment, and alternative text. */
    bool operator==(const inline_image& other) const {
        const auto same_size = [](const aqr::size& left, const aqr::size& right) { return left.width == right.width && left.height == right.height; };
        return same_content(content, other.content) && size.has_value() == other.size.has_value() && (!size || same_size(*size, *other.size)) &&
               alignment == other.alignment && alternative_text == other.alternative_text;
    }
};

namespace detail {

// Unicode treats U+FFFC OBJECT REPLACEMENT CHARACTER as an ideograph for line breaks.
constexpr std::string_view inline_image_text = "\uFFFC";
}

/** A styled span of text, optionally representing a link or an inline image. */
export struct text_span {
    std::string text;
    std::string uri;
    std::function<void()> on_click;
    span_style style;
    std::shared_ptr<const detail::span_bindings> bindings;
    std::optional<inline_image> image;

    /** Returns whether the span has a URI or an activation handler. */
    bool is_link() const { return !uri.empty() || static_cast<bool>(on_click); }

    /** Uses the font's bold weight for the span. */
    text_span bold() const { return weight(font_weight::bold); }

    /** Selects a font family or family list for the span. */
    text_span family(span_source<std::string> auto source) const {
        return with<std::string>(std::move(source), &detail::span_bindings::family, [](span_style& next, std::string value) { next.family = std::move(value); });
    }

    /** Sets the span's weight on the OpenType scale. */
    text_span weight(span_source<font_weight> auto source) const {
        return with<font_weight>(std::move(source), &detail::span_bindings::weight, [](span_style& next, font_weight value) {
            detail::require_weight(value);
            next.weight = value;
        });
    }

    /** Makes italic styling follow a boolean source. */
    text_span italic(span_source<bool> auto source) const {
        return with<bool>(std::move(source), &detail::span_bindings::italic, [](span_style& next, bool value) { next.italic = value; });
    }

    /** Enables italic styling. */
    text_span italic() const { return italic(true); }

    /** Sets a size multiplier relative to the surrounding text. */
    text_span scale(span_source<float> auto source) const {
        return with<float>(std::move(source), &detail::span_bindings::scale, [](span_style& next, float value) {
            detail::require_scale(value);
            next.scale = value;
        });
    }

    /** Sets a fixed text color for the span. */
    text_span fill(color value) const { return fill<color>(value); }

    /** Makes the span's text color follow a value source. */
    template <span_source<color> Source>
    text_span fill(Source source) const {
        return with<color>(std::move(source), &detail::span_bindings::fill, [](span_style& next, color value) { next.fill = value; });
    }

    /** Sets a fixed background color behind the span. */
    text_span background(color value) const { return background<color>(value); }

    /** Makes the span's background color follow a value source. */
    template <span_source<color> Source>
    text_span background(Source source) const {
        return with<color>(std::move(source), &detail::span_bindings::background, [](span_style& next, color value) { next.background = value; });
    }

    /** Controls whether the span draws an underline. */
    text_span underline(span_source<bool> auto source) const {
        return with<bool>(std::move(source), &detail::span_bindings::underline, [](span_style& next, bool value) { next.underline = value; });
    }

    /** Enables underlining. */
    text_span underline() const { return underline(true); }

    /** Controls whether the span draws a strikethrough. */
    text_span strikethrough(span_source<bool> auto source) const {
        return with<bool>(std::move(source), &detail::span_bindings::strikethrough, [](span_style& next, bool value) { next.strikethrough = value; });
    }

    /** Enables strikethrough. */
    text_span strikethrough() const { return strikethrough(true); }

    /** Only inline images have an alignment. */
    text_span alignment(inline_alignment value) const {
        detail::require(image.has_value(), "Only inline images have an alignment.");
        auto result = *this;
        result.image->alignment = value;
        return result;
    }

private:
    template <class Value, class Source, class Assign>
    text_span with(Source source, std::function<Value()> detail::span_bindings::* bound, Assign assign) const {
        auto result = *this;
        auto next = bindings ? std::make_shared<detail::span_bindings>(*bindings) : std::make_shared<detail::span_bindings>();

        if constexpr (value_factory<Source, Value>) {
            (*next).*bound = as_value_factory<Value>(std::move(source));
        } else {
            (*next).*bound = {};
            assign(result.style, static_cast<Value>(std::move(source)));
        }

        result.bindings = next->empty() ? nullptr : std::move(next);
        return result;
    }
};

/** Creates a plain text span ready for optional styling. */
export text_span text(std::string text) {
    return {.text = std::move(text), .uri = {}, .on_click = {}, .style = {}, .bindings = {}, .image = {}};
}

/** Creates a link span that opens a URI on activation. */
export text_span link(std::string text, std::string uri) {
    return {.text = std::move(text), .uri = std::move(uri), .on_click = {}, .style = {}, .bindings = {}, .image = {}};
}

/** Creates a link span that calls the supplied function on activation. */
export text_span link(std::string text, std::function<void()> on_click) {
    return {.text = std::move(text), .uri = {}, .on_click = std::move(on_click), .style = {}, .bindings = {}, .image = {}};
}

/** A square the size of the text, which its `.scale` multiplies, tinted with the span's color. */
export text_span inline_icon(image_content content) {
    auto result = text(std::string(detail::inline_image_text));
    result.image = inline_image{.content = std::move(content), .size = std::nullopt, .alignment = inline_alignment::center, .alternative_text = {}};
    return result;
}

/** Keeps the image's colors, at a size in logical pixels. */
export text_span inline_picture(image_content content, aqr::size size) {
    detail::require(std::isfinite(size.width) && std::isfinite(size.height) && size.width > 0 && size.height > 0, "An inline picture's size must be positive.");
    auto result = text(std::string(detail::inline_image_text));
    result.image = inline_image{.content = std::move(content), .size = size, .alignment = inline_alignment::center, .alternative_text = {}};
    return result;
}

/** An ordered collection of text, link, and inline image spans. */
export class rich_text {
public:
    /** Creates text with no spans. */
    rich_text() = default;

    /** Builds rich text from separate span arguments. */
    template <class... Parts>
        requires(sizeof...(Parts) > 0 && ((std::convertible_to<Parts, std::string> || std::convertible_to<Parts, text_span>) && ...))
    explicit rich_text(Parts&&... parts) {
        (add(std::forward<Parts>(parts)), ...);
    }

    /** Builds rich text from a runtime vector of spans. */
    explicit rich_text(std::vector<text_span> spans) : spans_(std::move(spans)) {}

    /** Returns the ordered spans. */
    const std::vector<text_span>& spans() const { return spans_; }

    /** Returns the plain text of all spans. */
    std::string text() const {
        std::string result;

        for (const text_span& span : spans_) {
            result += span.text;
        }

        return result;
    }

    /**
        Compares span content, styles, and bindings. Callbacks affect equality only when they change whether a span is a link.
    */
    bool operator==(const rich_text& other) const {
        return std::ranges::equal(spans_, other.spans_, [](const text_span& left, const text_span& right) {
            return left.text == right.text && left.uri == right.uri && left.is_link() == right.is_link() && left.style == right.style &&
                   left.bindings == right.bindings && left.image == right.image;
        });
    }

private:
    template <class Part>
    void add(Part&& part) {
        if constexpr (std::convertible_to<Part, text_span>) {
            spans_.push_back(std::forward<Part>(part));
        } else {
            spans_.push_back(aqr::text(std::string(std::forward<Part>(part))));
        }
    }

    std::vector<text_span> spans_;
};

/** A half-open range of UTF-8 byte offsets with one fixed style. */
export struct styled_range {
    std::size_t start = 0;
    std::size_t end = 0;
    span_style style;

    bool operator==(const styled_range&) const = default;
};

/**
    Editable text with fixed styles. Ranges are ordered and do not overlap. Text outside ranges uses
    the widget style. Offsets count UTF-8 bytes.
*/
export struct styled_text {
    std::string text;
    std::vector<styled_range> ranges{};

    bool operator==(const styled_text&) const = default;

    /** Returns the style override at the byte offset, or a default style outside the ranges. */
    span_style style_at(std::size_t offset) const {
        const auto found = std::ranges::find_if(ranges, [&](const styled_range& range) { return offset >= range.start && offset < range.end; });
        return found == ranges.end() ? span_style{} : found->style;
    }

    /** The inserted text takes the given style. */
    void replace(std::size_t start, std::size_t end, std::string_view inserted, const span_style& style) {
        detail::require(start <= end && end <= text.size(), "A replaced range must be inside the text.");
        std::vector<styled_range> next;
        const std::size_t length = inserted.size();

        for (const styled_range& range : covering()) {
            if (range.start < start) {
                next.push_back({range.start, std::min(range.end, start), range.style});
            }

            if (range.end > end) {
                next.push_back({std::max(range.start, end) - end + start + length, range.end - end + start + length, range.style});
            }
        }

        next.push_back({start, start + length, style});
        text.replace(start, end - start, inserted);
        std::ranges::sort(next, {}, &styled_range::start);
        ranges = compact(std::move(next));
    }

    /** Replaces a range with text that keeps its own styles. */
    void replace(std::size_t start, std::size_t end, const styled_text& inserted) {
        replace(start, end, inserted.text, span_style{});

        for (const styled_range& range : inserted.ranges) {
            restyle(start + range.start, start + range.end, [&](span_style& next) { next = range.style; });
        }
    }

    /** Applies `change` to styles in a half-open byte range, including text with default styling. */
    void restyle(std::size_t start, std::size_t end, const std::function<void(span_style&)>& change) {
        detail::require(start <= end && end <= text.size(), "A restyled range must be inside the text.");
        std::vector<styled_range> next;

        for (const styled_range& range : covering()) {
            const std::array cuts{std::clamp(start, range.start, range.end), std::clamp(end, range.start, range.end)};
            std::size_t from = range.start;

            for (const std::size_t cut : cuts) {
                if (cut > from) {
                    next.push_back({from, cut, range.style});
                    from = cut;
                }
            }

            if (range.end > from) {
                next.push_back({from, range.end, range.style});
            }
        }

        for (styled_range& range : next) {
            if (range.start >= start && range.end <= end) {
                detail::invoke_callback(change, range.style);
            }
        }

        ranges = compact(std::move(next));
    }

    /** Copies the half-open byte range, preserving style overrides within it. */
    styled_text slice(std::size_t start, std::size_t end) const {
        detail::require(start <= end && end <= text.size(), "A slice must be inside the text.");
        styled_text result{.text = text.substr(start, end - start), .ranges = {}};

        for (const styled_range& range : ranges) {
            if (range.end > start && range.start < end) {
                result.ranges.push_back({std::max(range.start, start) - start, std::min(range.end, end) - start, range.style});
            }
        }

        return result;
    }

    /** Converts the editable text and its style ranges to spans for display. */
    rich_text to_rich_text() const {
        std::vector<text_span> spans;

        for (const styled_range& range : covering()) {
            text_span span = aqr::text(text.substr(range.start, range.end - range.start));
            span.style = range.style;
            spans.push_back(std::move(span));
        }

        return rich_text(std::move(spans));
    }

private:
    std::vector<styled_range> covering() const {
        std::vector<styled_range> result;
        std::size_t offset = 0;

        for (const styled_range& range : ranges) {
            if (range.start > offset) {
                result.push_back({offset, range.start, {}});
            }

            result.push_back(range);
            offset = range.end;
        }

        if (offset < text.size()) {
            result.push_back({offset, text.size(), {}});
        }

        return result;
    }

    static std::vector<styled_range> compact(std::vector<styled_range> from) {
        std::vector<styled_range> result;

        for (styled_range& range : from) {
            if (range.start == range.end || range.style == span_style{}) {
                continue;
            }

            if (!result.empty() && result.back().end == range.start && result.back().style == range.style) {
                result.back().end = range.end;
            } else {
                result.push_back(std::move(range));
            }
        }

        return result;
    }
};

/** Resolves a span into a text run at the given scale, falling back to the base font. */
export std::optional<text_run> styled_run(const text_style& base, const span_style& span, float scale, std::size_t end) {
    text_style chosen = base;
    chosen.family = span.family.value_or(*base.family);
    chosen.weight = span.weight.value_or(*base.weight);
    chosen.italic = span.italic.value_or(*base.italic);
    auto face = font::find(detail::font_of(chosen));

    if (!face) {
        face = font::find(detail::font_of(base));
    }

    if (!face) {
        return std::nullopt;
    }

    return text_run{.font = *face, .pixel_size = *base.size * scale * span.scale.value_or(1), .end = end, .box = std::nullopt};
}

/** Appends a run or extends the preceding run if font and size match. Inline boxes stay separate. */
export void add_run(std::vector<text_run>& runs, const text_run& run) {
    if (!runs.empty() && !runs.back().box && !run.box && &runs.back().font.state() == &run.font.state() && runs.back().pixel_size == run.pixel_size) {
        runs.back().end = run.end;
    } else {
        runs.push_back(run);
    }
}

namespace detail {

std::string color_attribute(color value) {
    const auto channel = [](float component) { return std::lround(std::clamp(component, 0.0f, 1.0f) * 65535.0f); };
    return std::format("{},{},{}", channel(value.r), channel(value.g), channel(value.b));
}

// ATK takes font sizes in points. One logical pixel corresponds to 0.75 points at 96 DPI.
std::string size_attribute(float size) {
    return std::format("{}", size * 0.75f);
}

export a11y::text_attributes default_text_attributes(const text_style& base) {
    return {
        {"family-name", *base.family},
        {"size", size_attribute(*base.size)},
        {"weight", std::to_string(base.weight->value)},
        {"style", *base.italic ? "italic" : "normal"},
        {"fg-color", color_attribute(*base.fill)},
        {"underline", "none"},
        {"strikethrough", "false"},
    };
}

a11y::text_attributes span_attributes(const span_style& span, const text_style& base, std::optional<color> link = std::nullopt) {
    a11y::text_attributes result;

    if (span.family && *span.family != *base.family) {
        result.emplace_back("family-name", *span.family);
    }

    if (span.weight && *span.weight != *base.weight) {
        result.emplace_back("weight", std::to_string(span.weight->value));
    }

    if (span.italic && *span.italic != *base.italic) {
        result.emplace_back("style", *span.italic ? "italic" : "normal");
    }

    if (span.scale && *span.scale != 1) {
        result.emplace_back("size", size_attribute(*base.size * *span.scale));
    }

    if (span.fill || link) {
        result.emplace_back("fg-color", color_attribute(span.fill ? *span.fill : *link));
    }

    if (span.background) {
        result.emplace_back("bg-color", color_attribute(*span.background));
    }

    if (span.underline || link) {
        result.emplace_back("underline", "single");
    }

    if (span.strikethrough) {
        result.emplace_back("strikethrough", "true");
    }

    return result;
}

export std::vector<a11y::text_attribute_run> attribute_runs(std::span<const styled_range> ranges, const text_style& base) {
    std::vector<a11y::text_attribute_run> result;

    for (const styled_range& range : ranges) {
        if (auto set = span_attributes(range.style, base); !set.empty()) {
            result.push_back({.start = range.start, .end = range.end, .attributes = std::move(set)});
        }
    }

    return result;
}

}
}
