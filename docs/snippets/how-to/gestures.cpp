import aqr;
import std;

int main(int, char**) {
    // --8<-- [start:state]
    const aqr::signal zoom = 1.0f;
    const aqr::signal zoom_at_begin = 1.0f;
    const aqr::signal offset = aqr::point{};

    const auto paint = [zoom, offset](aqr::canvas& target, aqr::rect bounds, const aqr::theme& current) {
        const auto view =
            aqr::transform{}
                .translate(bounds.x + offset().x, bounds.y + offset().y)
                .scale(zoom());

        target.push_clip(bounds);
        target.fill_rounded_rect(bounds, current.corner_radius, current.colors.control);
        target.push_transform(view);

        for (int row = 0; row < 8; ++row) {
            for (int column = 0; column < 8; ++column) {
                const auto x = static_cast<float>(column) * 48;
                const auto y = static_cast<float>(row) * 48;
                target.fill_rounded_rect({x + 4, y + 4, 40, 40}, 6, current.colors.accent);
            }
        }

        target.pop_transform();
        target.pop_clip();
    };
    // --8<-- [end:state]

    // --8<-- [start:gestures]
    const auto pan = [offset](const aqr::pan_event& event) {
        const aqr::point at = aqr::untracked(offset);
        offset.set({at.x + event.delta.x, at.y + event.delta.y});
        return true;
    };

    const auto pinch = [zoom, zoom_at_begin](const aqr::pinch_event& event) {
        if (event.phase == aqr::gesture_phase::begin) {
            zoom_at_begin.set(aqr::untracked(zoom));
        }

        const float wanted = aqr::untracked(zoom_at_begin) * event.scale;
        zoom.set(std::clamp(wanted, 0.25f, 4.0f));
        return true;
    };

    const auto reset = [zoom, offset](const aqr::mouse_event&) {
        zoom.set(1.0f);
        offset.set(aqr::point{});
    };

    const aqr::signal hint = std::string();

    const auto hover = [hint](bool inside) {
        hint.set(inside ? "Swipe or pinch to move and zoom. Double-click to reset." : "");
    };

    const auto board =
        aqr::draw(aqr::size{400, 280}, paint)
            .on_pan(pan)
            .on_pinch(pinch)
            .on_double_click(reset)
            .on_hover(hover);
    // --8<-- [end:gestures]

    // --8<-- [start:touch]
    const aqr::signal contacts = 0;

    const auto touch = [contacts](const aqr::touch_event& event) {
        if (event.type == aqr::touch_event_type::down) {
            contacts.set(aqr::untracked(contacts) + 1);
        } else if (event.type != aqr::touch_event_type::move) {
            contacts.set(std::max(aqr::untracked(contacts) - 1, 0));
        }

        return true;
    };

    const auto contacts_text = [contacts] {
        return std::format("{} fingers on the pad", contacts());
    };

    const auto pad =
        aqr::label(contacts_text)
            .padding(aqr::insets::uniform(24))
            .on_touch(touch);
    // --8<-- [end:touch]

    const auto content =
        aqr::column(
            board,
            aqr::label(hint),
            pad
        )
            .spacing(8)
            .padding(aqr::insets::uniform(16));

    const auto shown =
        aqr::window(content)
            .title("Gestures")
            .size(aqr::size{480, 460});
    return aqr::run(shown);
}
