#pragma once

// Include <fcntl.h>, <poll.h>, <signal.h>, <spawn.h>, <sys/wait.h> and <unistd.h> before module imports.
// Include this header after module imports.

extern char** environ;

class private_bus {
public:
    private_bus() {
        std::array<int, 2> fds{};
        REQUIRE(pipe(fds.data()) == 0);
        fcntl(fds[0], F_SETFD, FD_CLOEXEC);
        std::vector<std::string> arguments = {"dbus-daemon", "--session", "--nofork", std::format("--print-address={}", fds[1])};
        std::vector<char*> pointers;

        for (auto& argument : arguments) {
            pointers.push_back(argument.data());
        }

        pointers.push_back(nullptr);
        const int spawned = posix_spawnp(&pid_, "dbus-daemon", nullptr, nullptr, pointers.data(), environ);
        close(fds[1]);

        if (spawned != 0) {
            close(fds[0]);
            pid_ = 0;
            SKIP("dbus-daemon isn't installed");
        }

        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);

        while (!address_.ends_with('\n') && std::chrono::steady_clock::now() < deadline) {
            pollfd waiting{.fd = fds[0], .events = POLLIN, .revents = 0};
            char character = 0;

            if (poll(&waiting, 1, 100) > 0 && read(fds[0], &character, 1) == 1) {
                address_ += character;
            }
        }

        close(fds[0]);
        REQUIRE(address_.ends_with('\n'));
        address_.pop_back();
    }

    private_bus(const private_bus&) = delete;
    private_bus& operator=(const private_bus&) = delete;

    ~private_bus() {
        if (pid_ > 0) {
            kill(pid_, SIGTERM);
            waitpid(pid_, nullptr, 0);
        }
    }

    const std::string& address() const { return address_; }

private:
    pid_t pid_ = 0;
    std::string address_;
};
