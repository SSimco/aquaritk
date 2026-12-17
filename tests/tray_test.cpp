#include <catch2/catch_test_macros.hpp>

import aqr.widgets;
import aqr.controls;
import std;
import aqr.platform;

namespace {

struct recorded_tray {
    aqr::detail::tray_appearance appearance;
    std::vector<aqr::detail::tray_menu_entry> menu;
    std::size_t menu_updates = 0;
    std::vector<aqr::detail::tray_request> pending;
    bool available = false;
};

class recording_tray_backend final : public aqr::detail::tray_backend {
public:
    explicit recording_tray_backend(std::shared_ptr<recorded_tray> record) : record_(std::move(record)) {}

    void set_appearance(const aqr::detail::tray_appearance& appearance) override { record_->appearance = appearance; }

    void set_menu(std::vector<aqr::detail::tray_menu_entry> entries) override {
        if (entries != record_->menu) {
            record_->menu = std::move(entries);
            ++record_->menu_updates;
        }
    }

    bool available() const override { return record_->available; }
    std::optional<aqr::wait_source> source() const override { return std::nullopt; }
    std::optional<std::chrono::steady_clock::time_point> deadline() const override { return std::nullopt; }
    std::vector<aqr::detail::tray_request> dispatch() override { return std::exchange(record_->pending, {}); }

private:
    std::shared_ptr<recorded_tray> record_;
};

struct tray_fixture {
    std::shared_ptr<recorded_tray> record = std::make_shared<recorded_tray>();
    aqr::signal<aqr::theme> theme = aqr::default_theme();
    aqr::detail::tray_host host;

    explicit tray_fixture(const aqr::tray_icon& icon)
        : host(icon, std::make_unique<recording_tray_backend>(record), theme) {}

    void request(aqr::detail::tray_request request) {
        record->pending.push_back(request);
        host.dispatch();
        host.sync();
    }

    const aqr::detail::tray_menu_entry& entry(std::size_t index) const { return record->menu.at(index); }
};

aqr::image tray_test_pixels() { return aqr::image::from_rgba(1, 1, {255, 0, 0, 255}); }

}

TEST_CASE("tray.menu_entries") {
    const aqr::signal<bool> muted = true;
    const aqr::signal<int> quality = 2;
    tray_fixture tray(aqr::tray_icon(tray_test_pixels()).menu(aqr::menu(aqr::menu_item("Open_Folder").shortcut(aqr::shortcut{.key = aqr::key::o, .modifiers = {.control = true}}), aqr::menu_check("Mute", muted), aqr::menu_separator(), aqr::submenu("Quality", aqr::menu_radio("Low", quality, 1), aqr::menu_radio("High", quality, 2)), aqr::menu_item("Unavailable").disabled(true))));

    REQUIRE(tray.record->menu.size() == 5);
    CHECK(tray.entry(0).kind == aqr::detail::tray_entry_kind::item);
    CHECK(tray.entry(0).label == "Open_Folder");
    CHECK(tray.entry(0).shortcut == aqr::key::o);
    CHECK(tray.entry(0).shortcut_modifiers.control);
    CHECK(tray.entry(1).kind == aqr::detail::tray_entry_kind::check);
    CHECK(tray.entry(1).checked);
    CHECK(tray.entry(2).kind == aqr::detail::tray_entry_kind::separator);
    CHECK(tray.entry(3).kind == aqr::detail::tray_entry_kind::submenu);
    REQUIRE(tray.entry(3).children.size() == 2);
    CHECK(tray.entry(3).children[0].kind == aqr::detail::tray_entry_kind::radio);
    CHECK_FALSE(tray.entry(3).children[0].checked);
    CHECK(tray.entry(3).children[1].checked);
    CHECK_FALSE(tray.entry(4).enabled);

    std::set<std::int32_t> ids{tray.entry(0).id, tray.entry(1).id, tray.entry(2).id, tray.entry(3).id, tray.entry(4).id};
    ids.insert(tray.entry(3).children[0].id);
    ids.insert(tray.entry(3).children[1].id);
    CHECK(ids.size() == 7);
    CHECK_FALSE(ids.contains(0));
}

TEST_CASE("tray.menu_follows_signals") {
    const aqr::signal<bool> muted = false;
    const aqr::signal<std::string> label = std::string("Start");
    tray_fixture tray(aqr::tray_icon(tray_test_pixels()).menu(aqr::menu(aqr::menu_item(label), aqr::menu_check("Mute", muted))));
    const auto first_ids = std::pair{tray.entry(0).id, tray.entry(1).id};
    const auto updates = tray.record->menu_updates;

    tray.host.sync();
    CHECK(tray.record->menu_updates == updates);

    label.set("Stop");
    muted.set(true);
    aqr::flush_updates();
    tray.host.sync();
    CHECK(tray.record->menu_updates == updates + 1);
    CHECK(tray.entry(0).label == "Stop");
    CHECK(tray.entry(1).checked);
    CHECK(std::pair{tray.entry(0).id, tray.entry(1).id} == first_ids);
}

TEST_CASE("tray.menu_clicks") {
    const aqr::signal<bool> muted = false;
    const aqr::signal<int> quality = 1;
    int opened = 0;
    tray_fixture tray(aqr::tray_icon(tray_test_pixels()).menu(aqr::menu(aqr::menu_item("Open").on_click([&] { ++opened; }), aqr::menu_check("Mute", muted), aqr::submenu("Quality", aqr::menu_radio("Low", quality, 1), aqr::menu_radio("High", quality, 2)))));

    tray.request({.kind = aqr::detail::tray_request_kind::menu_click, .entry = tray.entry(0).id});
    CHECK(opened == 1);

    tray.request({.kind = aqr::detail::tray_request_kind::menu_click, .entry = tray.entry(1).id});
    CHECK(aqr::untracked(muted));
    CHECK(tray.entry(1).checked);

    tray.request({.kind = aqr::detail::tray_request_kind::menu_click, .entry = tray.entry(2).children[1].id});
    CHECK(aqr::untracked(quality) == 2);
    CHECK(tray.entry(2).children[1].checked);

    tray.request({.kind = aqr::detail::tray_request_kind::menu_click, .entry = 9999});
    CHECK(opened == 1);
}

TEST_CASE("tray.menu_shortcuts") {
    int quit = 0;
    const aqr::signal<int> quality = 1;
    const aqr::signal<bool> locked = false;
    const auto control = [](aqr::key pressed) {
        return aqr::key_event{.type = aqr::key_event_type::press, .key = pressed, .modifiers = {.control = true}};
    };
    tray_fixture tray(aqr::tray_icon(tray_test_pixels()).menu(aqr::menu(aqr::menu_item("Quit").shortcut({.key = aqr::key::q, .modifiers = {.control = true}}).on_click([&] { ++quit; }), aqr::submenu("Quality", aqr::menu_radio("High", quality, 2).shortcut({.key = aqr::key::h, .modifiers = {.control = true}})), aqr::menu_item("Locked").shortcut({.key = aqr::key::l, .modifiers = {.control = true}}).disabled(locked).on_click([&] { ++quit; }))));

    CHECK(tray.host.shortcut(control(aqr::key::q)));
    CHECK(quit == 1);

    CHECK(tray.host.shortcut(control(aqr::key::h)));
    CHECK(aqr::untracked(quality) == 2);

    CHECK_FALSE(tray.host.shortcut(control(aqr::key::x)));
    CHECK_FALSE(tray.host.shortcut({.type = aqr::key_event_type::release, .key = aqr::key::q, .modifiers = {.control = true}}));

    locked.set(true);
    aqr::flush_updates();
    CHECK_FALSE(tray.host.shortcut(control(aqr::key::l)));
    CHECK(quit == 1);
}

TEST_CASE("tray.activation_and_availability") {
    int activated = 0;
    int secondary = 0;
    const aqr::signal<bool> available = true;
    tray_fixture tray(aqr::tray_icon(tray_test_pixels()).on_activate([&] { ++activated; }).on_secondary_activate([&] { ++secondary; }).available(available));
    CHECK_FALSE(aqr::untracked(available));

    tray.request({.kind = aqr::detail::tray_request_kind::activate});
    tray.request({.kind = aqr::detail::tray_request_kind::secondary_activate});
    CHECK(activated == 1);
    CHECK(secondary == 1);

    tray.record->available = true;
    tray.request({.kind = aqr::detail::tray_request_kind::availability});
    CHECK(aqr::untracked(available));
}

TEST_CASE("tray.appearance") {
    const aqr::signal<std::string> tooltip = std::string("Idle");
    const aqr::signal<aqr::tray_status> status = aqr::tray_status::passive;
    tray_fixture tray(aqr::tray_icon(tray_test_pixels()).title("Sync").tooltip(tooltip).status(status).icon_name("folder-sync"));
    const auto& shown = tray.record->appearance;
    CHECK(shown.id == "Sync");
    CHECK(shown.title == "Sync");
    CHECK(shown.tooltip == "Idle");
    CHECK(shown.icon_name == "folder-sync");
    CHECK(shown.status == aqr::tray_status::passive);
    REQUIRE(shown.icon.size() == 1);
    CHECK(shown.icon[0].argb == std::vector<std::uint8_t>{255, 255, 0, 0});

    tooltip.set("Syncing");
    status.set(aqr::tray_status::needs_attention);
    aqr::flush_updates();
    tray.host.sync();
    CHECK(shown.tooltip == "Syncing");
    CHECK(shown.status == aqr::tray_status::needs_attention);
}

TEST_CASE("tray.pixmaps") {
    const auto half = aqr::image::from_rgba(1, 1, {200, 100, 0, 128});
    const auto pixmap = aqr::detail::tray_pixmap_of(half);
    CHECK(pixmap.argb[0] == 128);
    CHECK(pixmap.argb[1] >= 199);
    CHECK(pixmap.argb[1] <= 201);
    CHECK(pixmap.argb[2] >= 99);
    CHECK(pixmap.argb[2] <= 101);
    CHECK(pixmap.argb[3] == 0);

    const auto document = aqr::svg_document::parse(R"(<svg xmlns="http://www.w3.org/2000/svg" width="20" height="10"><rect width="20" height="10" fill="#00f"/></svg>)");
    REQUIRE(document);
    const auto pixmaps = aqr::detail::tray_pixmaps(*document);
    REQUIRE(pixmaps.size() == aqr::detail::tray_icon_sizes.size());

    for (std::size_t index = 0; index < pixmaps.size(); ++index) {
        CHECK(pixmaps[index].width == aqr::detail::tray_icon_sizes[index]);
        CHECK(pixmaps[index].height == aqr::detail::tray_icon_sizes[index] / 2);
        CHECK(pixmaps[index].argb.size() == static_cast<std::size_t>(pixmaps[index].width * pixmaps[index].height * 4));
    }

    const auto large = aqr::image::from_rgba(512, 256, std::vector<std::uint8_t>(512 * 256 * 4, 255));
    const auto reduced = aqr::detail::tray_pixmaps(large);
    REQUIRE(reduced.size() == 1);
    CHECK(reduced[0].width == 64);
    CHECK(reduced[0].height == 32);
}

TEST_CASE("tray.quit") {
    aqr::detail::quit_requested() = false;
    aqr::quit();
    CHECK(aqr::detail::quit_requested());
    aqr::detail::quit_requested() = false;
}
