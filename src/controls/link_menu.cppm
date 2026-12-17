export module aqr.controls:link_menu;

import std;
import aqr.widgets;
import :menu;

namespace aqr {

/**
    Returns the bundled context menu of label links, with an item that copies the link. Give it to
    a subtree with `aqr::provide(aqr::signal(aqr::link_menu()), content)`.
*/
export link_menu_builder link_menu() {
    return {.build = [](const link_menu_request& request) -> element { return menu(menu_item(request.copy_text).on_click(request.copy)); }};
}

}
