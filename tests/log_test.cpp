#include <catch2/catch_test_macros.hpp>

#include "harness/harness.hpp"

import aqr.core;
import std;

namespace {

constexpr aqr::log_category log_test_category{"aqr.test.log"};

struct captured_log {
    aqr::log_level level;
    std::string category;
    std::string message;
    std::uint_least32_t line;
    std::thread::id thread;
};

struct log_capture {
    std::shared_ptr<std::vector<captured_log>> records = std::make_shared<std::vector<captured_log>>();

    log_capture() {
        aqr::detail::reset_logging();
        aqr::set_log_sink([records = records](const aqr::log_record& record) {
            records->push_back(
                {record.level, std::string(record.category), std::string(record.message), record.where.line(), record.thread}
            );
        });
    }

    ~log_capture() { aqr::detail::reset_logging(); }

    log_capture(const log_capture&) = delete;
    log_capture& operator=(const log_capture&) = delete;
};

struct counted_format {
    int* count;
};

}

template <>
struct std::formatter<counted_format> : std::formatter<std::string_view> {
    auto format(const counted_format& value, std::format_context& context) const {
        ++*value.count;
        return std::formatter<std::string_view>::format("counted", context);
    }
};

TEST_CASE("log.parse_rules") {
    using aqr::detail::log_rule;
    const auto parsed = aqr::detail::parse_log_rules(" debug, aqr.platform = trace ,,aqr.gfx.*=off");
    REQUIRE(parsed);
    CHECK(
        *parsed == std::vector<log_rule>{
                       {"*", static_cast<int>(aqr::log_level::debug)},
                       {"aqr.platform", static_cast<int>(aqr::log_level::trace)},
                       {"aqr.gfx.*", aqr::detail::log_threshold_off},
                   }
    );

    CHECK(aqr::detail::parse_log_rules("").value().empty());
    CHECK_FALSE(aqr::detail::parse_log_rules("aqr.platform=loud"));
    CHECK_FALSE(aqr::detail::parse_log_rules("aqr..platform=debug"));
    CHECK_FALSE(aqr::detail::parse_log_rules("aqr.*.x11=debug"));
    CHECK_FALSE(aqr::detail::parse_log_rules("=debug"));
}

TEST_CASE("log.pattern_matches") {
    using aqr::detail::log_pattern_matches;
    CHECK(log_pattern_matches("*", "aqr.core"));
    CHECK(log_pattern_matches("aqr.platform", "aqr.platform"));
    CHECK(log_pattern_matches("aqr.platform", "aqr.platform.x11"));
    CHECK_FALSE(log_pattern_matches("aqr.platform", "aqr.platforms"));
    CHECK_FALSE(log_pattern_matches("aqr.platform.*", "aqr.platform"));
    CHECK(log_pattern_matches("aqr.platform.*", "aqr.platform.x11"));
}

TEST_CASE("log.default_filter_shows_warnings") {
    const log_capture capture;
    aqr::log_info(log_test_category, "hidden");
    aqr::log_warning(log_test_category, "shown {}", 1);
    aqr::log_error(log_test_category, "shown {}", 2);

    REQUIRE(capture.records->size() == 2);
    CHECK(capture.records->at(0).level == aqr::log_level::warning);
    CHECK(capture.records->at(0).category == "aqr.test.log");
    CHECK(capture.records->at(0).message == "shown 1");
    CHECK(capture.records->at(1).level == aqr::log_level::error);
}

TEST_CASE("log.filter_rules_take_last_match") {
    const log_capture capture;
    REQUIRE(aqr::set_log_filter("aqr.test=debug,aqr.test.log=error"));
    CHECK_FALSE(aqr::log_enabled(log_test_category, aqr::log_level::warning));
    CHECK(aqr::log_enabled(log_test_category, aqr::log_level::error));
    CHECK(aqr::log_enabled({"aqr.test.other"}, aqr::log_level::debug));
    CHECK_FALSE(aqr::log_enabled({"aqr.core"}, aqr::log_level::debug));

    REQUIRE(aqr::set_log_filter("off"));
    CHECK_FALSE(aqr::log_enabled(log_test_category, aqr::log_level::error));
}

TEST_CASE("log.invalid_filter_keeps_rules") {
    const log_capture capture;
    REQUIRE(aqr::set_log_filter("aqr.test=trace"));
    CHECK_FALSE(aqr::set_log_filter("aqr.test=verbose"));
    CHECK(aqr::log_enabled(log_test_category, aqr::log_level::trace));
}

TEST_CASE("log.disabled_message_is_not_formatted") {
    const log_capture capture;
    int count = 0;
    aqr::log_debug(log_test_category, "{}", counted_format{&count});
    CHECK(count == 0);

    REQUIRE(aqr::set_log_filter("aqr.test=debug"));
    aqr::log_debug(log_test_category, "{}", counted_format{&count});
    CHECK(count == 1);
    REQUIRE(capture.records->size() == 1);
    CHECK(capture.records->front().message == "counted");
}

TEST_CASE("log.records_caller_location") {
    const log_capture capture;
    const auto line = std::source_location::current().line() + 1;
    aqr::log_message(aqr::log_level::error, log_test_category, "here");

    REQUIRE(capture.records->size() == 1);
    CHECK(capture.records->front().line == line);
    CHECK(capture.records->front().thread == std::this_thread::get_id());
}

TEST_CASE("log.sink_can_log") {
    aqr::detail::reset_logging();
    int calls = 0;
    aqr::set_log_sink([&](const aqr::log_record&) {
        ++calls;
        aqr::log_error(log_test_category, "nested");
    });
    aqr::log_error(log_test_category, "outer");
    aqr::detail::reset_logging();

    CHECK(calls == 1);
}

TEST_CASE("log.sink_cannot_replace_sink") {
    aqr::detail::reset_logging();
    aqr::set_log_sink([](const aqr::log_record&) { aqr::set_log_sink({}); });
    CHECK_ABORTS(aqr::log_error(log_test_category, "replace"));
    aqr::detail::reset_logging();
}

TEST_CASE("log.background_threads") {
    const log_capture capture;
    std::vector<std::jthread> threads;

    for (int index = 0; index < 4; ++index) {
        threads.emplace_back([index] {
            for (int message = 0; message < 25; ++message) {
                aqr::log_warning(log_test_category, "{}:{}", index, message);
            }
        });
    }

    threads.clear();

    CHECK(capture.records->size() == 100);
    CHECK(std::ranges::none_of(*capture.records, [](const captured_log& record) {
        return record.thread == std::this_thread::get_id();
    }));
}
