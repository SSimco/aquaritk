export module aqr.widgets:markup;

import std;
import aqr.core;
import :theme;
import :icon;
import :rich_text;

namespace aqr {

/** Named actions used by links with `#name` targets. */
export using markup_actions = std::map<std::string, std::function<void()>, std::less<>>;
/** Named inline_picture() or inline_icon() spans for ![description](name). */
export using markup_images = std::map<std::string, text_span, std::less<>>;

namespace detail {

class markup_parser {
public:
    markup_parser(std::string_view source, const markup_actions& actions, const markup_images& images)
        : source_(source), actions_(actions), images_(images) {}

    rich_text parse(bool description = false) {
        state current;
        current.description = description;
        parse_range(0, source_.size(), current);
        return rich_text(std::move(spans_));
    }

private:
    static bool punctuation(char value) {
        return std::ispunct(static_cast<unsigned char>(value)) != 0;
    }

    static bool space(char value) {
        return std::isspace(static_cast<unsigned char>(value)) != 0;
    }

    static bool word_character(char value) {
        return std::isalnum(static_cast<unsigned char>(value)) != 0 || (static_cast<unsigned char>(value) & 0x80) != 0;
    }

    struct link_target {
        std::size_t id = 0;
        std::string uri;
        std::function<void()> on_click;
    };

    struct state {
        span_style style;
        bool code = false;
        bool description = false;
        std::optional<link_target> link;
    };

    std::size_t run_length(std::size_t at) const {
        std::size_t end = at;
        while (end < source_.size() && source_[end] == source_[at]) {
            ++end;
        }
        return end - at;
    }

    std::size_t skip_literal(std::size_t at, std::size_t end) const {
        if (source_[at] == '\\' && at + 1 < end && punctuation(source_[at + 1])) {
            return at + 2;
        }

        if (source_[at] == '`') {
            if (const auto close = code_end(at, end)) {
                return *close + run_length(at);
            }
        }

        return at + 1;
    }

    std::optional<std::size_t> code_end(std::size_t at, std::size_t end) const {
        const std::size_t length = run_length(at);

        for (std::size_t next = at + length; next < end;) {
            if (source_[next] != '`') {
                ++next;
                continue;
            }

            const std::size_t found = run_length(next);

            if (found == length && next + found <= end) {
                return next;
            }

            next += found;
        }

        return std::nullopt;
    }

    bool opens(std::size_t at, std::size_t length, std::size_t end) const {
        const std::size_t after = at + length;

        if (after >= end || space(source_[after])) {
            return false;
        }

        return source_[at] != '_' || at == 0 || !word_character(source_[at - 1]);
    }

    bool closes(std::size_t at, std::size_t length) const {
        if (at == 0 || space(source_[at - 1])) {
            return false;
        }

        return source_[at] != '_' || at + length >= source_.size() || !word_character(source_[at + length]);
    }

    std::optional<std::size_t> emphasis_end(std::size_t at, std::size_t length, std::size_t end, bool description) const {
        for (std::size_t next = at + length; next < end;) {
            if (source_[next] == '\\' || source_[next] == '`') {
                next = skip_literal(next, end);
                continue;
            }

            if (!description && source_[next] == '!' && next + 1 < end && source_[next + 1] == '[') {
                if (const auto image = link_end(next + 1, end)) {
                    next = image->second + 1;
                    continue;
                }
            }

            if (source_[next] != source_[at]) {
                ++next;
                continue;
            }

            const std::size_t found = run_length(next);

            if (found == length && next + found <= end && next > at + length && closes(next, found)) {
                return next;
            }

            next += found;
        }

        return std::nullopt;
    }

    std::string_view target_text(std::size_t text_end, std::size_t target_end) const {
        std::string_view target = source_.substr(text_end + 2, target_end - text_end - 2);

        while (!target.empty() && space(target.front())) {
            target.remove_prefix(1);
        }
        while (!target.empty() && space(target.back())) {
            target.remove_suffix(1);
        }

        return target;
    }

    std::optional<std::pair<std::size_t, std::size_t>> link_end(std::size_t at, std::size_t end) const {
        int depth = 0;

        for (std::size_t next = at; next < end;) {
            if (source_[next] == '\\' || source_[next] == '`') {
                next = skip_literal(next, end);
                continue;
            }

            if (source_[next] == '[') {
                ++depth;
            } else if (source_[next] == ']' && --depth == 0) {
                if (next + 1 >= end || source_[next + 1] != '(') {
                    return std::nullopt;
                }

                const std::size_t close = source_.find(')', next + 2);

                if (close == std::string_view::npos || close >= end) {
                    return std::nullopt;
                }

                return std::pair{next, close};
            }

            ++next;
        }

        return std::nullopt;
    }

    static span_style emphasized(span_style style, char marker, std::size_t length) {
        if (marker == '~') {
            style.strikethrough = true;
            return style;
        }

        if (length != 2) {
            style.italic = true;
        }

        if (length >= 2 && marker == '*') {
            style.weight = font_weight::bold;
        } else if (length >= 2) {
            style.underline = true;
        }

        return style;
    }

    void emit(std::string_view text, const state& current) {
        if (text.empty()) {
            return;
        }

        if (!spans_.empty() && !spans_.back().image && last_ == current_key(current)) {
            spans_.back().text += text;
            return;
        }

        text_span span = current.link ? (current.link->on_click ? aqr::link(std::string(text), current.link->on_click) : aqr::link(std::string(text), current.link->uri)) : aqr::text(std::string(text));
        span.style = current.style;

        if (current.code) {
            span.bindings = code_bindings();
        }

        spans_.push_back(std::move(span));
        last_ = current_key(current);
    }

    void emit_image(const text_span& source, std::size_t start, std::size_t end, const state& current) {
        text_span span = source;
        span.text = inline_image_text;
        span.image->alternative_text = markup_parser(source_.substr(start, end - start), actions_, images_).parse(true).text();

        const span_style& mapped = source.style;
        const span_style& inherited = current.style;
        span.style = {
            .family = mapped.family ? mapped.family : inherited.family,
            .weight = mapped.weight ? mapped.weight : inherited.weight,
            .italic = mapped.italic ? mapped.italic : inherited.italic,
            .scale = mapped.scale ? mapped.scale : inherited.scale,
            .fill = mapped.fill ? mapped.fill : inherited.fill,
            .background = mapped.background ? mapped.background : inherited.background,
            .underline = mapped.underline || inherited.underline,
            .strikethrough = mapped.strikethrough || inherited.strikethrough,
        };

        if (current.link) {
            span.uri = current.link->uri;
            span.on_click = current.link->on_click;
        }

        spans_.push_back(std::move(span));
    }

    static std::tuple<span_style, bool, std::size_t> current_key(const state& current) {
        return {current.style, current.code, current.link ? current.link->id : 0};
    }

    static std::shared_ptr<const span_bindings> code_bindings() {
        static const auto shared = aqr::text({}).family([] { return current_theme().monospace_family; }).bindings;
        return shared;
    }

    void parse_range(std::size_t start, std::size_t end, const state& current) {
        std::size_t plain = start;
        const auto flush = [&](std::size_t to) {
            emit(source_.substr(plain, to - plain), current);
        };

        for (std::size_t at = start; at < end;) {
            const char value = source_[at];

            if (value == '\\' && at + 1 < end && punctuation(source_[at + 1])) {
                flush(at);
                plain = at + 1;
                at += 2;
                continue;
            }

            if (value == '`') {
                const std::size_t length = run_length(at);

                if (const auto close = code_end(at, end)) {
                    flush(at);
                    state code = current;
                    code.code = true;
                    emit(source_.substr(at + length, *close - at - length), code);
                    at = plain = *close + length;
                } else {
                    at += length;
                }

                continue;
            }

            if (value == '!' && at + 1 < end && source_[at + 1] == '[' && !current.description) {
                if (const auto found = link_end(at + 1, end)) {
                    const auto [text_end, target_end] = *found;
                    const std::string_view target = target_text(text_end, target_end);

                    if (target.empty()) {
                        flush(at);
                        emit(source_.substr(at, target_end + 1 - at), current);
                        at = plain = target_end + 1;
                        continue;
                    }

                    if (!target.empty()) {
                        flush(at);
                        const auto image = images_.find(target);

                        if (image != images_.end()) {
                            require(image->second.image.has_value(), "A markup image must be an inline image span.");
                        }

                        if (image != images_.end() && !content_empty(image->second.image->content)) {
                            emit_image(image->second, at + 2, text_end, current);
                        } else {
                            state description = current;
                            description.description = true;
                            parse_range(at + 2, text_end, description);
                        }

                        at = plain = target_end + 1;
                        continue;
                    }
                }
            }

            if (value == '[' && !current.link && !current.description) {
                if (const auto found = link_end(at, end)) {
                    const auto [text_end, target_end] = *found;
                    const std::string_view target = target_text(text_end, target_end);

                    if (!target.empty()) {
                        flush(at);
                        state linked = current;

                        if (target.starts_with('#')) {
                            if (const auto action = actions_.find(target.substr(1)); action != actions_.end()) {
                                linked.link = link_target{.id = ++links_, .uri = {}, .on_click = action->second};
                            }
                        } else {
                            linked.link = link_target{.id = ++links_, .uri = std::string(target), .on_click = {}};
                        }

                        parse_range(at + 1, text_end, linked);
                        at = plain = target_end + 1;
                        continue;
                    }
                }
            }

            if (value == '*' || value == '_' || value == '~') {
                const std::size_t length = run_length(at);
                const bool valid = value == '~' ? length == 2 : length <= 3;

                if (valid && opens(at, length, end)) {
                    if (const auto close = emphasis_end(at, length, end, current.description)) {
                        flush(at);
                        state inner = current;
                        inner.style = emphasized(current.style, value, length);
                        parse_range(at + length, *close, inner);
                        at = plain = *close + length;
                        continue;
                    }
                }

                at += length;
                continue;
            }

            ++at;
        }

        flush(end);
    }

    std::string_view source_;
    const markup_actions& actions_;
    const markup_images& images_;
    std::vector<text_span> spans_;
    std::tuple<span_style, bool, std::size_t> last_;
    std::size_t links_ = 0;
};

}

/**
    Parses bold, italic, underline, strikethrough, code, links, and named inline images from a Markdown subset into rich text.
    Code uses the theme's monospace font. Links to `#name` call named actions; missing actions leave plain text.
    Missing or empty images show their description. Backslashes escape punctuation. Unmatched markers remain literal text.
*/
export rich_text markup(std::string_view text, const markup_actions& actions, const markup_images& images) {
    return detail::markup_parser(text, actions, images).parse();
}

/** Parses supported Markdown into rich text without named inline images. */
export rich_text markup(std::string_view text, const markup_actions& actions = {}) {
    return markup(text, actions, {});
}

}
