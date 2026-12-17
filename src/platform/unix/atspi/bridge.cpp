module;

#include <poll.h>

#include "aqr_sd_bus.h"

module aqr.platform;

import std;
import aqr.a11y;

namespace aqr::detail {

namespace {

constexpr const char* object_prefix = "/org/a11y/atspi/accessible";
constexpr const char* root_path = "/org/a11y/atspi/accessible/root";
constexpr const char* null_path = "/org/a11y/atspi/null";
constexpr const char* registry_service = "org.a11y.atspi.Registry";
constexpr const char* socket_interface = "org.a11y.atspi.Socket";
constexpr const char* object_events = "org.a11y.atspi.Event.Object";
constexpr const char* window_events = "org.a11y.atspi.Event.Window";
constexpr std::string_view properties_interface = "org.freedesktop.DBus.Properties";
constexpr std::string_view accessible_interface = "org.a11y.atspi.Accessible";
constexpr std::string_view application_interface = "org.a11y.atspi.Application";
constexpr std::string_view component_interface = "org.a11y.atspi.Component";
constexpr std::string_view action_interface = "org.a11y.atspi.Action";
constexpr std::string_view value_interface = "org.a11y.atspi.Value";
constexpr std::string_view text_interface = "org.a11y.atspi.Text";
constexpr std::string_view editable_text_interface = "org.a11y.atspi.EditableText";
constexpr std::string_view hypertext_interface = "org.a11y.atspi.Hypertext";
constexpr std::string_view hyperlink_interface = "org.a11y.atspi.Hyperlink";
constexpr std::string_view hyperlink_suffix = "/hyperlink";
constexpr std::string_view selection_interface = "org.a11y.atspi.Selection";
constexpr std::string_view table_interface = "org.a11y.atspi.Table";
constexpr std::string_view table_cell_interface = "org.a11y.atspi.TableCell";
constexpr const char* toolkit_name = "AquariTK";
constexpr std::uint64_t address_timeout_microseconds = 1'000'000;

// AT-SPI's numbers, from atspi-constants.h.
enum atspi_role : std::uint32_t {
    role_calendar = 5,
    role_check_box = 7,
    role_check_menu_item = 8,
    role_column_header = 10,
    role_combo_box = 11,
    role_dialog = 16,
    role_frame = 23,
    role_label = 29,
    role_list = 31,
    role_list_item = 32,
    role_menu = 33,
    role_menu_bar = 34,
    role_menu_item = 35,
    role_page_tab = 37,
    role_page_tab_list = 38,
    role_panel = 39,
    role_password_text = 40,
    role_progress_bar = 42,
    role_button = 43,
    role_radio_button = 44,
    role_radio_menu_item = 45,
    role_separator = 50,
    role_slider = 51,
    role_spin_button = 52,
    role_table = 55,
    role_table_cell = 56,
    role_text = 61,
    role_tool_tip = 64,
    role_application = 75,
    role_entry = 79,
    role_heading = 83,
    role_link = 88,
    role_table_row = 90,
    role_document_web = 95,
    role_list_box = 98,
    role_switch = 130,
};

enum atspi_state : std::uint32_t {
    state_active = 1,
    state_checked = 4,
    state_editable = 7,
    state_enabled = 8,
    state_expandable = 9,
    state_expanded = 10,
    state_focusable = 11,
    state_focused = 12,
    state_horizontal = 14,
    state_modal = 16,
    state_multi_line = 17,
    state_multiselectable = 18,
    state_selectable = 22,
    state_selected = 23,
    state_sensitive = 24,
    state_showing = 25,
    state_single_line = 26,
    state_vertical = 29,
    state_visible = 30,
    state_indeterminate = 32,
    state_invalid_entry = 36,
    state_selectable_text = 38,
    state_checkable = 41,
    state_has_popup = 42,
    state_read_only = 43,
};

enum atspi_relation : std::uint32_t {
    relation_label_for = 1,
    relation_labelled_by = 2,
    relation_description_for = 17,
    relation_described_by = 18,
};

enum atspi_granularity : std::uint32_t {
    granularity_character = 0,
    granularity_word = 1,
    granularity_sentence = 2,
    granularity_line = 3,
    granularity_paragraph = 4,
};

a11y::text_unit unit_of_granularity(std::uint32_t granularity) {
    switch (granularity) {
    case granularity_word:
        return a11y::text_unit::word;
    case granularity_sentence:
        return a11y::text_unit::sentence;
    case granularity_line:
        return a11y::text_unit::line;
    case granularity_paragraph:
        return a11y::text_unit::paragraph;
    default:
        return a11y::text_unit::character;
    }
}

a11y::text_unit unit_of_boundary(std::uint32_t boundary) {
    if (boundary == 0) {
        return a11y::text_unit::character;
    }

    if (boundary <= 2) {
        return a11y::text_unit::word;
    }

    if (boundary <= 4) {
        return a11y::text_unit::sentence;
    }

    return a11y::text_unit::line;
}

constexpr std::uint32_t coordinates_screen = 0;
constexpr std::uint32_t coordinates_parent = 2;
constexpr std::uint32_t layer_widget = 3;
constexpr std::uint32_t layer_window = 7;

std::uint32_t atspi_role_of(a11y::role role) {
    switch (role) {
    case a11y::role::application:
        return role_application;
    case a11y::role::window:
        return role_frame;
    case a11y::role::dialog:
        return role_dialog;
    case a11y::role::group:
    case a11y::role::radio_group:
    case a11y::role::tab_panel:
        return role_panel;
    case a11y::role::label:
        return role_label;
    case a11y::role::button:
        return role_button;
    case a11y::role::checkbox:
        return role_check_box;
    case a11y::role::radio_button:
        return role_radio_button;
    case a11y::role::toggle_switch:
        return role_switch;
    case a11y::role::slider:
        return role_slider;
    case a11y::role::progress_bar:
        return role_progress_bar;
    case a11y::role::separator:
        return role_separator;
    case a11y::role::text_box:
        return role_entry;
    case a11y::role::menu_bar:
        return role_menu_bar;
    case a11y::role::menu:
        return role_menu;
    case a11y::role::menu_item:
        return role_menu_item;
    case a11y::role::check_menu_item:
        return role_check_menu_item;
    case a11y::role::radio_menu_item:
        return role_radio_menu_item;
    case a11y::role::combo_box:
        return role_combo_box;
    case a11y::role::list_box:
        return role_list_box;
    case a11y::role::option:
    case a11y::role::list_item:
        return role_list_item;
    case a11y::role::list:
        return role_list;
    case a11y::role::table:
        return role_table;
    case a11y::role::row:
        return role_table_row;
    case a11y::role::cell:
        return role_table_cell;
    case a11y::role::column_header:
        return role_column_header;
    case a11y::role::tool_tip:
        return role_tool_tip;
    case a11y::role::spin_button:
        return role_spin_button;
    case a11y::role::tab_list:
        return role_page_tab_list;
    case a11y::role::tab:
        return role_page_tab;
    case a11y::role::document:
        return role_document_web;
    case a11y::role::heading:
        return role_heading;
    case a11y::role::link:
        return role_link;
    case a11y::role::calendar:
        return role_calendar;
    }
    return role_panel;
}

std::uint32_t atspi_role_of(const a11y::node& target) {
    if (target.password) {
        return role_password_text;
    }

    if (target.role == a11y::role::text_box && target.text && target.text->multi_line) {
        return role_text;
    }

    return atspi_role_of(target.role);
}

const char* atspi_role_name(const a11y::node& target) {
    switch (atspi_role_of(target)) {
    case role_application:
        return "application";
    case role_frame:
        return "frame";
    case role_dialog:
        return "dialog";
    case role_label:
        return "label";
    case role_document_web:
        return "document web";
    case role_heading:
        return "heading";
    case role_link:
        return "link";
    case role_button:
        return "button";
    case role_check_box:
        return "check box";
    case role_radio_button:
        return "radio button";
    case role_switch:
        return "switch";
    case role_slider:
        return "slider";
    case role_progress_bar:
        return "progress bar";
    case role_separator:
        return "separator";
    case role_entry:
        return "entry";
    case role_password_text:
        return "password text";
    case role_text:
        return "text";
    case role_menu_bar:
        return "menu bar";
    case role_menu:
        return "menu";
    case role_menu_item:
        return "menu item";
    case role_check_menu_item:
        return "check menu item";
    case role_radio_menu_item:
        return "radio menu item";
    case role_combo_box:
        return "combo box";
    case role_list_box:
        return "list box";
    case role_list_item:
        return "list item";
    case role_list:
        return "list";
    case role_table:
        return "table";
    case role_table_row:
        return "table row";
    case role_table_cell:
        return "table cell";
    case role_column_header:
        return "column header";
    case role_tool_tip:
        return "tool tip";
    case role_spin_button:
        return "spin button";
    case role_page_tab:
        return "page tab";
    case role_page_tab_list:
        return "page tab list";
    default:
        return "panel";
    }
}

const char* action_name(a11y::role role) {
    switch (role) {
    case a11y::role::checkbox:
    case a11y::role::toggle_switch:
        return "toggle";
    case a11y::role::radio_button:
    case a11y::role::option:
    case a11y::role::tab:
        return "select";
    case a11y::role::combo_box:
        return "press";
    case a11y::role::link:
        return "activate";
    default:
        return "click";
    }
}

bool is_window(a11y::role role) { return role == a11y::role::window || role == a11y::role::dialog; }

const char* locale_name() {
    for (const char* variable : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
        if (const char* value = std::getenv(variable); value && *value) {
            return value;
        }
    }

    return "C";
}

std::int32_t rounded(float value) { return static_cast<std::int32_t>(std::lround(value)); }

// sd-bus uses 1 for a handled method and 0 for an unsupported method.
template <class... Values>
int reply(sd_bus_message* call, const char* types, Values... values) {
    const int status = sd_bus_reply_method_return(call, types, values...);
    return status < 0 ? status : 1;
}

class atspi_bridge final : public accessibility_backend {
public:
    atspi_bridge(sd_bus* bus, std::function<a11y::tree_update()> build_tree) : bus_(bus), build_tree_(std::move(build_tree)) {}
    atspi_bridge(const atspi_bridge&) = delete;
    atspi_bridge& operator=(const atspi_bridge&) = delete;
    ~atspi_bridge() override {
        sd_bus_slot_unref(embed_);
        sd_bus_slot_unref(objects_);
        sd_bus_flush_close_unref(bus_);
    }

    std::expected<void, std::string> start() {
        const char* name = nullptr;

        if (const int status = sd_bus_get_unique_name(bus_, &name); status < 0) {
            return std::unexpected(std::format("Can't join the accessibility bus: {}", std::generic_category().message(-status)));
        }

        unique_name_ = name;

        if (const int status = sd_bus_add_fallback(bus_, &objects_, object_prefix, handle_call, this); status < 0) {
            return std::unexpected(std::format("Can't serve accessibility objects: {}", std::generic_category().message(-status)));
        }

        if (const int status = sd_bus_call_method_async(bus_, &embed_, registry_service, root_path, socket_interface, "Embed", handle_embed, this, "(so)", name, root_path);
            status < 0) {
            return std::unexpected(std::format("Can't register with the accessibility registry: {}", std::generic_category().message(-status)));
        }

        return {};
    }

    void attach_window(a11y::node_id id, native_window_token window) override {
        require(id != 0 && window.valid(), "Accessibility registration needs a live window");
        windows_.insert_or_assign(id, std::move(window));
    }

    void detach_window(a11y::node_id id) override { windows_.erase(id); }

    std::optional<wait_source> source() const override {
        if (broken_) {
            return std::nullopt;
        }

        const int fd = sd_bus_get_fd(bus_);
        const int events = sd_bus_get_events(bus_);

        if (fd < 0 || events < 0) {
            return std::nullopt;
        }

        return posix_wait_source{.fd = fd, .read = (events & POLLIN) != 0, .write = (events & POLLOUT) != 0};
    }

    std::optional<std::chrono::steady_clock::time_point> deadline() const override {
        std::uint64_t timeout = 0;

        if (broken_ || sd_bus_get_timeout(bus_, &timeout) < 0 || timeout == std::numeric_limits<std::uint64_t>::max()) {
            return std::nullopt;
        }

        // sd-bus deadlines and steady_clock use CLOCK_MONOTONIC.
        return std::chrono::steady_clock::time_point(std::chrono::microseconds(timeout));
    }

    std::vector<a11y::action_request> dispatch() override {
        if (!broken_) {
            int status = 0;
            while ((status = sd_bus_process(bus_, nullptr)) > 0) {
            }
            broken_ = status < 0;
        }

        return std::exchange(requests_, {});
    }

    bool active() const override { return active_ && !broken_; }

    void update(a11y::tree_update changes) override {
        if (!active()) {
            return;
        }

        for (const auto& event : tree_.apply(std::move(changes))) {
            std::visit([this](const auto& change) { send(change); }, event);
        }

        for (const auto container : std::exchange(selection_changes_, {})) {
            emit(container, object_events, "SelectionChanged", "", 0, "i", std::int32_t{0});
        }

        sync_embedded(true);
        sd_bus_flush(bus_);
    }

private:
    static int handle_embed(sd_bus_message* reply, void* data, sd_bus_error*) {
        auto& self = *static_cast<atspi_bridge*>(data);
        const char* name = nullptr;
        const char* path = nullptr;

        if (sd_bus_message_is_method_error(reply, nullptr) || sd_bus_message_read(reply, "(so)", &name, &path) < 0) {
            return 0;
        }

        self.parent_name_ = name;
        self.parent_path_ = path;
        return 0;
    }

    static int handle_call(sd_bus_message* call, void* data, sd_bus_error* error) {
        auto& self = *static_cast<atspi_bridge*>(data);

        if (!sd_bus_message_is_method_call(call, nullptr, nullptr)) {
            return 0;
        }

        if (!self.active_) {
            self.active_ = true;
            self.tree_.apply(self.build_tree_());
            self.sync_embedded(false);
        }

        std::string_view path = sd_bus_message_get_path(call);
        const bool hyperlink_object = path.ends_with(hyperlink_suffix);

        if (hyperlink_object) {
            path.remove_suffix(hyperlink_suffix.size());
        }

        const auto id = self.node_at(path);

        if (!id || (hyperlink_object && !self.tree_.find(*id)->hyperlink)) {
            return sd_bus_error_setf(error, SD_BUS_ERROR_UNKNOWN_OBJECT, "No accessible object at %s", sd_bus_message_get_path(call));
        }

        const char* interface = sd_bus_message_get_interface(call);
        const char* member = sd_bus_message_get_member(call);

        if (!interface || !member) {
            return 0;
        }

        int status = 0;

        if (interface == properties_interface) {
            status = self.handle_properties(call, *id, member, error, hyperlink_object);
        } else if (!self.implements(*id, interface) || (hyperlink_object && interface != hyperlink_interface)) {
            status = 0;
        } else if (interface == accessible_interface) {
            status = self.handle_accessible(call, *id, member);
        } else if (interface == application_interface) {
            status = self.handle_application(call, member);
        } else if (interface == component_interface) {
            status = self.handle_component(call, *id, member);
        } else if (interface == action_interface) {
            status = self.handle_action(call, *id, member);
        } else if (interface == text_interface) {
            status = self.handle_text(call, *id, member);
        } else if (interface == editable_text_interface) {
            status = self.handle_editable_text(call, *id, member);
        } else if (interface == hypertext_interface) {
            status = self.handle_hypertext(call, *id, member);
        } else if (interface == hyperlink_interface) {
            status = self.handle_hyperlink(call, *id, member);
        } else if (interface == selection_interface) {
            status = self.handle_selection(call, *id, member);
        } else if (interface == table_interface) {
            status = self.handle_table(call, *id, member);
        } else if (interface == table_cell_interface) {
            status = self.handle_table_cell(call, *id, member);
        }

        if (status == 0) {
            return sd_bus_error_setf(error, SD_BUS_ERROR_UNKNOWN_METHOD, "No method %s.%s", interface, member);
        }

        return status;
    }

    std::optional<a11y::node_id> node_at(std::string_view path) const {
        if (tree_.empty()) {
            return std::nullopt;
        }

        if (path == root_path) {
            return tree_.root();
        }

        const std::string_view prefix = object_prefix;

        if (!path.starts_with(prefix) || path.size() <= prefix.size() + 1 || path[prefix.size()] != '/') {
            return std::nullopt;
        }

        const std::string_view digits = path.substr(prefix.size() + 1);
        a11y::node_id id = 0;
        const auto [end, failure] = std::from_chars(digits.data(), digits.data() + digits.size(), id);

        if (failure != std::errc{} || end != digits.data() + digits.size() || !tree_.find(id)) {
            return std::nullopt;
        }

        return id;
    }

    std::string path_of(a11y::node_id id) const { return id == tree_.root() ? root_path : std::format("{}/{}", object_prefix, id); }

    auto inline_links(const a11y::node& target) const {
        return target.children | std::views::filter([this](a11y::node_id id) { return tree_.find(id)->hyperlink.has_value(); });
    }

    bool implements(a11y::node_id id, std::string_view interface) const {
        const a11y::node& target = *tree_.find(id);

        if (interface == accessible_interface) {
            return true;
        }

        if (interface == application_interface) {
            return id == tree_.root();
        }

        if (interface == component_interface) {
            return id != tree_.root();
        }

        if (interface == action_interface) {
            return std::ranges::contains(target.actions, a11y::action::click);
        }

        if (interface == value_interface) {
            return target.value.has_value();
        }

        if (interface == text_interface) {
            return target.text.has_value();
        }

        if (interface == editable_text_interface) {
            return target.text && std::ranges::contains(target.actions, a11y::action::replace_text);
        }

        if (interface == hypertext_interface) {
            return target.text && !std::ranges::empty(inline_links(target));
        }

        if (interface == hyperlink_interface) {
            return target.hyperlink.has_value();
        }

        if (interface == selection_interface) {
            return target.selection || target.role == a11y::role::tab_list;
        }

        if (interface == table_interface) {
            return target.table.has_value();
        }

        if (interface == table_cell_interface) {
            return tree_.cell_position(id).has_value();
        }

        return false;
    }

    std::vector<std::string_view> interfaces(a11y::node_id id) const {
        std::vector<std::string_view> result;

        for (const auto interface : {accessible_interface, application_interface, component_interface, action_interface, value_interface, text_interface, editable_text_interface, hypertext_interface, hyperlink_interface, selection_interface, table_interface, table_cell_interface}) {
            if (implements(id, interface)) {
                result.push_back(interface);
            }
        }

        return result;
    }

    int append_reference(sd_bus_message* message, a11y::node_id id) const {
        return sd_bus_message_append(message, "(so)", unique_name_.c_str(), path_of(id).c_str());
    }

    int append_parent(sd_bus_message* message, a11y::node_id id) const {
        if (const auto parent = tree_.parent(id)) {
            return append_reference(message, *parent);
        }

        if (!parent_path_.empty()) {
            return sd_bus_message_append(message, "(so)", parent_name_.c_str(), parent_path_.c_str());
        }

        return sd_bus_message_append(message, "(so)", unique_name_.c_str(), null_path);
    }

    int append_property(sd_bus_message* message, a11y::node_id id, std::string_view interface, std::string_view name) const {
        const a11y::node& target = *tree_.find(id);
        const auto variant = [message](const char* type, auto&&... values) {
            int status = sd_bus_message_open_container(message, 'v', type);

            if (status >= 0) {
                status = sd_bus_message_append(message, type, values...);
            }

            if (status >= 0) {
                status = sd_bus_message_close_container(message);
            }

            return status < 0 ? status : 1;
        };

        if ((interface == hyperlink_interface || interface == hypertext_interface) && name == "version") {
            return variant("u", std::uint32_t{1});
        }

        if (interface == accessible_interface) {
            if (name == "Name") {
                return variant("s", target.name.c_str());
            }

            if (name == "Description") {
                return variant("s", target.description.c_str());
            }

            if (name == "Locale") {
                return variant("s", object_locale(id));
            }

            if (name == "AccessibleId" || name == "HelpText") {
                return variant("s", "");
            }

            if (name == "ChildCount") {
                return variant("i", static_cast<std::int32_t>(target.children.size() + (target.embedded ? 1 : 0)));
            }

            if (name == "Parent") {
                int status = sd_bus_message_open_container(message, 'v', "(so)");

                if (status >= 0) {
                    status = append_parent(message, id);
                }

                if (status >= 0) {
                    status = sd_bus_message_close_container(message);
                }

                return status < 0 ? status : 1;
            }
        } else if (interface == application_interface) {
            if (name == "ToolkitName") {
                return variant("s", toolkit_name);
            }

            if (name == "Version") {
                return variant("s", "0");
            }

            if (name == "AtspiVersion") {
                return variant("s", "2.1");
            }

            if (name == "Id") {
                return variant("i", application_id_);
            }
        } else if (interface == action_interface) {
            if (name == "NActions") {
                return variant("i", std::int32_t{1});
            }
        } else if (interface == hyperlink_interface) {
            if (name == "NAnchors") {
                return variant("n", std::int16_t{1});
            }

            if (name == "StartIndex" || name == "EndIndex") {
                const auto parent = tree_.parent(id);
                const auto* owner = parent ? tree_.find(*parent) : nullptr;
                const auto offset = name == "StartIndex" ? target.hyperlink->start : target.hyperlink->end;
                const auto characters = owner && owner->text ? a11y::character_offset(owner->text->value, offset) : 0;
                return variant("i", static_cast<std::int32_t>(characters));
            }
        } else if (interface == value_interface) {
            const auto& value = *target.value;

            if (name == "MinimumValue") {
                return variant("d", value.min);
            }

            if (name == "MaximumValue") {
                return variant("d", value.max);
            }

            if (name == "MinimumIncrement") {
                return variant("d", value.step);
            }

            if (name == "CurrentValue") {
                return variant("d", value.current);
            }

            if (name == "Text") {
                return variant("s", target.value_text.c_str());
            }
        } else if (interface == text_interface) {
            const std::string_view text = target.text->value;

            if (name == "CharacterCount") {
                return variant("i", static_cast<std::int32_t>(a11y::character_offset(text, text.size())));
            }

            if (name == "CaretOffset") {
                return variant("i", static_cast<std::int32_t>(a11y::character_offset(text, target.text->caret)));
            }
        } else if (interface == selection_interface) {
            if (name == "NSelectedChildren") {
                return variant("i", static_cast<std::int32_t>(selected_children(id).size()));
            }
        } else if (interface == table_interface) {
            if (name == "NRows") {
                return variant("i", static_cast<std::int32_t>(target.table->rows));
            }

            if (name == "NColumns") {
                return variant("i", static_cast<std::int32_t>(target.table->columns));
            }

            if (name == "Caption" || name == "Summary") {
                return variant("(so)", unique_name_.c_str(), null_path);
            }

            if (name == "NSelectedRows") {
                return variant("i", static_cast<std::int32_t>(tree_.selected_rows(id).size()));
            }

            if (name == "NSelectedColumns") {
                return variant("i", std::int32_t{0});
            }
        } else if (interface == table_cell_interface) {
            const auto [row, column] = *tree_.cell_position(id);

            if (name == "RowSpan" || name == "ColumnSpan") {
                return variant("i", std::int32_t{1});
            }

            if (name == "Position") {
                return variant("(ii)", static_cast<std::int32_t>(row), static_cast<std::int32_t>(column));
            }

            if (name == "Table") {
                const auto table = tree_.table_of(id);
                return variant("(so)", unique_name_.c_str(), table ? path_of(*table).c_str() : null_path);
            }
        }

        return 0;
    }

    static std::span<const std::string_view> property_names(std::string_view interface) {
        static constexpr std::array<std::string_view, 7> accessible{"Name", "Description", "Parent", "ChildCount", "Locale", "AccessibleId", "HelpText"};
        static constexpr std::array<std::string_view, 4> application{"ToolkitName", "Version", "AtspiVersion", "Id"};
        static constexpr std::array<std::string_view, 1> action{"NActions"};
        static constexpr std::array<std::string_view, 5> value{"MinimumValue", "MaximumValue", "MinimumIncrement", "CurrentValue", "Text"};
        static constexpr std::array<std::string_view, 2> text{"CharacterCount", "CaretOffset"};
        static constexpr std::array<std::string_view, 1> hypertext{"version"};
        static constexpr std::array<std::string_view, 4> hyperlink{"version", "NAnchors", "StartIndex", "EndIndex"};
        static constexpr std::array<std::string_view, 1> selection{"NSelectedChildren"};
        static constexpr std::array<std::string_view, 6> table{"NRows", "NColumns", "Caption", "Summary", "NSelectedRows", "NSelectedColumns"};
        static constexpr std::array<std::string_view, 4> table_cell{"RowSpan", "ColumnSpan", "Position", "Table"};

        if (interface == accessible_interface) {
            return accessible;
        }

        if (interface == application_interface) {
            return application;
        }

        if (interface == action_interface) {
            return action;
        }

        if (interface == value_interface) {
            return value;
        }

        if (interface == text_interface) {
            return text;
        }

        if (interface == hypertext_interface) {
            return hypertext;
        }

        if (interface == hyperlink_interface) {
            return hyperlink;
        }

        if (interface == selection_interface) {
            return selection;
        }

        if (interface == table_interface) {
            return table;
        }

        if (interface == table_cell_interface) {
            return table_cell;
        }

        return {};
    }

    int handle_properties(sd_bus_message* call, a11y::node_id id, std::string_view member, sd_bus_error* error, bool hyperlink_object) {
        const char* interface = nullptr;
        const char* name = nullptr;
        const auto supports = [&] { return (!hyperlink_object || interface == hyperlink_interface) && implements(id, interface); };

        if (member == "Get") {
            if (const int status = sd_bus_message_read(call, "ss", &interface, &name); status < 0) {
                return status;
            }

            if (!supports()) {
                return sd_bus_error_setf(error, SD_BUS_ERROR_UNKNOWN_INTERFACE, "No interface %s", interface);
            }

            sd_bus_message* reply = nullptr;
            int status = sd_bus_message_new_method_return(call, &reply);

            if (status >= 0) {
                status = append_property(reply, id, interface, name);
            }

            if (status > 0) {
                status = sd_bus_send(nullptr, reply, nullptr);
            }

            sd_bus_message_unref(reply);

            if (status == 0) {
                return sd_bus_error_setf(error, SD_BUS_ERROR_UNKNOWN_PROPERTY, "No property %s", name);
            }

            return status < 0 ? status : 1;
        }

        if (member == "GetAll") {
            if (const int status = sd_bus_message_read(call, "s", &interface); status < 0) {
                return status;
            }

            sd_bus_message* reply = nullptr;
            int status = sd_bus_message_new_method_return(call, &reply);

            if (status >= 0) {
                status = sd_bus_message_open_container(reply, 'a', "{sv}");
            }

            if (supports()) {
                for (const auto property : property_names(interface)) {
                    if (status < 0) {
                        break;
                    }

                    status = sd_bus_message_open_container(reply, 'e', "sv");

                    if (status >= 0) {
                        status = sd_bus_message_append(reply, "s", std::string(property).c_str());
                    }

                    if (status >= 0) {
                        status = append_property(reply, id, interface, property);
                    }

                    if (status >= 0) {
                        status = sd_bus_message_close_container(reply);
                    }
                }
            }

            if (status >= 0) {
                status = sd_bus_message_close_container(reply);
            }

            if (status >= 0) {
                status = sd_bus_send(nullptr, reply, nullptr);
            }

            sd_bus_message_unref(reply);
            return status < 0 ? status : 1;
        }

        if (member == "Set" && !hyperlink_object) {
            if (const int status = sd_bus_message_read(call, "ss", &interface, &name); status < 0) {
                return status;
            }

            const std::string_view property = name;

            if (interface == application_interface && property == "Id" && id == tree_.root()) {
                if (const int status = sd_bus_message_read(call, "v", "i", &application_id_); status < 0) {
                    return status;
                }

                return reply(call, "");
            }

            if (interface == value_interface && property == "CurrentValue" && implements(id, value_interface)) {
                double value = 0;

                if (const int status = sd_bus_message_read(call, "v", "d", &value); status < 0) {
                    return status;
                }

                if (std::ranges::contains(tree_.find(id)->actions, a11y::action::set_value)) {
                    requests_.push_back({.target = id, .action = a11y::action::set_value, .value = value});
                }

                return reply(call, "");
            }

            return sd_bus_error_setf(error, SD_BUS_ERROR_PROPERTY_READ_ONLY, "Property %s can't be set", name);
        }

        return 0;
    }

    int handle_accessible(sd_bus_message* call, a11y::node_id id, std::string_view member) {
        const a11y::node& target = *tree_.find(id);

        if (member == "GetRole") {
            return reply(call, "u", atspi_role_of(target));
        }

        if (member == "GetRoleName" || member == "GetLocalizedRoleName") {
            return reply(call, "s", atspi_role_name(target));
        }

        if (member == "GetIndexInParent") {
            return reply(call, "i", tree_.parent(id) ? static_cast<std::int32_t>(tree_.index_in_parent(id)) : -1);
        }

        if (member == "GetAttributes") {
            return reply_attributes(call, target);
        }

        if (member == "GetState") {
            const auto [low, high] = state_words(id);
            return reply(call, "au", 2, low, high);
        }

        sd_bus_message* reply = nullptr;
        int status = sd_bus_message_new_method_return(call, &reply);

        if (status < 0) {
            return status;
        }

        if (member == "GetApplication") {
            status = append_reference(reply, tree_.root());
        } else if (member == "GetRelationSet") {
            status = sd_bus_message_open_container(reply, 'a', "(ua(so))");

            for (const auto& [type, targets] : {std::pair{relation_labelled_by, tree_.labelled_by(id)}, std::pair{relation_label_for, tree_.labels_for(id)}, std::pair{relation_described_by, tree_.described_by(id)}, std::pair{relation_description_for, tree_.descriptions_for(id)}}) {
                if (status < 0 || targets.empty()) {
                    continue;
                }

                status = sd_bus_message_open_container(reply, 'r', "ua(so)");

                if (status >= 0) {
                    status = sd_bus_message_append(reply, "u", type);
                }

                if (status >= 0) {
                    status = sd_bus_message_open_container(reply, 'a', "(so)");
                }

                for (const auto target : targets) {
                    if (status >= 0) {
                        status = append_reference(reply, target);
                    }
                }

                if (status >= 0) {
                    status = sd_bus_message_close_container(reply);
                }

                if (status >= 0) {
                    status = sd_bus_message_close_container(reply);
                }
            }

            if (status >= 0) {
                status = sd_bus_message_close_container(reply);
            }
        } else if (member == "GetChildAtIndex") {
            std::int32_t index = 0;
            status = sd_bus_message_read(call, "i", &index);

            if (status >= 0) {
                if (index >= 0 && static_cast<std::size_t>(index) < target.children.size()) {
                    status = append_reference(reply, target.children[static_cast<std::size_t>(index)]);
                } else if (target.embedded && static_cast<std::size_t>(index) == target.children.size()) {
                    status = sd_bus_message_append(reply, "(so)", target.embedded->bus_name.c_str(), target.embedded->path.c_str());
                } else {
                    status = sd_bus_message_append(reply, "(so)", unique_name_.c_str(), null_path);
                }
            }
        } else if (member == "GetChildren") {
            status = sd_bus_message_open_container(reply, 'a', "(so)");

            for (const auto child : target.children) {
                if (status >= 0) {
                    status = append_reference(reply, child);
                }
            }

            if (status >= 0 && target.embedded) {
                status = sd_bus_message_append(reply, "(so)", target.embedded->bus_name.c_str(), target.embedded->path.c_str());
            }

            if (status >= 0) {
                status = sd_bus_message_close_container(reply);
            }
        } else if (member == "GetInterfaces") {
            status = sd_bus_message_open_container(reply, 'a', "s");

            for (const auto interface : interfaces(id)) {
                if (status >= 0) {
                    status = sd_bus_message_append(reply, "s", std::string(interface).c_str());
                }
            }

            if (status >= 0) {
                status = sd_bus_message_close_container(reply);
            }
        } else {
            sd_bus_message_unref(reply);
            return 0;
        }

        if (status >= 0) {
            status = sd_bus_send(nullptr, reply, nullptr);
        }

        sd_bus_message_unref(reply);
        return status < 0 ? status : 1;
    }

    // Orca interprets these attributes as browser attributes and expects ARIA names.
    int reply_attributes(sd_bus_message* call, const a11y::node& target) const {
        std::vector<std::pair<std::string, std::string>> attributes{{"toolkit", toolkit_name}};

        if (!target.value_text.empty()) {
            attributes.emplace_back("valuetext", target.value_text);
        }

        if ((target.role == a11y::role::list_item || target.role == a11y::role::tab) && target.position) {
            attributes.emplace_back("posinset", std::to_string(*target.position));
        }

        if ((target.role == a11y::role::list_item || target.role == a11y::role::tab) && target.set_size) {
            attributes.emplace_back("setsize", std::to_string(*target.set_size));
        }

        if (target.sort) {
            attributes.emplace_back("sort", *target.sort == a11y::sort_order::ascending ? "ascending" : "descending");
        }

        return reply_dictionary(call, attributes);
    }

    // Text attribute replies end with the character range the attributes cover.
    static int reply_dictionary(sd_bus_message* call, std::span<const std::pair<std::string, std::string>> attributes, std::optional<std::pair<std::int32_t, std::int32_t>> range = std::nullopt) {
        sd_bus_message* message = nullptr;
        int status = sd_bus_message_new_method_return(call, &message);

        if (status >= 0) {
            status = sd_bus_message_open_container(message, 'a', "{ss}");
        }

        for (const auto& [key, value] : attributes) {
            if (status >= 0) {
                status = sd_bus_message_append(message, "{ss}", key.c_str(), value.c_str());
            }
        }

        if (status >= 0) {
            status = sd_bus_message_close_container(message);
        }

        if (status >= 0 && range) {
            status = sd_bus_message_append(message, "ii", range->first, range->second);
        }

        if (status >= 0) {
            status = sd_bus_send(nullptr, message, nullptr);
        }

        sd_bus_message_unref(message);
        return status < 0 ? status : 1;
    }

    int reply_reference(sd_bus_message* call, std::optional<a11y::node_id> id) const {
        return reply(call, "(so)", unique_name_.c_str(), id ? path_of(*id).c_str() : null_path);
    }

    std::vector<a11y::node_id> selected_children(a11y::node_id id) const {
        std::vector<a11y::node_id> result;

        for (const auto child : tree_.find(id)->children) {
            if (tree_.find(child)->selected == true) {
                result.push_back(child);
            }
        }

        return result;
    }

    std::optional<std::size_t> item_of_child(a11y::node_id id, std::int32_t index) const {
        const auto& children = tree_.find(id)->children;

        if (index < 0 || static_cast<std::size_t>(index) >= children.size()) {
            return std::nullopt;
        }

        const auto& item = *tree_.find(children[static_cast<std::size_t>(index)]);

        if ((item.role != a11y::role::row && item.role != a11y::role::list_item) || !item.position) {
            return std::nullopt;
        }

        return *item.position - 1;
    }

    int handle_tab_selection(sd_bus_message* call, a11y::node_id id, std::string_view member) {
        if (member == "SelectAll" || member == "ClearSelection") {
            return reply(call, "b", 0);
        }

        std::int32_t index = 0;

        if (const int status = sd_bus_message_read(call, "i", &index); status < 0) {
            return status;
        }

        if (member == "GetSelectedChild") {
            const auto selected = selected_children(id);
            const bool exists = index >= 0 && static_cast<std::size_t>(index) < selected.size();
            return reply_reference(call, exists ? std::optional(selected[static_cast<std::size_t>(index)]) : std::nullopt);
        }

        const auto& children = tree_.find(id)->children;
        const bool exists = index >= 0 && static_cast<std::size_t>(index) < children.size();
        const auto child = exists ? std::optional(children[static_cast<std::size_t>(index)]) : std::nullopt;

        if (member == "IsChildSelected") {
            return reply(call, "b", static_cast<int>(child && tree_.find(*child)->selected == true));
        }

        if (member == "SelectChild") {
            if (child) {
                requests_.push_back({.target = *child, .action = a11y::action::click, .value = 0});
            }

            return reply(call, "b", static_cast<int>(child.has_value()));
        }

        if (member == "DeselectChild" || member == "DeselectSelectedChild") {
            return reply(call, "b", 0);
        }

        return 0;
    }

    int handle_selection(sd_bus_message* call, a11y::node_id id, std::string_view member) {
        if (tree_.find(id)->role == a11y::role::tab_list) {
            return handle_tab_selection(call, id, member);
        }

        const auto ask = [&](a11y::action action, std::size_t item = 0) {
            requests_.push_back({.target = id, .action = action, .value = 0, .anchor = item, .caret = 0, .text = {}});
        };
        std::int32_t index = 0;

        if (member == "SelectAll") {
            const bool multiple = tree_.find(id)->selection->multiple;

            if (multiple) {
                ask(a11y::action::select_all_items);
            }

            return reply(call, "b", static_cast<int>(multiple));
        }

        if (member == "ClearSelection") {
            ask(a11y::action::clear_item_selection);
            return reply(call, "b", 1);
        }

        if (const int status = sd_bus_message_read(call, "i", &index); status < 0) {
            return status;
        }

        if (member == "GetSelectedChild" || member == "DeselectSelectedChild") {
            const auto selected = selected_children(id);
            const bool exists = index >= 0 && static_cast<std::size_t>(index) < selected.size();
            const auto child = exists ? std::optional(selected[static_cast<std::size_t>(index)]) : std::nullopt;

            if (member == "GetSelectedChild") {
                return reply_reference(call, child);
            }

            if (child) {
                ask(a11y::action::deselect_item, *tree_.find(*child)->position - 1);
            }

            return reply(call, "b", static_cast<int>(exists));
        }

        const auto item = item_of_child(id, index);

        if (member == "IsChildSelected") {
            const auto& children = tree_.find(id)->children;
            return reply(call, "b", static_cast<int>(item && tree_.find(children[static_cast<std::size_t>(index)])->selected == true));
        }

        if (member == "SelectChild" || member == "DeselectChild") {
            if (item) {
                ask(member == "SelectChild" ? a11y::action::select_item : a11y::action::deselect_item, *item);
            }

            return reply(call, "b", static_cast<int>(item.has_value()));
        }

        return 0;
    }

    int handle_table(sd_bus_message* call, a11y::node_id id, std::string_view member) {
        const auto columns = static_cast<std::int32_t>(std::max<std::size_t>(tree_.find(id)->table->columns, 1));
        std::int32_t row = 0;
        std::int32_t column = 0;
        const auto read_cell = [&] { return sd_bus_message_read(call, "ii", &row, &column); };
        const auto cell = [&]() -> std::optional<a11y::node_id> {
            if (row < 0 || column < 0) {
                return std::nullopt;
            }

            return tree_.cell_at(id, static_cast<std::size_t>(row), static_cast<std::size_t>(column));
        };

        if (member == "GetAccessibleAt") {
            if (const int status = read_cell(); status < 0) {
                return status;
            }

            return reply_reference(call, cell());
        }

        if (member == "GetIndexAt") {
            if (const int status = read_cell(); status < 0) {
                return status;
            }

            return reply(call, "i", row * columns + column);
        }

        if (member == "GetRowAtIndex" || member == "GetColumnAtIndex") {
            std::int32_t index = 0;

            if (const int status = sd_bus_message_read(call, "i", &index); status < 0) {
                return status;
            }

            if (index < 0) {
                return reply(call, "i", -1);
            }

            return reply(call, "i", member == "GetRowAtIndex" ? index / columns : index % columns);
        }

        if (member == "GetRowColumnExtentsAtIndex") {
            std::int32_t index = 0;

            if (const int status = sd_bus_message_read(call, "i", &index); status < 0) {
                return status;
            }

            if (index < 0) {
                return reply(call, "biiiib", 0, 0, 0, 0, 0, 0);
            }

            const auto rows = tree_.selected_rows(id);
            const bool selected = std::ranges::contains(rows, static_cast<std::size_t>(index / columns));
            return reply(call, "biiiib", 1, index / columns, index % columns, 1, 1, static_cast<int>(selected));
        }

        if (member == "GetColumnHeader") {
            if (const int status = sd_bus_message_read(call, "i", &column); status < 0) {
                return status;
            }

            return reply_reference(call, column < 0 ? std::nullopt : tree_.column_header(id, static_cast<std::size_t>(column)));
        }

        if (member == "GetColumnDescription") {
            if (const int status = sd_bus_message_read(call, "i", &column); status < 0) {
                return status;
            }

            const auto header = column < 0 ? std::nullopt : tree_.column_header(id, static_cast<std::size_t>(column));
            return reply(call, "s", header ? tree_.find(*header)->name.c_str() : "");
        }

        if (member == "GetRowHeader") {
            if (const int status = sd_bus_message_read(call, "i", &row); status < 0) {
                return status;
            }

            return reply_reference(call, std::nullopt);
        }

        if (member == "GetRowDescription") {
            if (const int status = sd_bus_message_read(call, "i", &row); status < 0) {
                return status;
            }

            return reply(call, "s", "");
        }

        if (member == "GetRowExtentAt" || member == "GetColumnExtentAt") {
            if (const int status = read_cell(); status < 0) {
                return status;
            }

            return reply(call, "i", 1);
        }

        if (member == "GetSelectedRows") {
            sd_bus_message* message = nullptr;
            int status = sd_bus_message_new_method_return(call, &message);

            if (status >= 0) {
                status = sd_bus_message_open_container(message, 'a', "i");
            }

            for (const std::size_t selected : tree_.selected_rows(id)) {
                if (status >= 0) {
                    status = sd_bus_message_append(message, "i", static_cast<std::int32_t>(selected));
                }
            }

            if (status >= 0) {
                status = sd_bus_message_close_container(message);
            }

            if (status >= 0) {
                status = sd_bus_send(nullptr, message, nullptr);
            }

            sd_bus_message_unref(message);
            return status < 0 ? status : 1;
        }

        if (member == "GetSelectedColumns") {
            return reply(call, "ai", 0);
        }

        if (member == "IsRowSelected") {
            if (const int status = sd_bus_message_read(call, "i", &row); status < 0) {
                return status;
            }

            return reply(call, "b", static_cast<int>(row >= 0 && std::ranges::contains(tree_.selected_rows(id), static_cast<std::size_t>(row))));
        }

        if (member == "IsSelected") {
            if (const int status = read_cell(); status < 0) {
                return status;
            }

            return reply(call, "b", static_cast<int>(row >= 0 && std::ranges::contains(tree_.selected_rows(id), static_cast<std::size_t>(row))));
        }

        if (member == "IsColumnSelected") {
            if (const int status = sd_bus_message_read(call, "i", &column); status < 0) {
                return status;
            }

            return reply(call, "b", 0);
        }

        if (member == "AddRowSelection" || member == "RemoveRowSelection") {
            if (const int status = sd_bus_message_read(call, "i", &row); status < 0) {
                return status;
            }

            const bool exists = row >= 0 && static_cast<std::size_t>(row) < tree_.find(id)->table->rows;

            if (exists) {
                const auto action = member == "AddRowSelection" ? a11y::action::select_item : a11y::action::deselect_item;
                requests_.push_back({.target = id, .action = action, .value = 0, .anchor = static_cast<std::size_t>(row), .caret = 0, .text = {}});
            }

            return reply(call, "b", static_cast<int>(exists));
        }

        if (member == "AddColumnSelection" || member == "RemoveColumnSelection") {
            if (const int status = sd_bus_message_read(call, "i", &column); status < 0) {
                return status;
            }

            return reply(call, "b", 0);
        }

        return 0;
    }

    int handle_table_cell(sd_bus_message* call, a11y::node_id id, std::string_view member) {
        const auto [row, column] = *tree_.cell_position(id);

        if (member == "GetRowColumnSpan") {
            return reply(call, "biiii", 1, static_cast<std::int32_t>(row), static_cast<std::int32_t>(column), 1, 1);
        }

        if (member == "GetRowHeaderCells") {
            return reply(call, "a(so)", 0);
        }

        if (member == "GetColumnHeaderCells") {
            const auto table = tree_.table_of(id);
            const auto header = table ? tree_.column_header(*table, column) : std::nullopt;

            if (!header) {
                return reply(call, "a(so)", 0);
            }

            return reply(call, "a(so)", 1, unique_name_.c_str(), path_of(*header).c_str());
        }

        return 0;
    }

    int handle_application(sd_bus_message* call, std::string_view member) {
        if (member == "GetLocale") {
            return reply(call, "s", locale_name());
        }

        return 0;
    }

    const char* object_locale(a11y::node_id id) const {
        for (std::optional<a11y::node_id> current = id; current; current = tree_.parent(*current)) {
            if (const auto& locale = tree_.find(*current)->locale; !locale.empty()) {
                return locale.c_str();
            }
        }

        return locale_name();
    }

    const top_level_backend* window_of(a11y::node_id id) const {
        for (std::optional<a11y::node_id> current = id; current; current = tree_.parent(*current)) {
            if (const auto found = windows_.find(*current); found != windows_.end()) {
                return window_token_access::backend(found->second);
            }
        }

        return nullptr;
    }

    // GTK uses window coordinates for screen coordinates on Wayland, which does not report window positions.
    rect in_coordinates(a11y::node_id id, rect bounds, std::uint32_t type) const {
        if (type == coordinates_parent) {
            if (const auto parent = tree_.parent(id)) {
                const rect outer = tree_.find(*parent)->bounds;
                bounds.x -= outer.x;
                bounds.y -= outer.y;
            }
        } else if (type == coordinates_screen) {
            if (const auto* window = window_of(id)) {
                bounds = window->to_desktop(bounds);
            }
        }

        return bounds;
    }

    rect extents(a11y::node_id id, std::uint32_t type) const { return in_coordinates(id, tree_.find(id)->bounds, type); }

    point window_point(a11y::node_id id, std::int32_t x, std::int32_t y, std::uint32_t type) const {
        point result{static_cast<float>(x), static_cast<float>(y)};

        if (type == coordinates_parent) {
            if (const auto parent = tree_.parent(id)) {
                const rect outer = tree_.find(*parent)->bounds;
                result.x += outer.x;
                result.y += outer.y;
            }
        } else if (type == coordinates_screen) {
            if (const auto* window = window_of(id)) {
                result = window->from_desktop(result);
            }
        }

        return result;
    }

    std::optional<a11y::node_id> node_at_point(a11y::node_id id, point position) const {
        for (const auto child : tree_.find(id)->children | std::views::reverse) {
            if (!contains(tree_.find(child)->bounds, position)) {
                continue;
            }

            return node_at_point(child, position).value_or(child);
        }

        return std::nullopt;
    }

    int handle_component(sd_bus_message* call, a11y::node_id id, std::string_view member) {
        const a11y::node& target = *tree_.find(id);
        std::uint32_t type = 0;
        std::int32_t x = 0;
        std::int32_t y = 0;

        if (member == "GetExtents") {
            if (const int status = sd_bus_message_read(call, "u", &type); status < 0) {
                return status;
            }

            const rect bounds = extents(id, type);
            return reply(call, "(iiii)", rounded(bounds.x), rounded(bounds.y), rounded(bounds.width), rounded(bounds.height));
        }

        if (member == "GetPosition") {
            if (const int status = sd_bus_message_read(call, "u", &type); status < 0) {
                return status;
            }

            const rect bounds = extents(id, type);
            return reply(call, "ii", rounded(bounds.x), rounded(bounds.y));
        }

        if (member == "GetSize") {
            return reply(call, "ii", rounded(target.bounds.width), rounded(target.bounds.height));
        }

        if (member == "Contains") {
            if (const int status = sd_bus_message_read(call, "iiu", &x, &y, &type); status < 0) {
                return status;
            }

            return reply(call, "b", static_cast<int>(contains(target.bounds, window_point(id, x, y, type))));
        }

        if (member == "GetAccessibleAtPoint") {
            if (const int status = sd_bus_message_read(call, "iiu", &x, &y, &type); status < 0) {
                return status;
            }

            const auto found = node_at_point(id, window_point(id, x, y, type));

            if (!found) {
                return reply(call, "(so)", unique_name_.c_str(), null_path);
            }

            return reply(call, "(so)", unique_name_.c_str(), path_of(*found).c_str());
        }

        if (member == "GetLayer") {
            return reply(call, "u", is_window(target.role) ? layer_window : layer_widget);
        }

        if (member == "GetMDIZOrder") {
            return reply(call, "n", std::int16_t{0});
        }

        if (member == "GetAlpha") {
            return reply(call, "d", 1.0);
        }

        if (member == "GrabFocus") {
            const bool focusable = tree_.has_state(id, a11y::state::focusable);

            if (focusable) {
                requests_.push_back({.target = id, .action = a11y::action::focus, .value = 0});
            }

            return reply(call, "b", static_cast<int>(focusable));
        }

        if (member == "ScrollTo" || member == "ScrollToPoint" || member == "SetExtents" || member == "SetPosition" || member == "SetSize") {
            return reply(call, "b", 0);
        }

        return 0;
    }

    int handle_text(sd_bus_message* call, a11y::node_id id, std::string_view member) {
        const a11y::text_content& text = *tree_.find(id)->text;
        const std::string_view value = text.value;
        const auto characters = [&](std::size_t offset) { return static_cast<std::int32_t>(a11y::character_offset(value, offset)); };
        const auto bytes = [&](std::int32_t offset) { return a11y::byte_offset(value, static_cast<std::size_t>(std::max(offset, 0))); };
        const auto reply_range = [&](std::pair<std::size_t, std::size_t> range) {
            const std::string part(value.substr(range.first, range.second - range.first));
            return reply(call, "sii", part.c_str(), characters(range.first), characters(range.second));
        };
        const auto select = [&](std::size_t anchor, std::size_t caret) {
            requests_.push_back({.target = id, .action = a11y::action::set_selection, .value = 0, .anchor = anchor, .caret = caret});
            return reply(call, "b", 1);
        };
        std::int32_t offset = 0;
        std::int32_t end = 0;
        std::int32_t index = 0;
        std::int32_t x = 0;
        std::int32_t y = 0;
        std::uint32_t kind = 0;

        if (member == "GetText") {
            if (const int status = sd_bus_message_read(call, "ii", &offset, &end); status < 0) {
                return status;
            }

            const std::size_t from = bytes(offset);
            const std::size_t to = end < 0 ? value.size() : std::max(from, bytes(end));
            return reply(call, "s", std::string(value.substr(from, to - from)).c_str());
        }

        if (member == "GetStringAtOffset") {
            if (const int status = sd_bus_message_read(call, "iu", &offset, &kind); status < 0) {
                return status;
            }

            const std::size_t at = bytes(offset);

            if (at >= value.size() && kind == granularity_character) {
                return reply_range({value.size(), value.size()});
            }

            return reply_range(a11y::unit_at(text, at, unit_of_granularity(kind)));
        }

        if (member == "GetTextAtOffset" || member == "GetTextBeforeOffset" || member == "GetTextAfterOffset") {
            if (const int status = sd_bus_message_read(call, "iu", &offset, &kind); status < 0) {
                return status;
            }

            const auto unit = unit_of_boundary(kind);
            const std::size_t at = bytes(offset);

            if (at >= value.size() && unit == a11y::text_unit::character && member != "GetTextBeforeOffset") {
                return reply_range({value.size(), value.size()});
            }

            const auto range = a11y::unit_at(text, at, unit);

            if (member == "GetTextBeforeOffset") {
                return reply_range(range.first == 0 ? std::pair<std::size_t, std::size_t>{0, 0} : a11y::unit_at(text, range.first - 1, unit));
            }

            if (member == "GetTextAfterOffset") {
                return reply_range(range.second >= value.size() ? std::pair{value.size(), value.size()} : a11y::unit_at(text, range.second, unit));
            }

            return reply_range(range);
        }

        if (member == "GetCharacterAtOffset") {
            if (const int status = sd_bus_message_read(call, "i", &offset); status < 0) {
                return status;
            }

            return reply(call, "i", static_cast<std::int32_t>(a11y::character_at(value, bytes(offset))));
        }

        if (member == "GetCharacterExtents" || member == "GetRangeExtents") {
            const bool range = member == "GetRangeExtents";
            const int status = range ? sd_bus_message_read(call, "iiu", &offset, &end, &kind) : sd_bus_message_read(call, "iu", &offset, &kind);

            if (status < 0) {
                return status;
            }

            const auto found = range ? a11y::range_bounds(text, bytes(offset), bytes(end)) : a11y::character_bounds(text, bytes(offset));
            const rect bounds = found ? in_coordinates(id, *found, kind) : rect{};
            return reply(call, "iiii", rounded(bounds.x), rounded(bounds.y), rounded(bounds.width), rounded(bounds.height));
        }

        if (member == "GetOffsetAtPoint") {
            if (const int status = sd_bus_message_read(call, "iiu", &x, &y, &kind); status < 0) {
                return status;
            }

            const auto found = a11y::offset_at(text, window_point(id, x, y, kind));
            return reply(call, "i", found ? characters(*found) : -1);
        }

        const bool selected = text.selection_start != text.selection_end;

        if (member == "GetNSelections") {
            return reply(call, "i", selected ? 1 : 0);
        }

        if (member == "GetSelection") {
            if (const int status = sd_bus_message_read(call, "i", &index); status < 0) {
                return status;
            }

            if (index != 0 || !selected) {
                return reply(call, "ii", 0, 0);
            }

            return reply(call, "ii", characters(text.selection_start), characters(text.selection_end));
        }

        if (member == "SetCaretOffset") {
            if (const int status = sd_bus_message_read(call, "i", &offset); status < 0) {
                return status;
            }

            return select(bytes(offset), bytes(offset));
        }

        if (member == "AddSelection") {
            if (const int status = sd_bus_message_read(call, "ii", &offset, &end); status < 0) {
                return status;
            }

            if (selected) {
                return reply(call, "b", 0);
            }

            return select(bytes(offset), bytes(end));
        }

        if (member == "SetSelection") {
            if (const int status = sd_bus_message_read(call, "iii", &index, &offset, &end); status < 0) {
                return status;
            }

            if (index != 0) {
                return reply(call, "b", 0);
            }

            return select(bytes(offset), bytes(end));
        }

        if (member == "RemoveSelection") {
            if (const int status = sd_bus_message_read(call, "i", &index); status < 0) {
                return status;
            }

            if (index != 0 || !selected) {
                return reply(call, "b", 0);
            }

            return select(text.caret, text.caret);
        }

        const auto run_at = [&](std::int32_t at) {
            const a11y::attribute_range found = a11y::attributes_at(text, bytes(at));
            return std::pair{found.attributes, std::pair{characters(found.start), characters(found.end)}};
        };

        if (member == "GetAttributes") {
            if (const int status = sd_bus_message_read(call, "i", &offset); status < 0) {
                return status;
            }

            const auto [attributes, range] = run_at(offset);
            return reply_dictionary(call, attributes ? *attributes : a11y::text_attributes{}, range);
        }

        if (member == "GetAttributeRun") {
            int defaults = 0;

            if (const int status = sd_bus_message_read(call, "ib", &offset, &defaults); status < 0) {
                return status;
            }

            const auto [attributes, range] = run_at(offset);
            a11y::text_attributes shown = defaults ? text.default_attributes : a11y::text_attributes{};

            for (const auto& [key, attribute] : attributes ? *attributes : a11y::text_attributes{}) {
                std::erase_if(shown, [&](const auto& entry) { return entry.first == key; });
                shown.emplace_back(key, attribute);
            }

            return reply_dictionary(call, shown, range);
        }

        if (member == "GetDefaultAttributes" || member == "GetDefaultAttributeSet") {
            return reply_dictionary(call, text.default_attributes);
        }

        if (member == "GetAttributeValue") {
            const char* name = nullptr;

            if (const int status = sd_bus_message_read(call, "is", &offset, &name); status < 0) {
                return status;
            }

            const auto [attributes, range] = run_at(offset);

            for (const auto* set : {attributes, &text.default_attributes}) {
                if (!set) {
                    continue;
                }

                if (const auto found = std::ranges::find(*set, std::string_view(name), [](const auto& entry) { return std::string_view(entry.first); }); found != set->end()) {
                    return reply(call, "s", found->second.c_str());
                }
            }

            return reply(call, "s", "");
        }

        if (member == "GetBoundedRanges") {
            return reply(call, "a(iisv)", 0);
        }

        if (member == "ScrollSubstringTo" || member == "ScrollSubstringToPoint") {
            return reply(call, "b", 0);
        }

        return 0;
    }

    int handle_editable_text(sd_bus_message* call, a11y::node_id id, std::string_view member) {
        const std::string_view value = tree_.find(id)->text->value;
        const auto bytes = [&](std::int32_t offset) { return a11y::byte_offset(value, static_cast<std::size_t>(std::max(offset, 0))); };
        const auto ask = [&](a11y::action action, std::size_t start, std::size_t end, std::string text = {}) {
            requests_.push_back({.target = id, .action = action, .value = 0, .anchor = start, .caret = end, .text = std::move(text)});
        };
        std::int32_t start = 0;
        std::int32_t end = 0;
        const char* text = nullptr;

        if (member == "SetTextContents") {
            if (const int status = sd_bus_message_read(call, "s", &text); status < 0) {
                return status;
            }

            ask(a11y::action::replace_text, 0, value.size(), text);
            return reply(call, "b", 1);
        }

        if (member == "InsertText") {
            std::int32_t length = 0;

            if (const int status = sd_bus_message_read(call, "isi", &start, &text, &length); status < 0) {
                return status;
            }

            // The length counts bytes, or the whole text when it's negative.
            std::string_view inserted = text;

            if (length >= 0 && static_cast<std::size_t>(length) < inserted.size()) {
                inserted = inserted.substr(0, a11y::character_start(inserted, static_cast<std::size_t>(length)));
            }

            ask(a11y::action::replace_text, bytes(start), bytes(start), std::string(inserted));
            return reply(call, "b", 1);
        }

        if (member == "CopyText" || member == "CutText" || member == "DeleteText") {
            if (const int status = sd_bus_message_read(call, "ii", &start, &end); status < 0) {
                return status;
            }

            const std::size_t to = end < 0 ? value.size() : bytes(end);
            const auto action = member == "CopyText" ? a11y::action::copy_text : member == "CutText" ? a11y::action::cut_text
                                                                                                     : a11y::action::replace_text;
            ask(action, bytes(start), to);

            if (member == "CopyText") {
                return reply(call, "");
            }

            return reply(call, "b", 1);
        }

        if (member == "PasteText") {
            if (const int status = sd_bus_message_read(call, "i", &start); status < 0) {
                return status;
            }

            ask(a11y::action::paste_text, bytes(start), bytes(start));
            return reply(call, "b", 1);
        }

        return 0;
    }

    int handle_hypertext(sd_bus_message* call, a11y::node_id id, std::string_view member) const {
        const a11y::node& target = *tree_.find(id);
        auto links = inline_links(target);

        if (member == "GetNLinks") {
            return reply(call, "i", static_cast<std::int32_t>(std::ranges::distance(links)));
        }

        if (member != "GetLink" && member != "GetLinkIndex") {
            return 0;
        }

        std::int32_t index = 0;

        if (const int status = sd_bus_message_read(call, "i", &index); status < 0) {
            return status;
        }

        if (member == "GetLink") {
            if (index >= 0) {
                const auto found = std::ranges::next(links.begin(), index, links.end());

                if (found != links.end()) {
                    // libatspi caches accessible objects and hyperlinks by their D-Bus paths.
                    const auto path = std::format("{}{}", path_of(*found), hyperlink_suffix);
                    return reply(call, "(so)", unique_name_.c_str(), path.c_str());
                }
            }

            return reply(call, "(so)", "", null_path);
        }

        if (index < 0) {
            return reply(call, "i", std::int32_t{-1});
        }

        const auto offset = a11y::byte_offset(target.text->value, static_cast<std::size_t>(index));
        const auto found = std::ranges::find_if(links, [&](a11y::node_id child) {
            const auto& link = *tree_.find(child)->hyperlink;
            return link.start <= offset && offset < link.end;
        });
        const auto result = found != links.end() ? std::ranges::distance(links.begin(), found) : -1;
        return reply(call, "i", static_cast<std::int32_t>(result));
    }

    int handle_hyperlink(sd_bus_message* call, a11y::node_id id, std::string_view member) const {
        if (member == "IsValid") {
            return reply(call, "b", 1);
        }

        if (member != "GetObject" && member != "GetURI") {
            return 0;
        }

        std::int32_t index = 0;

        if (const int status = sd_bus_message_read(call, "i", &index); status < 0) {
            return status;
        }

        if (member == "GetURI") {
            return reply(call, "s", index == 0 ? tree_.find(id)->hyperlink->uri.c_str() : "");
        }

        if (index == 0) {
            return reply(call, "(so)", unique_name_.c_str(), path_of(id).c_str());
        }

        return reply(call, "(so)", "", null_path);
    }

    int handle_action(sd_bus_message* call, a11y::node_id id, std::string_view member) {
        const a11y::node& target = *tree_.find(id);
        const char* name = action_name(target.role);
        const char* keys = target.shortcut.c_str();
        std::int32_t index = 0;

        if (member == "GetActions") {
            return reply(call, "a(sss)", 1, name, "", keys);
        }

        if (member == "GetName" || member == "GetLocalizedName" || member == "GetDescription" || member == "GetKeyBinding") {
            if (const int status = sd_bus_message_read(call, "i", &index); status < 0) {
                return status;
            }

            if (index != 0 || member == "GetDescription") {
                return reply(call, "s", "");
            }

            return reply(call, "s", member == "GetKeyBinding" ? keys : name);
        }

        if (member == "DoAction") {
            if (const int status = sd_bus_message_read(call, "i", &index); status < 0) {
                return status;
            }

            if (index == 0) {
                requests_.push_back({.target = id, .action = a11y::action::click, .value = 0});
            }

            return reply(call, "b", static_cast<int>(index == 0));
        }

        return 0;
    }

    std::pair<std::uint32_t, std::uint32_t> state_words(a11y::node_id id) const {
        const a11y::node& target = *tree_.find(id);
        std::uint64_t bits = 0;
        const auto set = [&bits](std::uint32_t state) { bits |= std::uint64_t{1} << state; };

        if (target.role != a11y::role::application) {
            set(state_visible);
            set(state_showing);

            if (!target.disabled) {
                set(state_enabled);
                set(state_sensitive);
            }
        }

        if (tree_.has_state(id, a11y::state::focusable)) {
            set(state_focusable);
        }

        if (tree_.has_state(id, a11y::state::focused)) {
            set(state_focused);
        }

        if (target.invalid_entry) {
            set(state_invalid_entry);
        }

        if (target.checked) {
            set(state_checkable);
        }

        if (target.checked == a11y::checked_state::checked) {
            set(state_checked);
        }

        if (target.checked == a11y::checked_state::mixed) {
            set(state_indeterminate);
        }

        if (target.active) {
            set(state_active);
        }

        if (target.modal) {
            set(state_modal);
        }

        if (target.orientation == a11y::orientation::horizontal) {
            set(state_horizontal);
        }

        if (target.orientation == a11y::orientation::vertical) {
            set(state_vertical);
        }

        if (target.expanded) {
            set(state_expandable);
            set(state_has_popup);

            if (*target.expanded) {
                set(state_expanded);
            }
        }

        if (target.selection && target.selection->multiple) {
            set(state_multiselectable);
        }

        if (target.selected) {
            set(state_selectable);

            if (*target.selected) {
                set(state_selected);
            }
        }

        if (target.text) {
            set(target.read_only ? state_read_only : state_editable);
            set(state_selectable_text);
            set(target.text->multi_line ? state_multi_line : state_single_line);
        }

        return {static_cast<std::uint32_t>(bits), static_cast<std::uint32_t>(bits >> 32)};
    }

    template <class... Values>
    void emit(a11y::node_id id, const char* interface, const char* member, const char* detail, std::int32_t first, const char* type, Values... values) {
        emit_details(id, interface, member, detail, first, 0, type, values...);
    }

    template <class... Values>
    void emit_details(a11y::node_id id, const char* interface, const char* member, const char* detail, std::int32_t first, std::int32_t second, const char* type, Values... values) {
        sd_bus_message* signal = nullptr;
        int status = sd_bus_message_new_signal(bus_, &signal, path_of(id).c_str(), interface, member);

        if (status >= 0) {
            status = sd_bus_message_append(signal, "sii", detail, first, second);
        }

        if (status >= 0) {
            status = sd_bus_message_open_container(signal, 'v', type);
        }

        if (status >= 0) {
            status = sd_bus_message_append(signal, type, values...);
        }

        if (status >= 0) {
            status = sd_bus_message_close_container(signal);
        }

        if (status >= 0) {
            status = sd_bus_message_append(signal, "a{sv}", 0);
        }

        if (status >= 0) {
            sd_bus_send(bus_, signal, nullptr);
        }

        sd_bus_message_unref(signal);
    }

    // at-spi2-atk plugs expect the containing node through the Socket interface's Embedded call.
    void sync_embedded(bool announce) {
        auto now = tree_.embedded_trees();

        for (const auto& [id, tree] : embedded_) {
            const a11y::node* holder = tree_.find(id);

            if (announce && holder && holder->embedded != tree) {
                emit(id, object_events, "ChildrenChanged", "remove", static_cast<std::int32_t>(holder->children.size()), "(so)", tree.bus_name.c_str(), tree.path.c_str());
            }
        }

        for (const auto& [id, tree] : now) {
            if (std::ranges::contains(embedded_, std::pair{id, tree})) {
                continue;
            }

            const std::string holder = path_of(id);
            sd_bus_call_method_async(bus_, nullptr, tree.bus_name.c_str(), tree.path.c_str(), socket_interface, "Embedded", nullptr, nullptr, "s", holder.c_str());

            if (announce) {
                emit(id, object_events, "ChildrenChanged", "add", static_cast<std::int32_t>(tree_.find(id)->children.size()), "(so)", tree.bus_name.c_str(), tree.path.c_str());
            }
        }

        embedded_ = std::move(now);
    }

    void send(const a11y::child_change& change) {
        emit(change.parent, object_events, "ChildrenChanged", change.added ? "add" : "remove", static_cast<std::int32_t>(change.index), "(so)", unique_name_.c_str(), path_of(change.child).c_str());
    }

    void send(const a11y::property_change& change) {
        const a11y::node& target = *tree_.find(change.target);
        switch (change.property) {
        case a11y::property::role:
        case a11y::property::password:
            emit(change.target, object_events, "PropertyChange", "accessible-role", 0, "u", atspi_role_of(target));
            break;
        case a11y::property::name:
            emit(change.target, object_events, "PropertyChange", "accessible-name", 0, "s", target.name.c_str());
            break;
        case a11y::property::description:
            emit(change.target, object_events, "PropertyChange", "accessible-description", 0, "s", target.description.c_str());
            break;
        case a11y::property::value:
            if (target.value) {
                emit(change.target, object_events, "PropertyChange", "accessible-value", 0, "d", target.value->current);
            } else {
                emit(change.target, object_events, "PropertyChange", "accessible-value", 0, "s", target.value_text.c_str());
            }

            break;
        case a11y::property::locale:
            emit(change.target, object_events, "PropertyChange", "accessible-locale", 0, "s", object_locale(change.target));
            break;
        case a11y::property::announcement: {
            constexpr std::int32_t polite = 1;
            emit(change.target, object_events, "Announcement", "", polite, "s", target.announcement.c_str());
            break;
        }
        case a11y::property::bounds:
            break;
        case a11y::property::caret:
            if (target.text) {
                emit(change.target, object_events, "TextCaretMoved", "", static_cast<std::int32_t>(a11y::character_offset(target.text->value, target.text->caret)), "i", std::int32_t{0});
            }

            break;
        case a11y::property::selection:
            emit(change.target, object_events, "TextSelectionChanged", "", 0, "i", std::int32_t{0});
            break;
        case a11y::property::sort:
            // Orca reads the sort order when it reads the header.
            break;
        case a11y::property::text_attributes:
            emit(change.target, object_events, "TextAttributesChanged", "", 0, "i", std::int32_t{0});
            break;
        case a11y::property::active_descendant:
            if (target.active_descendant && tree_.find(*target.active_descendant)) {
                emit(change.target, object_events, "ActiveDescendantChanged", "", 0, "(so)", unique_name_.c_str(), path_of(*target.active_descendant).c_str());
            }

            break;
        }
    }

    void send(const a11y::text_change& change) {
        const a11y::node& target = *tree_.find(change.target);
        const auto start = static_cast<std::int32_t>(a11y::character_offset(target.text ? std::string_view(target.text->value) : std::string_view(), change.start));
        const auto length = [](std::string_view text) { return static_cast<std::int32_t>(a11y::character_offset(text, text.size())); };

        if (!change.removed.empty()) {
            emit_details(change.target, object_events, "TextChanged", "delete", start, length(change.removed), "s", change.removed.c_str());
        }

        if (!change.inserted.empty()) {
            emit_details(change.target, object_events, "TextChanged", "insert", start, length(change.inserted), "s", change.inserted.c_str());
        }
    }

    void send(const a11y::state_change& change) {
        const auto state = [&](const char* name, bool on) { emit(change.target, object_events, "StateChanged", name, on ? 1 : 0, "i", std::int32_t{0}); };
        switch (change.state) {
        case a11y::state::focused:
            state("focused", change.on);
            break;
        case a11y::state::focusable:
            state("focusable", change.on);
            break;
        case a11y::state::disabled:
            state("enabled", !change.on);
            state("sensitive", !change.on);
            break;
        case a11y::state::checked:
            state("checked", change.on);
            break;
        case a11y::state::mixed:
            state("indeterminate", change.on);
            break;
        case a11y::state::modal:
            state("modal", change.on);
            break;
        case a11y::state::expanded:
            state("expanded", change.on);
            break;
        case a11y::state::selected:
            state("selected", change.on);

            if (const auto parent = tree_.parent(change.target); parent && change.on && tree_.find(*parent)->role == a11y::role::tab_list) {
                emit(*parent, object_events, "SelectionChanged", "", 0, "i", std::int32_t{0});
            } else if (parent && tree_.find(*parent)->selection && !std::ranges::contains(selection_changes_, *parent)) {
                selection_changes_.push_back(*parent);
            }

            break;
        case a11y::state::showing:
            state("showing", change.on);
            break;
        case a11y::state::read_only:
            state("read-only", change.on);
            state("editable", !change.on);
            break;
        case a11y::state::invalid_entry:
            state("invalid-entry", change.on);
            break;
        case a11y::state::active: {
            state("active", change.on);
            // Screen readers follow the active window by these events.
            const a11y::node& target = *tree_.find(change.target);

            if (is_window(target.role)) {
                emit(change.target, window_events, change.on ? "Activate" : "Deactivate", "", 0, "s", target.name.c_str());
            }

            break;
        }
        }
    }

    sd_bus* bus_ = nullptr;
    sd_bus_slot* objects_ = nullptr;
    sd_bus_slot* embed_ = nullptr;
    std::function<a11y::tree_update()> build_tree_;
    std::string unique_name_;
    std::vector<std::pair<a11y::node_id, a11y::embedded_tree>> embedded_;
    std::string parent_name_;
    std::string parent_path_;
    std::unordered_map<a11y::node_id, native_window_token> windows_;
    a11y::tree tree_;
    std::vector<a11y::action_request> requests_;
    std::vector<a11y::node_id> selection_changes_;
    std::int32_t application_id_ = 0;
    bool active_ = false;
    bool broken_ = false;
};

// The accessibility bus is separate from the session bus, which tells where it is.
std::expected<std::string, std::string> accessibility_bus_address() {
    if (const char* address = std::getenv("AT_SPI_BUS_ADDRESS"); address && *address) {
        return address;
    }

    sd_bus* session = nullptr;

    if (const int status = sd_bus_open_user(&session); status < 0) {
        return std::unexpected(std::format("Can't connect to the session bus: {}", std::generic_category().message(-status)));
    }

    sd_bus_message* call = nullptr;
    sd_bus_message* reply = nullptr;
    sd_bus_error error{};
    const char* address = nullptr;
    int status = sd_bus_message_new_method_call(session, &call, "org.a11y.Bus", "/org/a11y/bus", "org.a11y.Bus", "GetAddress");

    if (status >= 0) {
        status = sd_bus_call(session, call, address_timeout_microseconds, &error, &reply);
    }

    if (status >= 0) {
        status = sd_bus_message_read(reply, "s", &address);
    }

    std::expected<std::string, std::string> result =
        status >= 0 ? std::expected<std::string, std::string>(address)
                    : std::unexpected(std::format("Can't find the accessibility bus: {}", error.message ? error.message : std::generic_category().message(-status)));
    sd_bus_error_free(&error);
    sd_bus_message_unref(reply);
    sd_bus_message_unref(call);
    sd_bus_flush_close_unref(session);
    return result;
}

}

std::expected<std::unique_ptr<accessibility_backend>, std::string> connect_accessibility(std::function<a11y::tree_update()> build_tree) {
    const auto address = accessibility_bus_address();

    if (!address) {
        return std::unexpected(address.error());
    }

    sd_bus* bus = nullptr;
    int status = sd_bus_new(&bus);

    if (status >= 0) {
        status = sd_bus_set_address(bus, address->c_str());
    }

    if (status >= 0) {
        status = sd_bus_set_bus_client(bus, 1);
    }

    if (status >= 0) {
        status = sd_bus_start(bus);
    }

    if (status < 0) {
        sd_bus_flush_close_unref(bus);
        return std::unexpected(std::format("Can't connect to the accessibility bus: {}", std::generic_category().message(-status)));
    }

    auto bridge = std::make_unique<atspi_bridge>(bus, std::move(build_tree));

    if (auto started = bridge->start(); !started) {
        return std::unexpected(std::move(started).error());
    }

    return bridge;
}

}
