export module aqr.layout:grid;

import std;
import aqr.core;
import :flex;

namespace aqr {

/** A contiguous range of grid rows or columns, with a zero-based start and a positive count. */
export struct track_span {
    std::size_t start = 0;
    std::size_t count = 1;
};

/** Combines cell constraints into track constraints along one axis. Supply one in-bounds span for each cell. */
export std::vector<axis_constraints> grid_tracks(
    std::size_t count, std::span<const track_span> spans, std::span<const axis_constraints> cells, float spacing
) {
    detail::require(spans.size() == cells.size(), "Each grid cell needs a span.");
    std::vector<axis_constraints> tracks(count);
    std::vector<bool> used(count);

    for (const auto& [place, cell] : std::views::zip(spans, cells)) {
        detail::require(place.count > 0 && place.start + place.count <= count, "A grid cell must be inside the grid.");

        if (place.count != 1) {
            continue;
        }

        auto& track = tracks[place.start];

        if (!used[place.start]) {
            track = {.min = cell.min, .preferred = bounded_preferred(cell), .max = cell.max, .stretch = cell.stretch};
            used[place.start] = true;
            continue;
        }

        track.min = std::max(track.min, cell.min);
        track.preferred = std::max(track.preferred, bounded_preferred(cell));
        track.max = std::min(track.max, cell.max);
        track.stretch = std::min(track.stretch, cell.stretch);
    }

    for (auto& track : tracks) {
        track.max = std::max(track.max, track.min);
        track.preferred = clamp_to(track, track.preferred);
    }

    std::vector<bool> stretched(count);

    for (const auto& [place, cell] : std::views::zip(spans, cells)) {
        for (std::size_t index = place.start; index < place.start + place.count; ++index) {
            if (used[index]) {
                continue;
            }

            auto& track = tracks[index];
            track.stretch = stretched[index] ? std::min(track.stretch, cell.stretch) : cell.stretch;
            stretched[index] = true;
        }
    }

    std::vector<std::size_t> order(spans.size());
    std::iota(order.begin(), order.end(), 0uz);
    std::ranges::stable_sort(order, {}, [&](std::size_t index) { return spans[index].count; });

    for (const std::size_t index : order) {
        const auto& place = spans[index];

        if (place.count == 1) {
            continue;
        }

        const auto covered = std::span(tracks).subspan(place.start, place.count);
        const float gaps = spacing * static_cast<float>(place.count - 1);
        const auto widen = [&](float needed, float axis_constraints::* field) {
            float current = gaps;

            for (const auto& track : covered) {
                current += track.*field;
            }

            if (needed <= current) {
                return;
            }

            const float extra = (needed - current) / static_cast<float>(place.count);

            for (auto& track : covered) {
                track.*field += extra;
                track.max = std::max(track.max, track.*field);
            }
        };
        widen(cells[index].min, &axis_constraints::min);

        for (auto& track : covered) {
            track.preferred = std::max(track.preferred, track.min);
        }

        widen(bounded_preferred(cells[index]), &axis_constraints::preferred);
    }

    return tracks;
}

/** Returns the extent from the first covered track to the last, including spacing between them. */
export span covered_span(std::span<const span> tracks, track_span place) {
    const auto& first = tracks[place.start];
    const auto& last = tracks[place.start + place.count - 1];
    return {first.start, last.start + last.length - first.start};
}

}
