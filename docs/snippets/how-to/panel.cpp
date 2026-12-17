import aqr;
import std;

int main(int, char**) {
    const auto content =
        aqr::row(
            aqr::label("My panel"),
            aqr::button("Quit").on_click(aqr::quit)
        )
            .spacing(12);

    // --8<-- [start:run]
    const auto panel =
        aqr::layer_surface(content)
            .anchors(aqr::layer_anchors{.top = true, .left = true, .right = true})
            .auto_exclusive_zone()
            .layer_namespace("panel");
    return aqr::run(panel);
    // --8<-- [end:run]
}
