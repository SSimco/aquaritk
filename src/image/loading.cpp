module aqr.image;

import std;

namespace aqr {

namespace {

class load_pool {
public:
    void post(move_only_function<void()> job) {
        {
            std::scoped_lock lock(mutex_);
            jobs_.push_back(std::move(job));

            if (workers_.size() < std::clamp(std::thread::hardware_concurrency(), 1U, 4U) && idle_ == 0) {
                workers_.emplace_back([this](std::stop_token stop) { work(stop); });
            }
        }

        ready_.notify_one();
    }

private:
    void work(std::stop_token stop) {
        while (true) {
            std::unique_lock lock(mutex_);
            ++idle_;
            ready_.wait(lock, stop, [this] { return !jobs_.empty(); });
            --idle_;

            if (stop.stop_requested()) {
                return;
            }

            auto job = std::move(jobs_.front());
            jobs_.pop_front();
            lock.unlock();
            job();
        }
    }

    std::mutex mutex_;
    std::condition_variable_any ready_;
    std::deque<move_only_function<void()>> jobs_;
    std::size_t idle_ = 0;
    std::vector<std::jthread> workers_;
};

load_pool& pool() {
    static load_pool instance;
    return instance;
}

enum class load_kind {
    image,
    svg,
    animation,
};

struct load_key {
    std::filesystem::path::string_type path;
    load_kind kind = load_kind::image;
    float width = 0;
    float height = 0;

    auto operator<=>(const load_key&) const = default;
};

class load_registry {
public:
    std::shared_ptr<void> find(const load_key& key) {
        const auto found = loads_.find(key);
        return found != loads_.end() ? found->second.lock() : nullptr;
    }

    void add(load_key key, std::weak_ptr<void> state) {
        if (loads_.size() >= prune_at_) {
            std::erase_if(loads_, [](const auto& entry) { return entry.second.expired(); });
            prune_at_ = loads_.size() * 2 + 16;
        }

        loads_.insert_or_assign(std::move(key), std::move(state));
    }

private:
    std::map<load_key, std::weak_ptr<void>> loads_;
    std::size_t prune_at_ = 16;
};

load_registry& registry() {
    static load_registry instance;
    return instance;
}

template <class T, class Load>
loading<T> start_load(load_key key, Load load) {
    if (auto shared = registry().find(key)) {
        return loading<T>(std::static_pointer_cast<detail::load_state<T>>(std::move(shared)));
    }

    auto state = std::make_shared<detail::load_state<T>>();
    registry().add(std::move(key), state);
    const auto ui = ui_scheduler();
    pool().post([ui, load = std::move(load), wanted = std::weak_ptr(state->wanted), target = std::weak_ptr(state)] mutable {
        if (wanted.expired()) {
            return;
        }

        ui.post([target = std::move(target), result = load()] mutable {
            if (const auto state = target.lock()) {
                state->result.set(std::move(result));
            }
        });
    });
    return loading<T>(std::move(state));
}

}

void detail::decode_image_async(std::vector<std::byte> bytes, move_only_function<void(std::expected<image, std::string>)> on_decoded) {
    pool().post([ui = ui_scheduler(), bytes = std::move(bytes), on_decoded = std::move(on_decoded)] mutable {
        ui.post([on_decoded = std::move(on_decoded), result = decode_image(bytes)] mutable { on_decoded(std::move(result)); });
    });
}

loading<image> load_image_async(const std::filesystem::path& path, const decode_options& options) {
    return start_load<image>(
        {.path = path.native(), .kind = load_kind::image, .width = options.source_size.width, .height = options.source_size.height},
        [path, options] { return load_image(path, options); }
    );
}

loading<animated_image> load_animation_async(const std::filesystem::path& path, const decode_options& options) {
    return start_load<animated_image>(
        {.path = path.native(), .kind = load_kind::animation, .width = options.source_size.width, .height = options.source_size.height},
        [path, options] { return load_animation(path, options); }
    );
}

loading<svg_document> load_svg_async(const std::filesystem::path& path) {
    return start_load<svg_document>({.path = path.native(), .kind = load_kind::svg}, [path] { return load_svg(path); });
}

}
