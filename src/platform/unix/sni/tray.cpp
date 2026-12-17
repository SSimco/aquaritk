module;

#include <poll.h>
#include <unistd.h>

#include "aqr_sd_bus.h"

module aqr.platform;

import std;

namespace aqr::detail {

namespace {

constexpr const char* item_path = "/StatusNotifierItem";
constexpr const char* menu_path = "/MenuBar";
constexpr std::string_view item_interface = "org.kde.StatusNotifierItem";
constexpr std::string_view menu_interface = "com.canonical.dbusmenu";
constexpr const char* watcher_service = "org.kde.StatusNotifierWatcher";
constexpr const char* watcher_path = "/StatusNotifierWatcher";
constexpr const char* watcher_interface = "org.kde.StatusNotifierWatcher";
constexpr std::string_view properties_interface = "org.freedesktop.DBus.Properties";
constexpr std::string_view introspectable_interface = "org.freedesktop.DBus.Introspectable";
constexpr std::uint32_t dbusmenu_version = 3;

constexpr std::array item_properties = {
    "Category",
    "Id",
    "Title",
    "Status",
    "WindowId",
    "IconThemePath",
    "IconName",
    "IconPixmap",
    "OverlayIconName",
    "OverlayIconPixmap",
    "AttentionIconName",
    "AttentionIconPixmap",
    "AttentionMovieName",
    "ToolTip",
    "ItemIsMenu",
    "Menu",
};

constexpr std::array menu_properties = {"Version", "TextDirection", "Status", "IconThemePath"};

constexpr const char* item_introspection = R"xml(<!DOCTYPE node PUBLIC "-//freedesktop//DTD D-BUS Object Introspection 1.0//EN"
 "http://www.freedesktop.org/standards/dbus/1.0/introspect.dtd">
<node>
 <interface name="org.kde.StatusNotifierItem">
  <property name="Category" type="s" access="read"/>
  <property name="Id" type="s" access="read"/>
  <property name="Title" type="s" access="read"/>
  <property name="Status" type="s" access="read"/>
  <property name="WindowId" type="i" access="read"/>
  <property name="IconThemePath" type="s" access="read"/>
  <property name="IconName" type="s" access="read"/>
  <property name="IconPixmap" type="a(iiay)" access="read"/>
  <property name="OverlayIconName" type="s" access="read"/>
  <property name="OverlayIconPixmap" type="a(iiay)" access="read"/>
  <property name="AttentionIconName" type="s" access="read"/>
  <property name="AttentionIconPixmap" type="a(iiay)" access="read"/>
  <property name="AttentionMovieName" type="s" access="read"/>
  <property name="ToolTip" type="(sa(iiay)ss)" access="read"/>
  <property name="ItemIsMenu" type="b" access="read"/>
  <property name="Menu" type="o" access="read"/>
  <method name="ContextMenu"><arg name="x" type="i" direction="in"/><arg name="y" type="i" direction="in"/></method>
  <method name="Activate"><arg name="x" type="i" direction="in"/><arg name="y" type="i" direction="in"/></method>
  <method name="SecondaryActivate"><arg name="x" type="i" direction="in"/><arg name="y" type="i" direction="in"/></method>
  <method name="Scroll"><arg name="delta" type="i" direction="in"/><arg name="orientation" type="s" direction="in"/></method>
  <signal name="NewTitle"/>
  <signal name="NewIcon"/>
  <signal name="NewAttentionIcon"/>
  <signal name="NewOverlayIcon"/>
  <signal name="NewToolTip"/>
  <signal name="NewStatus"><arg name="status" type="s"/></signal>
 </interface>
 <interface name="org.freedesktop.DBus.Properties">
  <method name="Get"><arg type="s" direction="in"/><arg type="s" direction="in"/><arg type="v" direction="out"/></method>
  <method name="GetAll"><arg type="s" direction="in"/><arg type="a{sv}" direction="out"/></method>
 </interface>
 <interface name="org.freedesktop.DBus.Introspectable">
  <method name="Introspect"><arg type="s" direction="out"/></method>
 </interface>
</node>
)xml";

constexpr const char* menu_introspection = R"xml(<!DOCTYPE node PUBLIC "-//freedesktop//DTD D-BUS Object Introspection 1.0//EN"
 "http://www.freedesktop.org/standards/dbus/1.0/introspect.dtd">
<node>
 <interface name="com.canonical.dbusmenu">
  <property name="Version" type="u" access="read"/>
  <property name="TextDirection" type="s" access="read"/>
  <property name="Status" type="s" access="read"/>
  <property name="IconThemePath" type="as" access="read"/>
  <method name="GetLayout">
   <arg name="parentId" type="i" direction="in"/>
   <arg name="recursionDepth" type="i" direction="in"/>
   <arg name="propertyNames" type="as" direction="in"/>
   <arg name="revision" type="u" direction="out"/>
   <arg name="layout" type="(ia{sv}av)" direction="out"/>
  </method>
  <method name="GetGroupProperties">
   <arg name="ids" type="ai" direction="in"/>
   <arg name="propertyNames" type="as" direction="in"/>
   <arg name="properties" type="a(ia{sv})" direction="out"/>
  </method>
  <method name="GetProperty">
   <arg name="id" type="i" direction="in"/>
   <arg name="name" type="s" direction="in"/>
   <arg name="value" type="v" direction="out"/>
  </method>
  <method name="Event">
   <arg name="id" type="i" direction="in"/>
   <arg name="eventId" type="s" direction="in"/>
   <arg name="data" type="v" direction="in"/>
   <arg name="timestamp" type="u" direction="in"/>
  </method>
  <method name="EventGroup">
   <arg name="events" type="a(isvu)" direction="in"/>
   <arg name="idErrors" type="ai" direction="out"/>
  </method>
  <method name="AboutToShow">
   <arg name="id" type="i" direction="in"/>
   <arg name="needUpdate" type="b" direction="out"/>
  </method>
  <method name="AboutToShowGroup">
   <arg name="ids" type="ai" direction="in"/>
   <arg name="updatesNeeded" type="ai" direction="out"/>
   <arg name="idErrors" type="ai" direction="out"/>
  </method>
  <signal name="ItemsPropertiesUpdated">
   <arg name="updatedProps" type="a(ia{sv})"/>
   <arg name="removedProps" type="a(ias)"/>
  </signal>
  <signal name="LayoutUpdated"><arg name="revision" type="u"/><arg name="parent" type="i"/></signal>
  <signal name="ItemActivationRequested"><arg name="id" type="i"/><arg name="timestamp" type="u"/></signal>
 </interface>
 <interface name="org.freedesktop.DBus.Properties">
  <method name="Get"><arg type="s" direction="in"/><arg type="s" direction="in"/><arg type="v" direction="out"/></method>
  <method name="GetAll"><arg type="s" direction="in"/><arg type="a{sv}" direction="out"/></method>
 </interface>
 <interface name="org.freedesktop.DBus.Introspectable">
  <method name="Introspect"><arg type="s" direction="out"/></method>
 </interface>
</node>
)xml";

std::string error_text(int status) { return std::generic_category().message(-status); }

const char* status_name(tray_status status) {
    switch (status) {
    case tray_status::passive:
        return "Passive";
    case tray_status::needs_attention:
        return "NeedsAttention";
    case tray_status::active:
        break;
    }

    return "Active";
}

// dbusmenu reads an underscore as the mark of an access key, and two as a literal one.
std::string menu_label(std::string_view text) {
    std::string label;

    for (const char character : text) {
        label += character;

        if (character == '_') {
            label += '_';
        }
    }

    return label;
}

template <class Build>
int reply_with(sd_bus_message* call, Build&& build) {
    sd_bus_message* reply = nullptr;
    int status = sd_bus_message_new_method_return(call, &reply);

    if (status >= 0) {
        status = build(reply);
    }

    if (status >= 0) {
        status = sd_bus_send(nullptr, reply, nullptr);
    }

    sd_bus_message_unref(reply);
    return status < 0 ? status : 1;
}

int append_pixmaps(sd_bus_message* message, const std::vector<tray_pixmap>& pixmaps) {
    int status = sd_bus_message_open_container(message, 'a', "(iiay)");

    for (const auto& pixmap : pixmaps) {
        if (status < 0) {
            break;
        }

        status = sd_bus_message_open_container(message, 'r', "iiay");

        if (status >= 0) {
            status = sd_bus_message_append(message, "ii", pixmap.width, pixmap.height);
        }

        if (status >= 0) {
            status = sd_bus_message_append_array(message, 'y', pixmap.argb.data(), pixmap.argb.size());
        }

        if (status >= 0) {
            status = sd_bus_message_close_container(message);
        }
    }

    return status < 0 ? status : sd_bus_message_close_container(message);
}

// dbusmenu names keys as X keysyms do, and modifiers as GTK does.
std::string keysym_name(key value) {
    constexpr std::array<std::string_view, 32> punctuation = {
        "exclam",
        "quotedbl",
        "numbersign",
        "dollar",
        "percent",
        "ampersand",
        "apostrophe",
        "parenleft",
        "parenright",
        "asterisk",
        "plus",
        "comma",
        "minus",
        "period",
        "slash",
        "colon",
        "semicolon",
        "less",
        "equal",
        "greater",
        "question",
        "at",
        "bracketleft",
        "backslash",
        "bracketright",
        "asciicircum",
        "underscore",
        "grave",
        "braceleft",
        "bar",
        "braceright",
        "asciitilde",
    };
    const auto index = std::to_underlying(value);

    if (value >= key::a && value <= key::z) {
        return std::string(1, static_cast<char>('a' + (index - std::to_underlying(key::a))));
    }

    if (value >= key::digit_0 && value <= key::digit_9) {
        return std::string(1, static_cast<char>('0' + (index - std::to_underlying(key::digit_0))));
    }

    if (value >= key::f1 && value <= key::f24) {
        return std::format("F{}", index - std::to_underlying(key::f1) + 1);
    }

    if (value >= key::exclamation && value <= key::tilde) {
        return std::string(punctuation.at(index - std::to_underlying(key::exclamation)));
    }

    switch (value) {
    case key::backspace:
        return "BackSpace";
    case key::del:
        return "Delete";
    case key::enter:
        return "Return";
    case key::escape:
        return "Escape";
    case key::tab:
        return "Tab";
    case key::space:
        return "space";
    case key::left:
        return "Left";
    case key::right:
        return "Right";
    case key::up:
        return "Up";
    case key::down:
        return "Down";
    case key::home:
        return "Home";
    case key::end:
        return "End";
    case key::page_up:
        return "Page_Up";
    case key::page_down:
        return "Page_Down";
    case key::insert:
        return "Insert";
    case key::menu:
        return "Menu";
    case key::print_screen:
        return "Print";
    case key::pause:
        return "Pause";
    default:
        return "";
    }
}

std::vector<std::string> shortcut_names(key value, key_modifiers modifiers) {
    std::vector<std::string> names;

    if (modifiers.control) {
        names.emplace_back("Control");
    }

    if (modifiers.alt) {
        names.emplace_back("Alt");
    }

    if (modifiers.shift) {
        names.emplace_back("Shift");
    }

    if (modifiers.super) {
        names.emplace_back("Super");
    }

    names.push_back(keysym_name(value));
    return names;
}

std::vector<const char*> property_names(const tray_menu_entry& entry) {
    if (entry.id == 0) {
        return {"children-display"};
    }

    std::vector<const char*> names{entry.kind == tray_entry_kind::separator ? "type" : "label"};

    if (!entry.enabled) {
        names.push_back("enabled");
    }

    if (!entry.visible) {
        names.push_back("visible");
    }

    if (entry.kind == tray_entry_kind::check || entry.kind == tray_entry_kind::radio) {
        names.push_back("toggle-type");
        names.push_back("toggle-state");
    }

    if (entry.kind == tray_entry_kind::submenu) {
        names.push_back("children-display");
    }

    if (entry.shortcut != key::unknown) {
        names.push_back("shortcut");
    }

    if (!entry.icon_png.empty()) {
        names.push_back("icon-data");
    }

    return names;
}

// dbusmenu clients retain omitted properties when applying an update.
std::vector<const char*> updated_property_names(const tray_menu_entry& entry) {
    auto names = property_names(entry);

    for (const char* name : {"enabled", "visible"}) {
        if (entry.id != 0 && !std::ranges::contains(names, std::string_view(name), [](const char* each) { return std::string_view(each); })) {
            names.push_back(name);
        }
    }

    return names;
}

int append_entry_value(sd_bus_message* message, const tray_menu_entry& entry, std::string_view name) {
    if (!std::ranges::contains(updated_property_names(entry), name, [](const char* each) { return std::string_view(each); })) {
        return 0;
    }

    if (name == "children-display") {
        return sd_bus_message_append(message, "v", "s", "submenu");
    }

    if (name == "type") {
        return sd_bus_message_append(message, "v", "s", "separator");
    }

    if (name == "label") {
        return sd_bus_message_append(message, "v", "s", menu_label(entry.label).c_str());
    }

    if (name == "enabled") {
        return sd_bus_message_append(message, "v", "b", entry.enabled ? 1 : 0);
    }

    if (name == "visible") {
        return sd_bus_message_append(message, "v", "b", entry.visible ? 1 : 0);
    }

    if (name == "toggle-type") {
        return sd_bus_message_append(message, "v", "s", entry.kind == tray_entry_kind::check ? "checkmark" : "radio");
    }

    if (name == "toggle-state") {
        return sd_bus_message_append(message, "v", "i", entry.checked ? 1 : 0);
    }

    if (name == "icon-data") {
        int status = sd_bus_message_open_container(message, 'v', "ay");

        if (status >= 0) {
            status = sd_bus_message_append_array(message, 'y', entry.icon_png.data(), entry.icon_png.size());
        }

        return status < 0 ? status : sd_bus_message_close_container(message);
    }

    int status = sd_bus_message_open_container(message, 'v', "aas");

    if (status >= 0) {
        status = sd_bus_message_open_container(message, 'a', "as");
    }

    if (status >= 0) {
        status = sd_bus_message_open_container(message, 'a', "s");
    }

    for (const auto& name : shortcut_names(entry.shortcut, entry.shortcut_modifiers)) {
        if (status >= 0) {
            status = sd_bus_message_append(message, "s", name.c_str());
        }
    }

    for (int level = 0; level < 3 && status >= 0; ++level) {
        status = sd_bus_message_close_container(message);
    }

    return status;
}

int append_entry_properties(
    sd_bus_message* message, const tray_menu_entry& entry, const std::vector<std::string>& names, bool update = false
) {
    int status = sd_bus_message_open_container(message, 'a', "{sv}");

    for (const char* name : update ? updated_property_names(entry) : property_names(entry)) {
        if (status < 0) {
            break;
        }

        if (!names.empty() && !std::ranges::contains(names, std::string_view(name))) {
            continue;
        }

        status = sd_bus_message_open_container(message, 'e', "sv");

        if (status >= 0) {
            status = sd_bus_message_append(message, "s", name);
        }

        if (status >= 0) {
            status = append_entry_value(message, entry, name);
        }

        if (status >= 0) {
            status = sd_bus_message_close_container(message);
        }
    }

    return status < 0 ? status : sd_bus_message_close_container(message);
}

// A depth below 0 includes every level.
int append_layout(sd_bus_message* message, const tray_menu_entry& entry, int depth, const std::vector<std::string>& names) {
    int status = sd_bus_message_open_container(message, 'r', "ia{sv}av");

    if (status >= 0) {
        status = sd_bus_message_append(message, "i", entry.id);
    }

    if (status >= 0) {
        status = append_entry_properties(message, entry, names);
    }

    if (status >= 0) {
        status = sd_bus_message_open_container(message, 'a', "v");
    }

    if (depth != 0) {
        for (const auto& child : entry.children) {
            if (status < 0) {
                break;
            }

            status = sd_bus_message_open_container(message, 'v', "(ia{sv}av)");

            if (status >= 0) {
                status = append_layout(message, child, depth - 1, names);
            }

            if (status >= 0) {
                status = sd_bus_message_close_container(message);
            }
        }
    }

    if (status >= 0) {
        status = sd_bus_message_close_container(message);
    }

    return status < 0 ? status : sd_bus_message_close_container(message);
}

bool same_layout(const std::vector<tray_menu_entry>& first, const std::vector<tray_menu_entry>& second) {
    return std::ranges::equal(first, second, [](const tray_menu_entry& left, const tray_menu_entry& right) {
        return left.id == right.id && left.kind == right.kind && same_layout(left.children, right.children);
    });
}

bool same_properties(tray_menu_entry first, tray_menu_entry second) {
    first.children.clear();
    second.children.clear();
    return first == second;
}

struct property_change {
    const tray_menu_entry* entry = nullptr;
    std::vector<const char*> removed;
};

void changed_entries(
    const std::vector<tray_menu_entry>& previous, const std::vector<tray_menu_entry>& next, const std::set<std::int32_t>& resend,
    std::vector<property_change>& into
) {
    for (const auto& [old_entry, new_entry] : std::views::zip(previous, next)) {
        if (!same_properties(old_entry, new_entry) || resend.contains(new_entry.id)) {
            property_change change{.entry = &new_entry, .removed = {}};
            const auto kept = updated_property_names(new_entry);

            for (const char* name : property_names(old_entry)) {
                if (!std::ranges::contains(kept, std::string_view(name), [](const char* each) { return std::string_view(each); })) {
                    change.removed.push_back(name);
                }
            }

            into.push_back(std::move(change));
        }

        changed_entries(old_entry.children, new_entry.children, resend, into);
    }
}

int append_property_changes(sd_bus_message* message, const std::vector<property_change>& changes) {
    int status = sd_bus_message_open_container(message, 'a', "(ia{sv})");

    for (const auto& change : changes) {
        if (status >= 0) {
            status = sd_bus_message_open_container(message, 'r', "ia{sv}");
        }

        if (status >= 0) {
            status = sd_bus_message_append(message, "i", change.entry->id);
        }

        if (status >= 0) {
            status = append_entry_properties(message, *change.entry, {}, true);
        }

        if (status >= 0) {
            status = sd_bus_message_close_container(message);
        }
    }

    if (status >= 0) {
        status = sd_bus_message_close_container(message);
    }

    if (status >= 0) {
        status = sd_bus_message_open_container(message, 'a', "(ias)");
    }

    for (const auto& change : changes) {
        if (change.removed.empty() || status < 0) {
            continue;
        }

        status = sd_bus_message_open_container(message, 'r', "ias");

        if (status >= 0) {
            status = sd_bus_message_append(message, "i", change.entry->id);
        }

        if (status >= 0) {
            status = sd_bus_message_open_container(message, 'a', "s");
        }

        for (const char* name : change.removed) {
            if (status >= 0) {
                status = sd_bus_message_append(message, "s", name);
            }
        }

        if (status >= 0) {
            status = sd_bus_message_close_container(message);
        }

        if (status >= 0) {
            status = sd_bus_message_close_container(message);
        }
    }

    return status < 0 ? status : sd_bus_message_close_container(message);
}

const tray_menu_entry* find_entry(const tray_menu_entry& from, std::int32_t id) {
    if (from.id == id) {
        return &from;
    }

    for (const auto& child : from.children) {
        if (const auto* found = find_entry(child, id)) {
            return found;
        }
    }

    return nullptr;
}

int read_strings(sd_bus_message* message, std::vector<std::string>& into) {
    char** strings = nullptr;
    const int status = sd_bus_message_read_strv(message, &strings);

    if (status < 0) {
        return status;
    }

    for (char** each = strings; each && *each; ++each) {
        into.emplace_back(*each);
        std::free(*each);
    }

    std::free(static_cast<void*>(strings));
    return status;
}

int read_ids(sd_bus_message* message, std::vector<std::int32_t>& into) {
    const void* data = nullptr;
    std::size_t size = 0;
    const int status = sd_bus_message_read_array(message, 'i', &data, &size);

    if (status >= 0 && size > 0) {
        const auto* ids = static_cast<const std::int32_t*>(data);
        into.assign(ids, ids + size / sizeof(std::int32_t));
    }

    return status;
}

class sni_tray final : public tray_backend {
public:
    sni_tray(sd_bus* bus, tray_appearance appearance) : bus_(bus), appearance_(std::move(appearance)) {
        root_.kind = tray_entry_kind::submenu;
    }

    sni_tray(const sni_tray&) = delete;
    sni_tray& operator=(const sni_tray&) = delete;

    ~sni_tray() override {
        for (sd_bus_slot* slot : {item_slot_, menu_slot_, owner_match_, watcher_match_, register_call_, host_query_}) {
            sd_bus_slot_unref(slot);
        }

        sd_bus_flush_close_unref(bus_);
    }

    std::expected<void, std::string> start() {
        const char* unique = nullptr;

        if (const int status = sd_bus_get_unique_name(bus_, &unique); status < 0) {
            return std::unexpected(std::format("Can't join the session bus: {}", error_text(status)));
        }

        if (const int status = sd_bus_add_object(bus_, &item_slot_, item_path, handle_item, this); status < 0) {
            return std::unexpected(std::format("Can't serve the tray icon: {}", error_text(status)));
        }

        if (const int status = sd_bus_add_object(bus_, &menu_slot_, menu_path, handle_menu, this); status < 0) {
            return std::unexpected(std::format("Can't serve the tray menu: {}", error_text(status)));
        }

        static std::atomic<int> instances = 0;
        const auto name = std::format("org.kde.StatusNotifierItem-{}-{}", getpid(), ++instances);

        // A sandbox may forbid the name, and watchers also take the unique name with the item's path.
        service_ = sd_bus_request_name(bus_, name.c_str(), 0) >= 0 ? name : unique;

        const auto owner_rule = std::format(
            "type='signal',sender='org.freedesktop.DBus',path='/org/freedesktop/DBus',interface='org.freedesktop.DBus',"
            "member='NameOwnerChanged',arg0='{}'",
            watcher_service
        );

        if (const int status = sd_bus_add_match(bus_, &owner_match_, owner_rule.c_str(), handle_owner, this); status < 0) {
            return std::unexpected(std::format("Can't watch for a tray host: {}", error_text(status)));
        }

        if (const int status = sd_bus_match_signal(bus_, &watcher_match_, nullptr, watcher_path, watcher_interface, nullptr, handle_watcher, this);
            status < 0) {
            return std::unexpected(std::format("Can't watch for a tray host: {}", error_text(status)));
        }

        register_item();
        sd_bus_flush(bus_);
        return {};
    }

    void set_appearance(const tray_appearance& appearance) override {
        const tray_appearance previous = std::exchange(appearance_, appearance);

        if (previous.title != appearance_.title) {
            emit("NewTitle");
        }

        if (previous.icon_name != appearance_.icon_name || previous.icon != appearance_.icon) {
            emit("NewIcon");
        }

        if (previous.tooltip != appearance_.tooltip) {
            emit("NewToolTip");
        }

        if (previous.status != appearance_.status && !broken_) {
            sd_bus_emit_signal(bus_, item_path, std::string(item_interface).c_str(), "NewStatus", "s", status_name(appearance_.status));
        }

        flush();
    }

    // Clients can toggle check and radio items locally. They fetch layouts only for visible menus.
    // Property updates must report each changed item.
    void set_menu(std::vector<tray_menu_entry> entries) override {
        const auto resend = std::exchange(clicked_, {});

        if (entries == root_.children && resend.empty()) {
            return;
        }

        if (!same_layout(entries, root_.children)) {
            root_.children = std::move(entries);
            ++revision_;

            if (!broken_) {
                sd_bus_emit_signal(bus_, menu_path, std::string(menu_interface).c_str(), "LayoutUpdated", "ui", revision_, 0);
            }

            flush();
            return;
        }

        const auto previous = std::exchange(root_.children, std::move(entries));
        std::vector<property_change> changes;
        changed_entries(previous, root_.children, resend, changes);

        if (changes.empty() || broken_) {
            return;
        }

        sd_bus_message* signal = nullptr;
        int status = sd_bus_message_new_signal(bus_, &signal, menu_path, std::string(menu_interface).c_str(), "ItemsPropertiesUpdated");

        if (status >= 0) {
            status = append_property_changes(signal, changes);
        }

        if (status >= 0) {
            sd_bus_send(bus_, signal, nullptr);
        }

        sd_bus_message_unref(signal);
        flush();
    }

    bool available() const override { return registered_ && host_registered_ && !broken_; }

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

        return std::chrono::steady_clock::time_point(std::chrono::microseconds(timeout));
    }

    std::vector<tray_request> dispatch() override {
        if (!broken_) {
            int status = 0;

            while ((status = sd_bus_process(bus_, nullptr)) > 0) {
            }

            if (status < 0) {
                broken_ = true;
                announce_availability();
            }
        }

        return std::exchange(requests_, {});
    }

private:
    void flush() {
        if (!broken_ && sd_bus_flush(bus_) < 0) {
            broken_ = true;
        }
    }

    void emit(const char* member) {
        if (!broken_) {
            sd_bus_emit_signal(bus_, item_path, std::string(item_interface).c_str(), member, nullptr);
        }
    }

    void announce_availability() {
        if (std::exchange(announced_, available()) != available()) {
            requests_.push_back({.kind = tray_request_kind::availability});
        }
    }

    void register_item() {
        register_call_ = sd_bus_slot_unref(register_call_);
        sd_bus_call_method_async(
            bus_, &register_call_, watcher_service, watcher_path, watcher_interface, "RegisterStatusNotifierItem", handle_registered, this, "s",
            service_.c_str()
        );
    }

    void query_host() {
        host_query_ = sd_bus_slot_unref(host_query_);
        sd_bus_call_method_async(
            bus_, &host_query_, watcher_service, watcher_path, std::string(properties_interface).c_str(), "Get", handle_host, this, "ss",
            watcher_interface, "IsStatusNotifierHostRegistered"
        );
    }

    static int handle_registered(sd_bus_message* reply, void* data, sd_bus_error*) {
        auto& self = *static_cast<sni_tray*>(data);
        self.register_call_ = sd_bus_slot_unref(self.register_call_);
        self.registered_ = !sd_bus_message_is_method_error(reply, nullptr);

        if (self.registered_) {
            self.query_host();
        }

        self.announce_availability();
        return 0;
    }

    static int handle_host(sd_bus_message* reply, void* data, sd_bus_error*) {
        auto& self = *static_cast<sni_tray*>(data);
        self.host_query_ = sd_bus_slot_unref(self.host_query_);
        int registered = 1;

        if (!sd_bus_message_is_method_error(reply, nullptr)) {
            sd_bus_message_read(reply, "v", "b", &registered);
        }

        self.host_registered_ = registered != 0;
        self.announce_availability();
        return 0;
    }

    static int handle_owner(sd_bus_message* message, void* data, sd_bus_error*) {
        auto& self = *static_cast<sni_tray*>(data);
        const char* name = nullptr;
        const char* old_owner = nullptr;
        const char* new_owner = nullptr;

        if (sd_bus_message_read(message, "sss", &name, &old_owner, &new_owner) < 0 || std::string_view(name) != watcher_service) {
            return 0;
        }

        self.registered_ = false;

        if (new_owner && *new_owner) {
            self.register_item();
        }

        self.announce_availability();
        return 0;
    }

    static int handle_watcher(sd_bus_message* message, void* data, sd_bus_error*) {
        auto& self = *static_cast<sni_tray*>(data);
        const std::string_view member = sd_bus_message_get_member(message);

        if (member == "StatusNotifierHostRegistered") {
            self.host_registered_ = true;
            self.announce_availability();
        } else if (member == "StatusNotifierHostUnregistered") {
            self.query_host();
        }

        return 0;
    }

    static int handle_item(sd_bus_message* call, void* data, sd_bus_error* error) {
        auto& self = *static_cast<sni_tray*>(data);

        if (!sd_bus_message_is_method_call(call, nullptr, nullptr)) {
            return 0;
        }

        const std::string_view interface = sd_bus_message_get_interface(call) ? sd_bus_message_get_interface(call) : "";
        const std::string_view member = sd_bus_message_get_member(call);

        if (interface == introspectable_interface && member == "Introspect") {
            return reply_with(call, [](sd_bus_message* reply) { return sd_bus_message_append(reply, "s", item_introspection); });
        }

        if (interface == properties_interface) {
            return self.handle_properties(call, member, item_interface, item_properties, error, &sni_tray::append_item_property);
        }

        if (interface != item_interface && !interface.empty()) {
            return 0;
        }

        if (member == "Activate" || member == "SecondaryActivate" || member == "ContextMenu") {
            if (member != "ContextMenu") {
                self.requests_.push_back({.kind = member == "Activate" ? tray_request_kind::activate : tray_request_kind::secondary_activate});
            }

            return reply_with(call, [](sd_bus_message*) { return 0; });
        }

        if (member == "Scroll") {
            std::int32_t delta = 0;
            const char* orientation = nullptr;

            if (const int status = sd_bus_message_read(call, "is", &delta, &orientation); status < 0) {
                return status;
            }

            self.requests_.push_back({
                .kind = tray_request_kind::scroll,
                .entry = 0,
                .delta = delta,
                .horizontal = std::string_view(orientation) == "horizontal",
            });
            return reply_with(call, [](sd_bus_message*) { return 0; });
        }

        return 0;
    }

    static int handle_menu(sd_bus_message* call, void* data, sd_bus_error* error) {
        auto& self = *static_cast<sni_tray*>(data);

        if (!sd_bus_message_is_method_call(call, nullptr, nullptr)) {
            return 0;
        }

        const std::string_view interface = sd_bus_message_get_interface(call) ? sd_bus_message_get_interface(call) : "";
        const std::string_view member = sd_bus_message_get_member(call);

        if (interface == introspectable_interface && member == "Introspect") {
            return reply_with(call, [](sd_bus_message* reply) { return sd_bus_message_append(reply, "s", menu_introspection); });
        }

        if (interface == properties_interface) {
            return self.handle_properties(call, member, menu_interface, menu_properties, error, &sni_tray::append_menu_property);
        }

        if (interface != menu_interface && !interface.empty()) {
            return 0;
        }

        if (member == "GetLayout") {
            return self.get_layout(call, error);
        }

        if (member == "GetGroupProperties") {
            return self.get_group_properties(call);
        }

        if (member == "GetProperty") {
            return self.get_property(call, error);
        }

        if (member == "Event") {
            return self.event(call);
        }

        if (member == "EventGroup") {
            return self.event_group(call);
        }

        if (member == "AboutToShow") {
            return reply_with(call, [](sd_bus_message* reply) { return sd_bus_message_append(reply, "b", 0); });
        }

        if (member == "AboutToShowGroup") {
            return reply_with(call, [](sd_bus_message* reply) {
                const int status = sd_bus_message_append_array(reply, 'i', nullptr, 0);
                return status < 0 ? status : sd_bus_message_append_array(reply, 'i', nullptr, 0);
            });
        }

        return 0;
    }

    template <std::size_t Count>
    int handle_properties(
        sd_bus_message* call, std::string_view member, std::string_view served, const std::array<const char*, Count>& names, sd_bus_error* error,
        int (sni_tray::*append)(sd_bus_message*, std::string_view) const
    ) {
        const char* interface = nullptr;

        if (member == "Get") {
            const char* name = nullptr;

            if (const int status = sd_bus_message_read(call, "ss", &interface, &name); status < 0) {
                return status;
            }

            if (served != interface || !std::ranges::contains(names, std::string_view(name), [](const char* each) { return std::string_view(each); })) {
                return sd_bus_error_setf(error, SD_BUS_ERROR_UNKNOWN_PROPERTY, "No property %s", name);
            }

            return reply_with(call, [&](sd_bus_message* reply) { return (this->*append)(reply, name); });
        }

        if (member == "GetAll") {
            if (const int status = sd_bus_message_read(call, "s", &interface); status < 0) {
                return status;
            }

            const bool serves = served == interface;
            return reply_with(call, [&](sd_bus_message* reply) {
                int status = sd_bus_message_open_container(reply, 'a', "{sv}");

                for (const char* name : names) {
                    if (status < 0 || !serves) {
                        break;
                    }

                    status = sd_bus_message_open_container(reply, 'e', "sv");

                    if (status >= 0) {
                        status = sd_bus_message_append(reply, "s", name);
                    }

                    if (status >= 0) {
                        status = (this->*append)(reply, name);
                    }

                    if (status >= 0) {
                        status = sd_bus_message_close_container(reply);
                    }
                }

                return status < 0 ? status : sd_bus_message_close_container(reply);
            });
        }

        if (member == "Set") {
            return sd_bus_error_setf(error, SD_BUS_ERROR_PROPERTY_READ_ONLY, "The properties are read-only");
        }

        return 0;
    }

    int append_item_property(sd_bus_message* reply, std::string_view name) const {
        const auto text = [&](const std::string& value) { return sd_bus_message_append(reply, "v", "s", value.c_str()); };
        const auto pixmaps = [&](const std::vector<tray_pixmap>& value) {
            int status = sd_bus_message_open_container(reply, 'v', "a(iiay)");

            if (status >= 0) {
                status = append_pixmaps(reply, value);
            }

            return status < 0 ? status : sd_bus_message_close_container(reply);
        };

        if (name == "Category") {
            return text("ApplicationStatus");
        }

        if (name == "Id") {
            return text(appearance_.id);
        }

        if (name == "Title") {
            return text(appearance_.title);
        }

        if (name == "Status") {
            return text(status_name(appearance_.status));
        }

        if (name == "WindowId") {
            return sd_bus_message_append(reply, "v", "i", 0);
        }

        if (name == "IconName") {
            return text(appearance_.icon_name);
        }

        if (name == "IconPixmap") {
            return pixmaps(appearance_.icon);
        }

        if (name == "AttentionIconPixmap" || name == "OverlayIconPixmap") {
            return pixmaps({});
        }

        if (name == "ToolTip") {
            int status = sd_bus_message_open_container(reply, 'v', "(sa(iiay)ss)");

            if (status >= 0) {
                status = sd_bus_message_open_container(reply, 'r', "sa(iiay)ss");
            }

            if (status >= 0) {
                status = sd_bus_message_append(reply, "s", appearance_.icon_name.c_str());
            }

            if (status >= 0) {
                status = append_pixmaps(reply, appearance_.icon);
            }

            if (status >= 0) {
                status = sd_bus_message_append(reply, "ss", appearance_.tooltip.c_str(), "");
            }

            if (status >= 0) {
                status = sd_bus_message_close_container(reply);
            }

            return status < 0 ? status : sd_bus_message_close_container(reply);
        }

        if (name == "ItemIsMenu") {
            return sd_bus_message_append(reply, "v", "b", 0);
        }

        if (name == "Menu") {
            return sd_bus_message_append(reply, "v", "o", menu_path);
        }

        return text("");
    }

    int append_menu_property(sd_bus_message* reply, std::string_view name) const {
        if (name == "Version") {
            return sd_bus_message_append(reply, "v", "u", dbusmenu_version);
        }

        if (name == "TextDirection") {
            return sd_bus_message_append(reply, "v", "s", "ltr");
        }

        if (name == "Status") {
            return sd_bus_message_append(reply, "v", "s", "normal");
        }

        return sd_bus_message_append(reply, "v", "as", 0);
    }

    int get_layout(sd_bus_message* call, sd_bus_error* error) {
        std::int32_t parent = 0;
        std::int32_t depth = -1;
        std::vector<std::string> names;
        int status = sd_bus_message_read(call, "ii", &parent, &depth);

        if (status >= 0) {
            status = read_strings(call, names);
        }

        if (status < 0) {
            return status;
        }

        const auto* found = find_entry(root_, parent);

        if (!found) {
            return sd_bus_error_setf(error, SD_BUS_ERROR_INVALID_ARGS, "No menu item %d", parent);
        }

        return reply_with(call, [&](sd_bus_message* reply) {
            const int appended = sd_bus_message_append(reply, "u", revision_);
            return appended < 0 ? appended : append_layout(reply, *found, depth, names);
        });
    }

    int get_group_properties(sd_bus_message* call) {
        std::vector<std::int32_t> ids;
        std::vector<std::string> names;
        int status = read_ids(call, ids);

        if (status >= 0) {
            status = read_strings(call, names);
        }

        if (status < 0) {
            return status;
        }

        return reply_with(call, [&](sd_bus_message* reply) {
            int appended = sd_bus_message_open_container(reply, 'a', "(ia{sv})");

            for (const std::int32_t id : ids) {
                const auto* found = find_entry(root_, id);

                if (!found || appended < 0) {
                    continue;
                }

                appended = sd_bus_message_open_container(reply, 'r', "ia{sv}");

                if (appended >= 0) {
                    appended = sd_bus_message_append(reply, "i", id);
                }

                if (appended >= 0) {
                    appended = append_entry_properties(reply, *found, names);
                }

                if (appended >= 0) {
                    appended = sd_bus_message_close_container(reply);
                }
            }

            return appended < 0 ? appended : sd_bus_message_close_container(reply);
        });
    }

    int get_property(sd_bus_message* call, sd_bus_error* error) {
        std::int32_t id = 0;
        const char* name = nullptr;

        if (const int status = sd_bus_message_read(call, "is", &id, &name); status < 0) {
            return status;
        }

        const auto* found = find_entry(root_, id);

        if (!found) {
            return sd_bus_error_setf(error, SD_BUS_ERROR_INVALID_ARGS, "No menu item %d", id);
        }

        if (!std::ranges::contains(property_names(*found), std::string_view(name), [](const char* each) { return std::string_view(each); })) {
            return sd_bus_error_setf(error, SD_BUS_ERROR_UNKNOWN_PROPERTY, "No property %s", name);
        }

        return reply_with(call, [&](sd_bus_message* reply) { return append_entry_value(reply, *found, name); });
    }

    void clicked(std::int32_t id) {
        const auto* found = find_entry(root_, id);

        if (found && id != 0 && found->enabled && found->kind != tray_entry_kind::submenu && found->kind != tray_entry_kind::separator) {
            requests_.push_back({.kind = tray_request_kind::menu_click, .entry = id});
            clicked_.insert(id);
        }
    }

    int event(sd_bus_message* call) {
        std::int32_t id = 0;
        const char* name = nullptr;

        if (const int status = sd_bus_message_read(call, "is", &id, &name); status < 0) {
            return status;
        }

        if (std::string_view(name) == "clicked") {
            clicked(id);
        }

        return reply_with(call, [](sd_bus_message*) { return 0; });
    }

    int event_group(sd_bus_message* call) {
        std::vector<std::int32_t> unknown;
        int status = sd_bus_message_enter_container(call, 'a', "(isvu)");

        while (status >= 0 && (status = sd_bus_message_enter_container(call, 'r', "isvu")) > 0) {
            std::int32_t id = 0;
            const char* name = nullptr;
            status = sd_bus_message_read(call, "is", &id, &name);

            if (status >= 0) {
                if (!find_entry(root_, id)) {
                    unknown.push_back(id);
                } else if (std::string_view(name) == "clicked") {
                    clicked(id);
                }

                status = sd_bus_message_skip(call, "vu");
            }

            if (status >= 0) {
                status = sd_bus_message_exit_container(call);
            }
        }

        if (status >= 0) {
            status = sd_bus_message_exit_container(call);
        }

        if (status < 0) {
            return status;
        }

        return reply_with(call, [&](sd_bus_message* reply) {
            return sd_bus_message_append_array(reply, 'i', unknown.data(), unknown.size() * sizeof(std::int32_t));
        });
    }

    sd_bus* bus_ = nullptr;
    sd_bus_slot* item_slot_ = nullptr;
    sd_bus_slot* menu_slot_ = nullptr;
    sd_bus_slot* owner_match_ = nullptr;
    sd_bus_slot* watcher_match_ = nullptr;
    sd_bus_slot* register_call_ = nullptr;
    sd_bus_slot* host_query_ = nullptr;
    std::string service_;
    tray_appearance appearance_;
    tray_menu_entry root_;
    std::uint32_t revision_ = 1;
    std::set<std::int32_t> clicked_;
    std::vector<tray_request> requests_;
    bool registered_ = false;
    bool host_registered_ = false;
    bool announced_ = false;
    bool broken_ = false;
};

}

std::expected<std::unique_ptr<tray_backend>, std::string> connect_tray(const tray_appearance& appearance, const std::string& bus_address) {
    sd_bus* bus = nullptr;
    int status = 0;

    if (bus_address.empty()) {
        status = sd_bus_open_user(&bus);
    } else {
        status = sd_bus_new(&bus);

        if (status >= 0) {
            status = sd_bus_set_address(bus, bus_address.c_str());
        }

        if (status >= 0) {
            status = sd_bus_set_bus_client(bus, 1);
        }

        if (status >= 0) {
            status = sd_bus_start(bus);
        }
    }

    if (status < 0) {
        sd_bus_flush_close_unref(bus);
        return std::unexpected(std::format("Can't connect to the session bus: {}", error_text(status)));
    }

    auto tray = std::make_unique<sni_tray>(bus, appearance);

    if (auto started = tray->start(); !started) {
        return std::unexpected(std::move(started).error());
    }

    return tray;
}

}
