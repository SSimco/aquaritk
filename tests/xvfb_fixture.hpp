#pragma once

extern char** environ;

class xvfb_server {
public:
    explicit xvfb_server(std::vector<std::string> extra = {}) {
        std::array<int, 2> fds{};
        REQUIRE(pipe(fds.data()) == 0);
        fcntl(fds[0], F_SETFD, FD_CLOEXEC);
        std::vector<std::string> arguments = {"Xvfb", "-displayfd", std::to_string(fds[1]), "-nolisten", "tcp", "-screen", "0", "1280x800x24", "-noreset"};
        arguments.insert(arguments.end(), extra.begin(), extra.end());
        std::vector<char*> pointers;

        for (auto& argument : arguments) {
            pointers.push_back(argument.data());
        }

        pointers.push_back(nullptr);
        posix_spawn_file_actions_t actions;
        posix_spawn_file_actions_init(&actions);
        posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
        const int spawned = posix_spawnp(&pid_, "Xvfb", &actions, nullptr, pointers.data(), environ);
        posix_spawn_file_actions_destroy(&actions);
        close(fds[1]);

        if (spawned != 0) {
            close(fds[0]);
            pid_ = 0;
            SKIP("Xvfb isn't installed");
        }

        // Xvfb writes its display number once it accepts connections.
        std::string number;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);

        while (!number.ends_with('\n') && std::chrono::steady_clock::now() < deadline) {
            pollfd waiting{.fd = fds[0], .events = POLLIN, .revents = 0};

            if (poll(&waiting, 1, 100) <= 0) {
                continue;
            }

            char character = 0;

            if (read(fds[0], &character, 1) != 1) {
                break;
            }

            number += character;
        }

        close(fds[0]);
        REQUIRE(number.ends_with('\n'));
        name_ = ":" + number.substr(0, number.size() - 1);
    }

    xvfb_server(const xvfb_server&) = delete;
    xvfb_server& operator=(const xvfb_server&) = delete;
    ~xvfb_server() { stop(); }

    const std::string& name() const { return name_; }

    void stop() {
        if (pid_ > 0) {
            kill(pid_, SIGTERM);
            waitpid(pid_, nullptr, 0);
            pid_ = 0;
        }
    }

private:
    pid_t pid_ = 0;
    std::string name_;
};

class xcb_peer {
public:
    explicit xcb_peer(const std::string& name) {
        connection = xcb_connect(name.c_str(), nullptr);
        REQUIRE(xcb_connection_has_error(connection) == 0);
        screen = xcb_setup_roots_iterator(xcb_get_setup(connection)).data;
        root = screen->root;
    }

    xcb_peer(const xcb_peer&) = delete;
    xcb_peer& operator=(const xcb_peer&) = delete;
    ~xcb_peer() { xcb_disconnect(connection); }

    xcb_atom_t atom(std::string_view name) const {
        auto* reply = xcb_intern_atom_reply(connection, xcb_intern_atom(connection, 0, static_cast<std::uint16_t>(name.size()), name.data()), nullptr);
        const xcb_atom_t value = reply ? reply->atom : XCB_NONE;
        std::free(reply);
        return value;
    }

    std::string atom_name(xcb_atom_t value) const {
        auto* reply = xcb_get_atom_name_reply(connection, xcb_get_atom_name(connection, value), nullptr);

        if (!reply) {
            return {};
        }

        std::string name(xcb_get_atom_name_name(reply), static_cast<std::size_t>(xcb_get_atom_name_name_length(reply)));
        std::free(reply);
        return name;
    }

    struct property_value {
        xcb_atom_t type = XCB_NONE;
        std::uint8_t format = 0;
        std::vector<std::byte> bytes;

        std::string text() const { return {reinterpret_cast<const char*>(bytes.data()), bytes.size()}; }

        std::vector<std::uint32_t> values() const {
            std::vector<std::uint32_t> result(bytes.size() / 4);
            std::memcpy(result.data(), bytes.data(), result.size() * 4);
            return result;
        }
    };

    std::optional<property_value> property(xcb_window_t window, xcb_atom_t name, bool remove = false) const {
        auto* reply = xcb_get_property_reply(connection, xcb_get_property(connection, remove ? 1 : 0, window, name, XCB_GET_PROPERTY_TYPE_ANY, 0, 1 << 24), nullptr);

        if (!reply || reply->type == XCB_NONE) {
            std::free(reply);
            return std::nullopt;
        }

        const auto* data = static_cast<const std::byte*>(xcb_get_property_value(reply));
        property_value value{.type = reply->type, .format = reply->format, .bytes = {data, data + xcb_get_property_value_length(reply)}};
        std::free(reply);
        return value;
    }

    xcb_window_t create_window(int x, int y, int width, int height, std::uint32_t events, std::uint32_t background = 0) const {
        const xcb_window_t window = xcb_generate_id(connection);
        const std::uint32_t values[] = {background, 1, events};
        xcb_create_window(
            connection, XCB_COPY_FROM_PARENT, window, root, static_cast<std::int16_t>(x), static_cast<std::int16_t>(y), static_cast<std::uint16_t>(width),
            static_cast<std::uint16_t>(height), 0, XCB_WINDOW_CLASS_INPUT_OUTPUT, XCB_COPY_FROM_PARENT, XCB_CW_BACK_PIXEL | XCB_CW_OVERRIDE_REDIRECT | XCB_CW_EVENT_MASK,
            values
        );
        xcb_flush(connection);
        return window;
    }

    std::optional<std::array<int, 4>> geometry(xcb_window_t window) const {
        auto* reply = xcb_get_geometry_reply(connection, xcb_get_geometry(connection, window), nullptr);

        if (!reply) {
            return std::nullopt;
        }

        std::array<int, 4> result{reply->x, reply->y, reply->width, reply->height};
        std::free(reply);
        return result;
    }

    // The X server marks events sent with xcb_send_event as synthetic.
    void send(xcb_window_t window, std::uint32_t mask, const auto& event) const {
        std::array<char, 32> bytes{};
        std::memcpy(bytes.data(), &event, std::min(sizeof event, bytes.size()));
        xcb_send_event(connection, 0, window, mask, bytes.data());
        xcb_flush(connection);
    }

    xcb_connection_t* connection = nullptr;
    xcb_screen_t* screen = nullptr;
    xcb_window_t root = 0;
    std::deque<xcb_generic_event_t*> events;
};

inline bool pump_until(const aqr::native_display& display, xcb_peer* peer, const std::function<bool()>& done, std::chrono::milliseconds limit = std::chrono::seconds(5)) {
    const auto deadline = std::chrono::steady_clock::now() + limit;

    while (!done()) {
        if (std::chrono::steady_clock::now() >= deadline) {
            return false;
        }

        display.flush();
        display.wait(std::min(deadline, std::chrono::steady_clock::now() + std::chrono::milliseconds(5)));

        if (!display.dispatch()) {
            return false;
        }

        if (peer) {
            while (auto* event = xcb_poll_for_event(peer->connection)) {
                peer->events.push_back(event);
            }
        }
    }

    return true;
}

inline bool pump_until(const aqr::native_display& display, const std::function<bool()>& done, std::chrono::milliseconds limit = std::chrono::seconds(5)) {
    return pump_until(display, nullptr, done, limit);
}

template <class Event>
std::optional<Event> peer_event(const aqr::native_display& display, xcb_peer& peer, std::uint8_t type, const std::function<bool(const Event&)>& matches = {}) {
    std::optional<Event> found;
    pump_until(display, &peer, [&] {
        for (auto event = peer.events.begin(); event != peer.events.end(); ++event) {
            const auto& candidate = *reinterpret_cast<const Event*>(*event);

            if (((*event)->response_type & 0x7f) == type && (!matches || matches(candidate))) {
                found = candidate;
                std::free(*event);
                peer.events.erase(event);
                return true;
            }
        }

        return false;
    });
    return found;
}

inline aqr::native_display connect_x11(const xvfb_server& server, const char* input_method = "compose") {
    // Input method daemons answer keys asynchronously, which most tests don't wait for.
    setenv("AQR_IM_MODULE", input_method, 1);
    auto display = aqr::native_display::connect(server.name(), aqr::display_backend_kind::x11);
    REQUIRE(display.has_value());
    return std::move(*display);
}
