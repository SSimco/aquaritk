#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace std::string_view_literals;

std::string_view trim(std::string_view value) {
    const auto first = value.find_first_not_of(" \t\r\n");

    if (first == std::string_view::npos) {
        return {};
    }

    return value.substr(first, value.find_last_not_of(" \t\r\n") - first + 1);
}

bool identifier_start(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

bool digit(char c) { return c >= '0' && c <= '9'; }

bool identifier_character(char c) { return identifier_start(c) || digit(c); }

void require(bool condition, std::string_view message) {
    if (!condition) {
        throw std::runtime_error(std::string(message));
    }
}

std::string read_file(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);

    if (!input) {
        throw std::runtime_error("Cannot read " + path.string());
    }

    return {std::istreambuf_iterator<char>(input), {}};
}

bool valid_utf8(std::string_view value) {
    while (!value.empty()) {
        const auto lead = static_cast<unsigned char>(value.front());
        value.remove_prefix(1);

        if (lead < 0x80) {
            continue;
        }

        const unsigned count = lead >= 0xf0 ? 3 : lead >= 0xe0 ? 2
                                                               : 1;

        if (lead < 0xc2 || lead > 0xf4 || value.size() < count) {
            return false;
        }

        const auto next = static_cast<unsigned char>(value.front());

        if ((lead == 0xe0 && next < 0xa0) || (lead == 0xed && next >= 0xa0) || (lead == 0xf0 && next < 0x90) || (lead == 0xf4 && next > 0x8f)) {
            return false;
        }

        for (const auto c : value.substr(0, count)) {
            if ((static_cast<unsigned char>(c) & 0xc0) != 0x80) {
                return false;
            }
        }

        value.remove_prefix(count);
    }

    return true;
}

char take(std::string_view& rest) {
    require(!rest.empty(), "Unterminated quoted string");
    const char c = rest.front();
    rest.remove_prefix(1);
    return c;
}

void append_unicode(std::string& result, std::uint32_t value) {
    require(value != 0 && value <= 0x10ffff && (value < 0xd800 || value > 0xdfff), "Invalid Unicode escape");
    const unsigned bytes = value < 0x80 ? 1 : value < 0x800 ? 2
                                          : value < 0x10000 ? 3
                                                            : 4;
    constexpr std::array prefixes{0x00u, 0xc0u, 0xe0u, 0xf0u};
    result += static_cast<char>(prefixes[bytes - 1] | (value >> ((bytes - 1) * 6)));

    for (unsigned index = bytes - 1; index > 0; --index) {
        result += static_cast<char>(0x80 | (value >> ((index - 1) * 6) & 0x3f));
    }
}

std::string quoted(std::string_view& rest) {
    require(take(rest) == '"', "Expected a quoted string");
    std::string result;

    for (;;) {
        const char c = take(rest);

        if (c == '"') {
            require(result.find('\0') == std::string::npos, "NUL is invalid in a catalog message");
            return result;
        }

        if (c != '\\') {
            require(c != '\n' && c != '\r', "Newline in a quoted string");
            result += c;
            continue;
        }

        const char escape = take(rest);
        constexpr auto escaped = "abfnrtv\\\"?'";
        constexpr auto decoded = "\a\b\f\n\r\t\v\\\"?'";
        const auto simple = std::string_view(escaped).find(escape);

        if (simple != std::string_view::npos) {
            result += decoded[simple];
            continue;
        }

        if (escape == 'u' || escape == 'U') {
            const std::size_t digits = escape == 'u' ? 4 : 8;
            require(rest.size() >= digits, "Incomplete Unicode escape");
            std::uint32_t value = 0;
            const auto end = rest.data() + digits;
            const auto parsed = std::from_chars(rest.data(), end, value, 16);
            require(parsed.ec == std::errc{} && parsed.ptr == end, "Invalid Unicode escape");
            append_unicode(result, value);
            rest.remove_prefix(digits);
            continue;
        }

        if (escape >= '0' && escape <= '7') {
            unsigned value = static_cast<unsigned>(escape - '0');

            for (int index = 0; index < 2 && !rest.empty() && rest.front() >= '0' && rest.front() <= '7'; ++index) {
                value = value * 8 + static_cast<unsigned>(take(rest) - '0');
            }

            require(value <= 255, "Octal escape exceeds a byte");
            result += static_cast<char>(value);
            continue;
        }

        if (escape == 'x') {
            unsigned value = 0;
            const auto parsed = std::from_chars(rest.data(), rest.data() + rest.size(), value, 16);
            require(parsed.ec == std::errc{} && value <= 255, "Invalid hexadecimal byte escape");
            rest.remove_prefix(static_cast<std::size_t>(parsed.ptr - rest.data()));
            result += static_cast<char>(value);
            continue;
        }

        require(false, "Unknown string escape");
    }
}

std::string quote(std::string_view value, bool cpp = false) {
    std::string result(1, '"');

    for (const unsigned char c : value) {
        switch (c) {
        case '\\':
            result += "\\\\";
            break;
        case '"':
            result += "\\\"";
            break;
        case '\n':
            result += "\\n";
            break;
        case '\r':
            result += "\\r";
            break;
        case '\t':
            result += "\\t";
            break;
        default:
            if (c < 0x20 || c == 0x7f || (cpp && c >= 0x80)) {
                result += '\\';
                result += static_cast<char>('0' + (c >> 6));
                result += static_cast<char>('0' + (c >> 3 & 7));
                result += static_cast<char>('0' + (c & 7));
            } else {
                result += static_cast<char>(c);
            }
        }
    }

    return result + '"';
}

using message_key = std::pair<std::string, std::string>;

struct message {
    std::string plural;
    std::map<unsigned, std::string> forms;
    bool formatted = false;
    std::size_t line = 0;
};

using messages = std::map<message_key, message>;

struct po_catalog {
    std::string header;
    messages entries;
};

std::vector<std::size_t> read_fields(std::string_view text) {
    std::vector<std::size_t> fields;

    for (auto position = text.find_first_of("{}"); position != std::string_view::npos; position = text.find_first_of("{}")) {
        const char brace = text[position];
        text.remove_prefix(position + 1);

        if (text.starts_with(brace)) {
            text.remove_prefix(1);
            continue;
        }

        require(brace == '{', "Unescaped closing brace in a format string");
        std::size_t field = 0;
        const auto parsed = std::from_chars(text.data(), text.data() + text.size(), field);
        require(parsed.ec == std::errc{} && parsed.ptr != text.data() + text.size() && *parsed.ptr == '}', "Expected a numbered placeholder such as {0}");
        fields.push_back(field);
        text.remove_prefix(static_cast<std::size_t>(parsed.ptr - text.data()) + 1);
    }

    std::ranges::sort(fields);
    const auto duplicates = std::ranges::unique(fields);
    fields.erase(duplicates.begin(), duplicates.end());
    return fields;
}

po_catalog read_po(const std::filesystem::path& path) {
    const auto file = read_file(path);
    require(valid_utf8(file), path.string() + " is not UTF-8");
    std::string_view rest = file;

    if (rest.starts_with("\xef\xbb\xbf")) {
        rest.remove_prefix(3);
    }

    po_catalog result;
    message_key key;
    message entry;
    std::string* active = nullptr;
    bool started = false;
    bool fuzzy = false;
    const auto finish = [&] {
        if (started && !fuzzy) {
            require(!entry.forms.empty(), "A PO message needs a msgstr");
            if (key.second.empty() && key.first.empty()) {
                require(result.header.empty() && entry.forms.contains(0), "Invalid or repeated PO header");
                result.header = entry.forms.at(0);
            } else {
                const auto found = result.entries.emplace(std::move(key), std::move(entry)).second;
                require(found, "Duplicate message context and source text");
            }
        }

        key = {};
        entry = {};
        active = nullptr;
        started = false;
        fuzzy = false;
    };
    std::size_t line_number = 0;

    try {
        while (!rest.empty()) {
            const auto end = rest.find('\n');
            auto line = trim(rest.substr(0, end));
            rest.remove_prefix(end == std::string_view::npos ? rest.size() : end + 1);
            ++line_number;

            const auto directive = line.substr(0, line.find_first_of(" \t["));
            if (line.empty() || (started && (line.starts_with('#') || directive == "msgctxt" || directive == "msgid"))) {
                finish();
            }

            if (line.starts_with("#,")) {
                fuzzy |= line.find("fuzzy") != std::string_view::npos;
                entry.formatted |= line.find("c++-format") != std::string_view::npos;
            }

            if (line.empty() || line.starts_with('#')) {
                continue;
            }

            if (directive == "msgctxt") {
                active = &key.first;
                line.remove_prefix(directive.size());
            } else if (directive == "msgid") {
                active = &key.second;
                started = true;
                entry.line = line_number;
                line.remove_prefix(directive.size());
            } else if (directive == "msgid_plural") {
                require(started, "msgid_plural requires a preceding msgid");
                active = &entry.plural;
                line.remove_prefix(directive.size());
            } else if (directive == "msgstr") {
                require(started, "msgstr requires a preceding msgid");
                unsigned index = 0;
                line.remove_prefix(6);

                if (line.starts_with('[')) {
                    line.remove_prefix(1);
                    const auto parsed = std::from_chars(line.data(), line.data() + line.size(), index);
                    require(parsed.ec == std::errc{} && parsed.ptr != line.data() + line.size() && *parsed.ptr == ']', "Invalid plural form index");
                    line.remove_prefix(static_cast<std::size_t>(parsed.ptr - line.data()) + 1);
                }

                const auto [form, inserted] = entry.forms.try_emplace(index);
                require(inserted, "Duplicate msgstr form");
                active = &form->second;
            }

            require(active != nullptr, "Unexpected PO directive or continuation");
            line = trim(line);
            *active += quoted(line);
            require(trim(line).empty(), "Unexpected text after quoted string");
            require(valid_utf8(*active), "Message text is not UTF-8");
        }

        finish();
    } catch (const std::runtime_error& error) {
        throw std::runtime_error(path.string() + ":" + std::to_string(line_number) + ": " + error.what());
    }

    return result;
}

class plural_expression {
public:
    explicit plural_expression(std::string_view expression) : rest_(expression) {}

    std::string parse() {
        auto result = conditional(0);
        require(trim(rest_).empty(), "Unexpected token in Plural-Forms");
        return result;
    }

private:
    struct operation {
        std::string_view token;
        int precedence;
    };

    static constexpr std::array operations{
        operation{"||", 1},
        operation{"&&", 2},
        operation{"==", 3},
        operation{"!=", 3},
        operation{"<=", 4},
        operation{">=", 4},
        operation{"<", 4},
        operation{">", 4},
        operation{"+", 5},
        operation{"-", 5},
        operation{"*", 6},
        operation{"/", 6},
        operation{"%", 6},
    };

    bool consume(std::string_view token) {
        rest_ = trim(rest_);

        if (!rest_.starts_with(token)) {
            return false;
        }

        rest_.remove_prefix(token.size());
        return true;
    }

    std::string conditional(unsigned depth) {
        auto left = binary(1, depth);

        if (consume("?")) {
            const auto yes = conditional(depth + 1);
            require(consume(":"), "Expected ':' in plural conditional");
            const auto no = conditional(depth + 1);
            left = "(" + left + " ? " + yes + " : " + no + ")";
        }

        return left;
    }

    std::string binary(int precedence, unsigned depth) {
        auto left = primary(depth);
        rest_ = trim(rest_);

        for (;;) {
            const auto op = std::ranges::find_if(operations, [&](operation item) { return rest_.starts_with(item.token); });

            if (op == operations.end() || op->precedence < precedence) {
                return left;
            }

            rest_.remove_prefix(op->token.size());
            auto right = binary(op->precedence + 1, depth + 1);

            if (op->token == "/" || op->token == "%") {
                left = "plural_division(" + left + ", " + right + ", " + (op->token == "%" ? "true" : "false") + ", valid)";
            } else {
                left = "(" + left + " " + std::string(op->token) + " " + right + ")";
            }
        }
    }

    std::string primary(unsigned depth) {
        require(depth < 128, "Plural expression is nested too deeply");

        if (consume("(")) {
            auto value = conditional(depth + 1);
            require(consume(")"), "Expected ')' in plural expression");
            return "(" + value + ")";
        }

        for (const auto op : {"!"sv, "+"sv, "-"sv}) {
            if (consume(op)) {
                return "(" + std::string(op) + primary(depth + 1) + ")";
            }
        }

        if (consume("n")) {
            return "n";
        }

        std::uint64_t value = 0;
        require(!rest_.empty() && digit(rest_.front()), "Expected a number or 'n' in plural expression");
        const auto parsed = std::from_chars(rest_.data(), rest_.data() + rest_.size(), value);
        require(parsed.ec == std::errc{}, "Plural rule integer is out of range");
        rest_.remove_prefix(static_cast<std::size_t>(parsed.ptr - rest_.data()));
        return "std::uint64_t{" + std::to_string(value) + "u}";
    }

    std::string_view rest_;
};

struct plural_rule {
    std::size_t forms = 2;
    std::string expression = "n != 1";
};

plural_rule read_rule(std::string_view header) {
    for (auto line : header | std::views::split('\n')) {
        const auto text = trim(std::string_view(line.begin(), line.end()));

        if (!text.starts_with("Plural-Forms:")) {
            continue;
        }

        std::optional<std::size_t> forms;
        std::optional<std::string> expression;

        for (auto setting : text.substr(13) | std::views::split(';')) {
            const auto field = trim(std::string_view(setting.begin(), setting.end()));

            if (field.empty()) {
                continue;
            }

            const auto equal = field.find('=');
            require(equal != std::string_view::npos, "Expected a Plural-Forms assignment");
            const auto name = trim(field.substr(0, equal));
            const auto value = trim(field.substr(equal + 1));

            if (name == "nplurals") {
                std::size_t count = 0;
                const auto parsed = std::from_chars(value.data(), value.data() + value.size(), count);
                require(parsed.ec == std::errc{} && parsed.ptr == value.data() + value.size() && count > 0 && count <= 64, "Invalid plural form count");
                forms = count;
            } else if (name == "plural") {
                expression = plural_expression(value).parse();
            } else {
                require(false, "Unknown Plural-Forms field");
            }
        }

        require(forms.has_value() && expression.has_value(), "Plural-Forms needs nplurals and plural");
        return {*forms, *expression};
    }

    return {};
}

std::string language_tag(const std::filesystem::path& path) {
    auto tag = path.stem().string();

    for (auto& c : tag) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c + 'a' - 'A');
        } else if (c == '_') {
            c = '-';
        }
    }

    require(!tag.empty() && std::ranges::all_of(tag, [](char c) { return (c >= 'a' && c <= 'z') || c == '-' || digit(c); }), "A PO filename must be a language tag");
    return tag;
}

struct compiled_catalog {
    plural_rule rule;
    messages entries;
};

compiled_catalog compile_po(const std::filesystem::path& path) {
    auto po = read_po(path);
    std::size_t line = 1;

    try {
        const auto rule = read_rule(po.header);

        for (const auto& [key, item] : po.entries) {
            line = item.line;
            const auto count = item.plural.empty() ? 1 : rule.forms;

            try {
                std::vector<std::size_t> allowed;

                if (item.formatted) {
                    allowed = read_fields(key.second);

                    if (!item.plural.empty()) {
                        const auto plural = read_fields(item.plural);
                        allowed.insert(allowed.end(), plural.begin(), plural.end());
                    }
                }

                for (const auto& [index, form] : item.forms) {
                    require(index < count, "Plural form index exceeds nplurals");

                    if (item.formatted && !form.empty()) {
                        for (const auto field : read_fields(form)) {
                            require(std::ranges::find(allowed, field) != allowed.end(), "Translation uses an unknown format argument");
                        }
                    }
                }
            } catch (const std::runtime_error& error) {
                throw std::runtime_error(quote(key.second) + ": " + error.what());
            }
        }

        return {rule, std::move(po.entries)};
    } catch (const std::runtime_error& error) {
        throw std::runtime_error(path.string() + ":" + std::to_string(line) + ": " + error.what());
    }
}

void write_cpp(std::ostream& out, std::string_view factory, const std::map<std::string, compiled_catalog>& catalogs) {
    const bool library = factory == "--library";
    out << "// Generated by aqr_catalog_compiler.\n// clang-format off\n\n";
    out << (library ? "module aqr.i18n;\n\nimport std;\n\nnamespace aqr::detail {\n\n" : "import std;\nimport aqr.i18n;\n\n");
    out << "namespace {\n\n"
           "[[maybe_unused]] std::uint64_t plural_division(std::uint64_t a, std::uint64_t b, bool remainder, bool& valid) noexcept {\n"
           "    if (b == 0) {\n"
           "        valid = false;\n"
           "        return 0;\n"
           "    }\n\n"
           "    return remainder ? a % b : a / b;\n"
           "}\n\n";
    std::size_t index = 0;

    for (const auto& [tag, catalog] : catalogs) {
        out << "std::size_t plural_" << index++ << "([[maybe_unused]] std::uint64_t n) noexcept {\n"
            << "    bool valid = true;\n"
            << "    const auto index = static_cast<std::uint64_t>(" << catalog.rule.expression << ");\n"
            << "    return valid && index < " << catalog.rule.forms << " ? static_cast<std::size_t>(index) : std::numeric_limits<std::size_t>::max();\n"
            << "}\n\n";
    }

    out << "}\n\n";
    out << (library ? "const translation_catalog& builtin_catalog() {\n    static const translation_catalog catalog({\n" : "aqr::translation_catalog " + std::string(factory) + "() {\n    return aqr::translation_catalog({\n");
    index = 0;

    for (const auto& [tag, catalog] : catalogs) {
        out << "        {.language = " << quote(tag) << ",\n"
            << "         .plural_index = plural_" << index++ << ",\n"
            << "         .entries = {\n";

        for (const auto& [key, item] : catalog.entries) {
            if (std::ranges::none_of(item.forms, [](const auto& form) { return !form.second.empty(); })) {
                continue;
            }

            out << "             {" << quote(key.first, true) << ", " << quote(key.second, true) << ", {";
            const auto count = item.plural.empty() ? 1 : catalog.rule.forms;

            for (std::size_t form = 0; form < count; ++form) {
                if (form != 0) {
                    out << ", ";
                }

                const auto value = item.forms.find(static_cast<unsigned>(form));
                out << quote(value == item.forms.end() ? std::string_view{} : std::string_view(value->second), true);
            }

            out << "}},\n";
        }

        out << "         }},\n";
    }

    out << "    });\n";
    out << (library ? "    return catalog;\n}\n\n}\n" : "}\n");
}

}

int main(int argc, char** argv) {
    try {
        require(argc >= 4, "Usage: aqr_catalog_compiler FACTORY|--library OUTPUT.cpp LOCALE.po...");
        const std::string_view factory = argv[1];
        require(factory == "--library" || (!factory.empty() && identifier_start(factory.front()) && std::ranges::all_of(factory, identifier_character)), "The catalog factory name must be a C++ identifier");
        std::map<std::string, compiled_catalog> catalogs;

        for (int index = 3; index < argc; ++index) {
            const auto tag = language_tag(argv[index]);
            require(!catalogs.contains(tag), "Duplicate language catalog " + tag);
            catalogs.emplace(tag, compile_po(argv[index]));
        }

        std::ofstream output(argv[2], std::ios::binary);
        write_cpp(output, factory, catalogs);
        output.close();
        require(output.good(), "Cannot write the C++ catalog");
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
