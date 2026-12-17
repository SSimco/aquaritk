export module aqr.platform:wake;

import std;
import :wait;

namespace aqr::detail {

export class wake_event {
public:
    static std::expected<wake_event, std::string> create();

    wake_event(wake_event&& other) noexcept;
    wake_event& operator=(wake_event&& other) noexcept;
    ~wake_event();

    wait_source source() const;

    void notify() const;

    void clear() const;

private:
    struct state;
    explicit wake_event(std::unique_ptr<state> resource);

    std::unique_ptr<state> state_;
};

}
