export module aqr.widgets:list;

import std;
import aqr.core;
import aqr.a11y;
import aqr.gfx;
import aqr.layout;
import aqr.platform;
import :source;
import :theme;
import :widget;
import :widget_node;
import :scroll_view;
import :list_model;
import :each;

namespace aqr {

namespace detail {

export class height_index {
public:
    void assign(std::vector<float> heights, float spacing) {
        spacing_ = spacing;
        size_ = heights.size();
        chunks_.clear();

        for (std::size_t start = 0; start < heights.size(); start += chunk_size) {
            chunk next;
            next.heights.assign(heights.begin() + static_cast<std::ptrdiff_t>(start), heights.begin() + static_cast<std::ptrdiff_t>(std::min(start + chunk_size, heights.size())));
            next.sum = std::ranges::fold_left(next.heights, 0.0, std::plus{});
            chunks_.push_back(std::move(next));
        }

        dirty_ = true;
    }

    std::size_t size() const { return size_; }
    float spacing() const { return spacing_; }

    void set_spacing(float spacing) {
        spacing_ = spacing;
        dirty_ = true;
    }

    float height(std::size_t index) const {
        const auto [place, offset] = locate(index);
        return chunks_[place].heights[offset];
    }

    void set(std::size_t index, float height) {
        const auto [place, offset] = locate(index);
        auto& target = chunks_[place];
        target.sum += static_cast<double>(height) - target.heights[offset];
        target.heights[offset] = height;
        dirty_ = true;
    }

    void insert(std::size_t index, float height) {
        if (chunks_.empty()) {
            chunks_.emplace_back();
        }

        const auto [place, offset] = index == size_ ? std::pair{chunks_.size() - 1, chunks_.back().heights.size()} : locate(index);
        auto& target = chunks_[place];
        target.heights.insert(target.heights.begin() + static_cast<std::ptrdiff_t>(offset), height);
        target.sum += height;
        ++size_;

        if (target.heights.size() > chunk_size * 2) {
            chunk second;
            second.heights.assign(target.heights.begin() + static_cast<std::ptrdiff_t>(chunk_size), target.heights.end());
            target.heights.resize(chunk_size);
            second.sum = std::ranges::fold_left(second.heights, 0.0, std::plus{});
            target.sum = std::ranges::fold_left(target.heights, 0.0, std::plus{});
            chunks_.insert(chunks_.begin() + static_cast<std::ptrdiff_t>(place) + 1, std::move(second));
        }

        dirty_ = true;
    }

    void erase(std::size_t index) {
        const auto [place, offset] = locate(index);
        auto& target = chunks_[place];
        target.sum -= target.heights[offset];
        target.heights.erase(target.heights.begin() + static_cast<std::ptrdiff_t>(offset));
        --size_;

        if (target.heights.empty()) {
            chunks_.erase(chunks_.begin() + static_cast<std::ptrdiff_t>(place));
        }

        dirty_ = true;
    }

    double position(std::size_t index) const {
        refresh();

        if (index >= size_) {
            return tops_.back();
        }

        const auto [place, offset] = locate(index);
        const auto& heights = chunks_[place].heights;
        const double above = std::accumulate(heights.begin(), heights.begin() + static_cast<std::ptrdiff_t>(offset), 0.0);
        return tops_[place] + above + static_cast<double>(offset) * spacing_;
    }

    double total() const { return size_ == 0 ? 0 : position(size_) - spacing_; }

    std::size_t index_at(double position) const {
        if (size_ == 0 || position <= 0) {
            return 0;
        }

        refresh();
        const auto chunk_tops = std::span(tops_).first(chunks_.size());
        const auto place = static_cast<std::size_t>(std::ranges::upper_bound(chunk_tops, position) - chunk_tops.begin()) - 1;
        double bottom = tops_[place];

        for (const auto& [offset, height] : std::views::enumerate(chunks_[place].heights)) {
            bottom += height + spacing_;

            if (bottom > position) {
                return starts_[place] + static_cast<std::size_t>(offset);
            }
        }

        return std::min(starts_[place + 1], size_ - 1);
    }

private:
    static constexpr std::size_t chunk_size = 512;

    struct chunk {
        std::vector<float> heights;
        double sum = 0;
    };

    std::pair<std::size_t, std::size_t> locate(std::size_t index) const {
        refresh();
        const auto chunk_starts = std::span(starts_).first(chunks_.size());
        const auto place = static_cast<std::size_t>(std::ranges::upper_bound(chunk_starts, index) - chunk_starts.begin()) - 1;
        return {place, index - starts_[place]};
    }

    void refresh() const {
        if (!dirty_) {
            return;
        }

        starts_.assign(1, 0);
        tops_.assign(1, 0);

        for (const auto& current : chunks_) {
            starts_.push_back(starts_.back() + current.heights.size());
            tops_.push_back(tops_.back() + current.sum + static_cast<double>(current.heights.size()) * spacing_);
        }

        dirty_ = false;
    }

    std::vector<chunk> chunks_;
    std::size_t size_ = 0;
    float spacing_ = 0;
    mutable std::vector<std::size_t> starts_;
    mutable std::vector<double> tops_;
    mutable bool dirty_ = true;
};

}

/**
    Virtualizes keyed items for a custom widget node. Expose `shown()` through the node's child
    visitor. During arrangement, call `show()` for each visible index and remeasure items whose layout
    changes. Then call `hide_outside()`. Use `take_top_item()` to preserve scroll position when items
    above the viewport change.
*/
export template <class T, class Key>
class item_set {
public:
    /** A mounted item, including its keyed value signal and child element. */
    struct item {
        item(Key key, std::size_t index, signal<T> value) : key(std::move(key)), index(index), value(std::move(value)) {}

        Key key;
        std::size_t index;
        signal<T> value;
        element child;
        a11y::node_id accessibility_id = a11y::new_node_id();
    };

    /** Tracks values from a keyed range source for a custom widget node. */
    item_set(widget_node& owner, std::function<std::vector<T>()> source, std::function<Key(const T&)> key, std::function<element(signal<T>)> factory)
        : owner_(owner), source_(std::move(source)), factory_(std::move(factory)), key_(std::move(key)) {
        follow();
    }

    /** Tracks a list model for a custom widget node and shares its item signals. */
    item_set(widget_node& owner, list_model<T> model, std::function<element(signal<T>)> factory)
        requires std::same_as<Key, model_key>
        : owner_(owner), factory_(std::move(factory)), model_(std::move(model)) {
        follow();
    }

    item_set(const item_set&) = delete;
    item_set& operator=(const item_set&) = delete;
    virtual ~item_set() = default;

    /** Returns the total number of items, including those outside the viewport. */
    std::size_t item_count() const { return model_ ? model_entries().size() : keys_.size(); }

    /** Returns the key of the item at the given index. */
    Key key_at(std::size_t index) const {
        if constexpr (std::same_as<Key, model_key>) {
            if (model_) {
                return model_entries()[index].key;
            }
        }

        return keys_[index];
    }

    /** Returns the item signal. Model-backed sets share the model's signal. */
    signal<T> value_at(std::size_t index) const { return model_ ? model_entries()[index].item : signal<T>(values_[index]); }

    /** Looks up an item's index by key, including items outside the viewport. */
    std::optional<std::size_t> index_of(const Key& target) const {
        if constexpr (std::same_as<Key, model_key>) {
            if (model_) {
                const auto& entries = model_entries();
                const auto found = std::ranges::find(entries, target, &detail::list_model_entry<T>::key);
                return found == entries.end() ? std::nullopt : std::optional(static_cast<std::size_t>(found - entries.begin()));
            }
        }

        const auto found = std::ranges::find(keys_, target);
        return found == keys_.end() ? std::nullopt : std::optional(static_cast<std::size_t>(found - keys_.begin()));
    }

    /** Visits the index and key of each item in order, including unmounted items. */
    void for_each_key(const std::function<void(std::size_t, const Key&)>& visit) const {
        if constexpr (std::same_as<Key, model_key>) {
            if (model_) {
                for (const auto& [index, entry] : std::views::enumerate(model_entries())) {
                    visit(static_cast<std::size_t>(index), entry.key);
                }

                return;
            }
        }

        for (const auto& [index, current] : std::views::enumerate(keys_)) {
            visit(static_cast<std::size_t>(index), current);
        }
    }

    /** The mounted items, in index order. */
    const std::vector<std::shared_ptr<item>>& shown() const { return items_; }

    /** The mounted item with a key, or null. */
    std::shared_ptr<item> shown_item(const Key& target) const {
        const auto found = std::ranges::find(items_, target, &item::key);
        return found == items_.end() ? nullptr : *found;
    }

    /** Mounts the item at an index, unless it is mounted. */
    std::shared_ptr<item> show(std::size_t index) {
        const auto place = std::ranges::lower_bound(items_, index, {}, &item::index);

        if (place != items_.end() && (*place)->index == index) {
            return *place;
        }

        auto added = std::make_shared<item>(key_at(index), index, value_at(index));
        added->child = untracked([&] { return make_child(*added); });
        items_.insert(place, added);
        detail::widget_node_access::attach_item(owner_, added->child);
        return added;
    }

    /**
        Unmounts the mounted items outside [first, last), except the item that holds the focus.
        `view_top` is the distance from the top of the items to the top of the view.
    */
    void hide_outside(std::size_t first, std::size_t last, float view_top) {
        first_shown_ = first;
        view_top_ = view_top;

        if (const auto focused = focused_item()) {
            current_ = focused->key;
        }

        std::vector<std::shared_ptr<item>> removed;
        std::erase_if(items_, [&](const auto& candidate) {
            if ((candidate->index >= first && candidate->index < last) || candidate->child.contains_focus()) {
                return false;
            }

            removed.push_back(candidate);
            return true;
        });

        for (const auto& candidate : removed) {
            detail::widget_node_access::detach_item(owner_, candidate->child);
        }
    }

    /** Visits the children of all mounted items. */
    void for_each_child(const std::function<void(const element&)>& visit) const {
        for (const auto& candidate : items_) {
            visit(candidate->child);
        }
    }

    /**
        The item that Tab moves into: the item with the focus, else the item that last had it, else the
        first item in view with a focusable widget.
    */
    void for_each_focus_child(const std::function<void(const element&)>& visit) const {
        auto chosen = focused_item();

        if (!chosen && current_) {
            if (const auto found = shown_item(*current_); found && first_control(*found)) {
                chosen = found;
            }
        }

        if (!chosen) {
            const auto found = std::ranges::find_if(items_, [this](const auto& candidate) { return candidate->index >= first_shown_ && first_control(*candidate); });

            if (found != items_.end()) {
                chosen = *found;
            }
        }

        if (chosen) {
            visit(chosen->child);
        }
    }

    /** Returns the mounted item that contains keyboard focus, if any. */
    std::shared_ptr<item> focused_item() const {
        const auto found = std::ranges::find_if(items_, [](const auto& candidate) { return candidate->child.contains_focus(); });
        return found != items_.end() ? *found : nullptr;
    }

    /**
        Mounts the items from `start` toward `stop`, and focuses the first focusable widget in them.
        Returns the item that takes the focus, or null.
    */
    std::shared_ptr<item> focus_from(std::size_t start, bool forward, std::size_t stop) {
        for (std::size_t index = start; index != stop && index < item_count(); forward ? ++index : --index) {
            const auto candidate = show(index);
            const auto updates = detail::element_access::updates(candidate->child);

            if (!updates) {
                return nullptr;
            }

            if (const auto control = first_control(*candidate)) {
                current_ = candidate->key;
                detail::set_focus(*updates, control);
                control->on_keyboard_focus(!forward);
                return candidate;
            }

            if (!forward && index == 0) {
                break;
            }
        }

        return nullptr;
    }

    /** The mean measured height, or the estimate when one is set. */
    float typical_height() const {
        if (estimate_) {
            return *estimate_;
        }

        if (measured_.empty()) {
            return 0;
        }

        return static_cast<float>(measured_sum_ / static_cast<double>(measured_.size()));
    }

    /** Returns whether a measured or estimated item height is available. */
    bool has_heights() const { return estimate_ || !measured_.empty(); }

    /** Records the measured height of the item identified by the key. */
    void set_measured(const Key& target, float height) {
        const auto [place, added] = measured_.try_emplace(target, height);

        if (!added) {
            measured_sum_ -= place->second;
            place->second = height;
        }

        measured_sum_ += height;
    }

    /** The measured height of an item, else the typical height. */
    float height_of(const Key& target) const {
        const auto found = measured_.find(target);
        return found != measured_.end() ? found->second : typical_height();
    }

    /** Uses a height for items not yet measured. The estimate follows the function's signals. */
    void bind_estimate(std::function<float()> value) {
        estimate_binding_.reset();
        estimate_binding_.emplace([this, value = std::move(value)] {
            const float next = value();
            detail::require(std::isfinite(next) && next > 0, "Estimated item heights must be finite and positive.");

            if (estimate_ == next) {
                return;
            }

            estimate_ = next;
            untracked([&] { items_reset(); });
            invalidate_arrange();
        });
    }

    /**
        Measures every mounted item again in the next arrange, after a change that their own layout
        doesn't follow, such as new column widths.
    */
    void remeasure() { detail::widget_node_access::remeasure_items(owner_); }

    /** The index of the first item in view, as `hide_outside` last recorded it. */
    std::size_t first_shown() const { return first_shown_; }

    /** Keeps an item at the top of the view, scrolled `offset` past its top, from the next `arrange`. */
    void scroll_to_item(std::size_t index, float offset = 0) {
        anchor_.emplace(index, offset);
        top_anchor_.reset();
        invalidate_arrange();
    }

    /**
        The item to keep at the top of the view, and how far past its top to scroll, after
        `scroll_to_item` or a change to the items above the view. Clears it.
    */
    std::optional<std::pair<std::size_t, float>> take_top_item() {
        if (const auto top = std::exchange(top_anchor_, std::nullopt)) {
            if (const auto found = shown_item(top->first); found && !anchor_) {
                anchor_.emplace(found->index, top->second);
            }
        }

        return std::exchange(anchor_, std::nullopt);
    }

protected:
    /** Returns the widget node that owns the mounted items. */
    widget_node& owner() const { return owner_; }

    /** The distance from the top of the items to the top of an item. */
    virtual double item_top(std::size_t index) const = 0;
    /** Runs after the items change all at once. The layout takes the new order and heights. */
    virtual void items_reset() {}
    /** Runs for each change of a `list_model`, before the mounted items take their new indexes. */
    virtual void item_changed(const list_model_change& /*change*/) {}
    /** Runs after the items and the mounted items' indexes are up to date. */
    virtual void items_changed() {}
    /** Runs after items are removed, with a function that tells whether a key is gone. */
    virtual void items_removed(const std::function<bool(const Key&)>& /*gone*/) {}
    /** Builds a child for a mounted item. The default calls the supplied factory with the item signal. */
    virtual element make_child(const item& target) { return factory_(target.value); }

private:
    void invalidate_arrange() { detail::widget_node_access::invalidate(owner_, invalidation::arrange); }

    static std::shared_ptr<detail::node> first_control(const item& target) {
        std::vector<std::shared_ptr<detail::node>> found;
        detail::collect_focusable(detail::element_access::node_of(target.child), found);
        return found.empty() ? nullptr : found.front();
    }

    const std::vector<detail::list_model_entry<T>>& model_entries() const {
        return untracked([&]() -> const auto& { return detail::list_model_access::entries(*model_); });
    }

    void follow() {
        detail::widget_node_access::add_effect(owner_, [this] {
            if constexpr (std::same_as<Key, model_key>) {
                if (model_) {
                    detail::list_model_access::entries(*model_);
                    untracked([&] { follow_model(); });
                    return;
                }
            }

            auto values = source_();
            untracked([&] { apply(std::move(values)); });
        });
    }

    void forget_measured(const Key& target) {
        if (const auto found = measured_.find(target); found != measured_.end()) {
            measured_sum_ -= found->second;
            measured_.erase(found);
        }
    }

    using top_place = std::pair<Key, float>;

    std::optional<top_place> top_item() const {
        if (anchor_) {
            return std::nullopt;
        }

        if (top_anchor_) {
            return top_anchor_;
        }

        if (view_top_ <= 0) {
            return std::nullopt;
        }

        const auto found = std::ranges::find(items_, first_shown_, &item::index);

        if (found == items_.end()) {
            return std::nullopt;
        }

        return top_place{(*found)->key, view_top_ - static_cast<float>(item_top(first_shown_))};
    }

    void keep_top(const std::optional<top_place>& top) {
        top_anchor_.reset();

        if (!top) {
            return;
        }

        if (const auto found = shown_item(top->first)) {
            top_anchor_ = top;
            first_shown_ = found->index;
        }
    }

    void reconcile(const std::optional<top_place>& top) {
        constexpr auto missing = std::numeric_limits<std::size_t>::max();
        std::unordered_map<Key, std::size_t> found;

        for (const auto& current : items_) {
            found.emplace(current->key, missing);
        }

        std::unordered_map<Key, float> next_measured;
        double next_sum = 0;
        for_each_key([&](std::size_t index, const Key& current) {
            if (!found.empty()) {
                if (const auto match = found.find(current); match != found.end()) {
                    match->second = index;
                }
            }

            if (!measured_.empty()) {
                if (const auto height = measured_.find(current); height != measured_.end()) {
                    next_measured.insert(*height);
                    next_sum += height->second;
                }
            }
        });
        measured_ = std::move(next_measured);
        measured_sum_ = next_sum;
        items_reset();

        std::vector<std::shared_ptr<item>> kept;
        std::vector<std::shared_ptr<item>> removed;

        for (const auto& current : items_) {
            const std::size_t index = found.at(current->key);

            if (index == missing) {
                removed.push_back(current);
                continue;
            }

            current->index = index;
            kept.push_back(current);
        }

        std::ranges::sort(kept, {}, &item::index);
        items_ = std::move(kept);
        items_changed();
        keep_top(top);
        invalidate_arrange();

        if (!model_) {
            for (const auto& current : items_) {
                current->value.set(values_[current->index]);
            }
        }

        for (const auto& current : removed) {
            detail::widget_node_access::detach_item(owner_, current->child);
        }

        std::optional<std::unordered_set<Key>> present;
        items_removed([&](const Key& target) {
            if (!present) {
                present.emplace();
                present->reserve(item_count());
                for_each_key([&](std::size_t, const Key& current) { present->insert(current); });
            }

            return !present->contains(target);
        });
    }

    void apply(std::vector<T> next_values) {
        std::vector<Key> next_keys;
        next_keys.reserve(next_values.size());

        for (const auto& value : next_values) {
            next_keys.push_back(key_(value));
        }

        std::unordered_set<Key> unique_keys;
        unique_keys.reserve(next_keys.size());

        for (const auto& current : next_keys) {
            detail::require(unique_keys.insert(current).second, "List keys must be unique.");
        }

        const auto top = top_item();
        keys_ = std::move(next_keys);
        values_ = std::move(next_values);
        reconcile(top);
    }

    void follow_model()
        requires std::same_as<Key, model_key>
    {
        const std::size_t version = detail::list_model_access::version(*model_);

        if (model_version_ == version) {
            return;
        }

        const auto top = top_item();
        const auto changes = model_version_ ? detail::list_model_access::changes_since(*model_, *model_version_) : std::nullopt;
        model_version_ = version;

        if (!changes || std::ranges::contains(*changes, list_model_change::kind::reset, &list_model_change::type)) {
            reconcile(top);
            return;
        }

        std::vector<std::shared_ptr<item>> removed;
        std::unordered_set<Key> erased;

        for (const auto& change : *changes) {
            apply_change(change, removed);

            if (change.type == list_model_change::kind::erase) {
                erased.insert(change.key);
            }
        }

        std::ranges::sort(items_, {}, &item::index);
        items_changed();
        keep_top(top);
        invalidate_arrange();

        for (const auto& current : removed) {
            detail::widget_node_access::detach_item(owner_, current->child);
        }

        if (!erased.empty()) {
            items_removed([&](const Key& target) { return erased.contains(target); });
        }
    }

    void apply_change(const list_model_change& change, std::vector<std::shared_ptr<item>>& removed)
        requires std::same_as<Key, model_key>
    {
        item_changed(change);

        switch (change.type) {
        case list_model_change::kind::insert:
            for (const auto& current : items_) {
                if (current->index >= change.index) {
                    ++current->index;
                }
            }

            break;
        case list_model_change::kind::erase:
            forget_measured(change.key);
            std::erase_if(items_, [&](const auto& current) {
                if (current->index != change.index) {
                    return false;
                }

                removed.push_back(current);
                return true;
            });

            for (const auto& current : items_) {
                if (current->index > change.index) {
                    --current->index;
                }
            }

            break;
        case list_model_change::kind::move: {
            const std::size_t low = std::min(change.index, change.to);
            const std::size_t high = std::max(change.index, change.to);

            for (const auto& current : items_) {
                if (current->index == change.index) {
                    current->index = change.to;
                } else if (current->index >= low && current->index <= high && change.index < change.to) {
                    --current->index;
                } else if (current->index >= low && current->index <= high) {
                    ++current->index;
                }
            }

            break;
        }
        case list_model_change::kind::reset:
            break;
        }
    }

    widget_node& owner_;
    std::function<std::vector<T>()> source_;
    std::function<element(signal<T>)> factory_;
    std::function<Key(const T&)> key_;
    std::vector<Key> keys_;
    std::vector<T> values_;
    std::optional<list_model<T>> model_;
    std::optional<std::size_t> model_version_;
    std::unordered_map<Key, float> measured_;
    double measured_sum_ = 0;
    std::optional<float> estimate_;
    std::optional<effect> estimate_binding_;
    std::vector<std::shared_ptr<item>> items_;
    std::optional<Key> current_;
    std::size_t first_shown_ = 0;
    float view_top_ = 0;
    std::optional<std::pair<std::size_t, float>> anchor_;
    std::optional<top_place> top_anchor_;
};

namespace detail {

export template <class T, class Key>
struct list_items : item_set<T, Key> {
    using item = typename item_set<T, Key>::item;
    using item_set<T, Key>::item_set;

    height_index heights;
    float spacing = 0;
    std::optional<effect> spacing_binding;

    void set_fixed_height(float height) {
        if (fixed_height_ == height) {
            return;
        }

        fixed_height_ = height;
        items_reset();
        widget_node_access::invalidate(this->owner(), invalidation::arrange);
    }

    void bind_spacing(std::function<float()> value) {
        spacing_binding.reset();
        spacing_binding.emplace([this, value = std::move(value)] {
            const float next = value();
            require(std::isfinite(next) && next >= 0, "List spacing must be finite and nonnegative.");

            if (next == spacing) {
                return;
            }

            spacing = next;
            heights.set_spacing(next);
            widget_node_access::invalidate(this->owner(), invalidation::arrange);
        });
    }

    float measure_row(const item& target, float width, float scale) {
        if (fixed_height_) {
            return *fixed_height_;
        }

        target.child.measure_width(scale);
        const float height = bounded_preferred(target.child.measure_height(width, scale));
        const bool first = !this->has_heights();
        this->set_measured(target.key, height);

        if (first) {
            items_reset();
        } else if (heights.height(target.index) != height) {
            heights.set(target.index, height);
        }

        return height;
    }

    double item_top(std::size_t index) const override { return heights.position(index); }

    void items_reset() override {
        if (fixed_height_) {
            heights.assign(std::vector(this->item_count(), *fixed_height_), spacing);
            return;
        }

        std::vector<float> next;
        next.reserve(this->item_count());
        this->for_each_key([&](std::size_t, const Key& current) { next.push_back(this->height_of(current)); });
        heights.assign(std::move(next), spacing);
    }

    void item_changed(const list_model_change& change) override {
        switch (change.type) {
        case list_model_change::kind::insert:
            heights.insert(change.index, fixed_height_.value_or(this->typical_height()));
            break;
        case list_model_change::kind::erase:
            heights.erase(change.index);
            break;
        case list_model_change::kind::move: {
            const float height = heights.height(change.index);
            heights.erase(change.index);
            heights.insert(change.to, height);
            break;
        }
        case list_model_change::kind::reset:
            break;
        }
    }

private:
    std::optional<float> fixed_height_;
};

export template <class T, class Key, class Rows = list_items<T, Key>>
class list_view_node : public scroll_node {
public:
    template <class... Args>
    explicit list_view_node(Args&&... args) : scroll_node(scroll_direction::vertical), rows(*this, std::forward<Args>(args)...) {}

    Rows rows;

    void inspect(diagnostics& into) const override {
        into.kind("list").children({});
        rows.for_each_child([&](const element& child) { into.child(child); });
    }

protected:
    void for_each_child(const std::function<void(const element&)>& visit) const override { rows.for_each_child(visit); }
    void for_each_focus_child(const std::function<void(const element&)>& visit) const override { rows.for_each_focus_child(visit); }

    axis_constraints measure_width(float) override { return {.preferred = style().preferred_size->width, .stretch = 1}; }
    axis_constraints measure_height(float, float) override { return {.preferred = style().preferred_size->height, .stretch = 1}; }
    float content_height_at(float) override { return static_cast<float>(rows.heights.total()); }

    void arrange(rect) override {
        const bool at_end = placed_ && maximum_offset().y > 0 && offset().y >= maximum_offset().y;
        placed_ = true;

        const auto target = rows.take_top_item();
        const float requested = offset().y;
        const std::size_t count = rows.item_count();

        for (int pass = 0; pass < 3; ++pass) {
            float next = requested;

            if (target && count > 0) {
                next = static_cast<float>(rows.heights.position(std::min(target->first, count - 1))) + target->second;
            } else if (at_end) {
                next = std::numeric_limits<float>::max();
            }

            const double total = rows.heights.total();
            place_content({offset().x, next});

            if (rows.heights.total() == total) {
                break;
            }
        }
    }

    void arrange_content(rect content, rect viewport) override {
        const float view_top = std::max(0.0f, viewport.y - content.y);
        const float bottom = view_top + viewport.height;
        const std::size_t count = rows.item_count();
        std::size_t first = count;
        std::size_t last = count;

        if (count > 0) {
            first = rows.heights.index_at(view_top);
            last = first;

            while (last < count && rows.heights.position(last) < bottom) {
                const auto added = rows.show(last);

                if (!mounted()) {
                    return;
                }

                rows.measure_row(*added, content.width, scale());
                ++last;
            }
        }

        rows.hide_outside(first, last, view_top);

        for (const auto& candidate : rows.shown()) {
            const float top = static_cast<float>(rows.heights.position(candidate->index));
            arrange_child(candidate->child, {content.x, content.y + top, content.width, rows.heights.height(candidate->index)});
        }
    }

    bool describe_accessibility(a11y::node& into) const override {
        into.role = a11y::role::list;
        return true;
    }

    std::optional<std::pair<a11y::node_id, a11y::node>> accessibility_wrapper(std::size_t index) const override {
        if (index >= rows.shown().size()) {
            return std::nullopt;
        }

        const auto& target = *rows.shown()[index];
        a11y::node shown;
        shown.role = a11y::role::list_item;
        shown.position = target.index + 1;
        shown.set_size = rows.item_count();

        if (const auto child = element_access::node_of(target.child)) {
            shown.bounds = child->bounds();
        }

        return std::pair{target.accessibility_id, std::move(shown)};
    }

    bool on_key(const key_event& event) override {
        const auto from = rows.focused_item();

        if (!from || event.type == key_event_type::release || event.modifiers.control || event.modifiers.alt || event.modifiers.super) {
            return scroll_node::on_key(event);
        }

        const std::size_t count = rows.item_count();
        const std::size_t index = from->index;
        const float page = viewport().height;
        const auto top = [&](std::size_t item) { return static_cast<float>(rows.heights.position(item)); };
        std::shared_ptr<typename Rows::item> target;
        switch (event.key) {
        case key::up:
            if (index > 0) {
                target = rows.focus_from(index - 1, false, count);
            }

            break;
        case key::down:
            target = rows.focus_from(index + 1, true, count);
            break;
        case key::page_up:
            if (index > 0) {
                target = rows.focus_from(std::min(rows.heights.index_at(top(index) - page), index - 1), false, count);
            }

            break;
        case key::page_down:
            target = rows.focus_from(std::max(rows.heights.index_at(top(index) + page), index + 1), true, count);
            break;
        case key::home:
            target = rows.focus_from(0, true, index);
            break;
        case key::end:
            if (count > 0) {
                target = rows.focus_from(count - 1, false, index);
            }

            break;
        default:
            return scroll_node::on_key(event);
        }

        if (!target) {
            return false;
        }

        reveal_item(target->index, rows.measure_row(*target, viewport().width, scale()));
        return true;
    }

    void reveal_item(std::size_t index, float height) {
        const float start = static_cast<float>(rows.heights.position(index));
        const float page = viewport().height;
        float next = offset().y;

        if (start < next) {
            next = start;
        } else if (start + height > next + page) {
            next = std::min(start, start + height - page);
        }

        rows.scroll_to_item(index, next - start);
    }

private:
    bool placed_ = false;
};

}

/** A scrolling list that mounts items as they come into view and retains their identity by key. */
export template <std::copyable T, detail::list_key Key>
class list : public styled_widget<list<T, Key>, scroll_view_style> {
    using node_type = detail::list_view_node<T, Key>;

public:
    /** Creates a scrolling list from a range source and its key function. */
    template <class Source, class KeyFunction, value_factory<element, signal<T>> Factory>
        requires std::ranges::input_range<detail::list_range_t<Source>> &&
                 std::same_as<detail::list_value_t<Source>, T> && value_factory<KeyFunction, Key, const T&>
    list(Source source, KeyFunction key, Factory factory)
        : styled_widget<list<T, Key>, scroll_view_style>(std::make_shared<node_type>(
              std::function<std::vector<T>()>([source = std::move(source)]() mutable {
                  if constexpr (std::invocable<Source&>) {
                      return std::ranges::to<std::vector<T>>(std::invoke(source));
                  } else {
                      return std::ranges::to<std::vector<T>>(source);
                  }
              }),
              std::function<Key(const T&)>(as_value_factory<Key, const T&>(std::move(key))), std::function<element(signal<T>)>(std::move(factory))
          )) {}

    /** Creates a scrolling list from a list model and an item factory. */
    template <value_factory<element, signal<T>> Factory>
        requires std::same_as<Key, model_key>
    list(list_model<T> model, Factory factory)
        : styled_widget<list<T, Key>, scroll_view_style>(std::make_shared<node_type>(std::move(model), std::function<element(signal<T>)>(std::move(factory)))) {}

    /** Sets the gap between list items in logical units. */
    list spacing(value_source<float> auto source) const {
        auto result = *this;
        state().rows.bind_spacing(as_value_factory<float>(std::move(source)));
        return result;
    }

    /** Sets the provisional height for items until their actual heights are measured. */
    list estimated_item_height(value_source<float> auto source) const {
        auto result = *this;
        state().rows.bind_estimate(as_value_factory<float>(std::move(source)));
        return result;
    }

    /** Sets the vertical scroll offset in logical units. */
    list scroll_to(float value) const {
        auto result = *this;
        state().set_offset({0, value});
        return result;
    }

    /** Requests an item by zero-based index at the top of the viewport. */
    list scroll_to_index(std::size_t index) const {
        auto result = *this;
        state().rows.scroll_to_item(index);
        return result;
    }

    /** Returns the vertical scroll offset in logical units. */
    float offset() const { return state().offset().y; }

private:
    node_type& state() const { return this->template node_as<node_type>(); }
};

/** Deduces item and key types from the range source and key function. */
export template <class Source, class KeyFunction, class Factory>
list(Source, KeyFunction, Factory)
    -> list<detail::list_value_t<Source>, std::remove_cvref_t<std::invoke_result_t<KeyFunction&, const detail::list_value_t<Source>&>>>;

/** Uses the item type and stable key type of the list model. */
export template <class T, class Factory>
list(list_model<T>, Factory) -> list<T, model_key>;

}
