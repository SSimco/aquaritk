export module aqr.controls:control_metrics;

import std;
import aqr.core;
import aqr.layout;
import aqr.widgets;

namespace aqr {

/**
    The sizes and motion of the bundled controls. Their colors, fonts and outlines come from
    `aqr::theme`. Give a subtree other metrics with `aqr::provide`.
*/
export struct control_metrics {
    insets control_padding = {12, 6, 12, 6};
    insets field_padding = {8, 5, 8, 5};
    float field_width = 200;
    std::size_t text_area_min_rows = 3;
    std::size_t text_area_max_rows = 3;
    float tab_size = 4;
    float checkbox_size = 18;
    float radio_size = 18;
    float menu_check_size = 14;
    float mark_width = 2;
    float slider_height = 20;
    float track_height = 4;
    float thumb_radius = 8;
    float switch_width = 36;
    float switch_height = 20;
    float switch_thumb_inset = 2;
    motion switch_motion = tween{.duration = std::chrono::milliseconds(150), .curve = ease_out};
    float progress_diameter = 24;
    motion progress_motion = tween{.duration = std::chrono::milliseconds(250), .curve = ease_out};
    std::chrono::milliseconds progress_period{1500};
    insets group_box_padding = {12, 10, 12, 12};
    float group_box_title_spacing = 6;
    float tab_indicator_width = 3;
    float tab_page_spacing = 12;
    float tab_fade_width = 24;
    float tab_close_size = 18;
    float tab_close_mark_size = 8;
    float tab_close_spacing = 6;
    float icon_spacing = 6;
    float table_column_width = 120;
    float table_min_column_width = 32;
    float table_resize_handle_width = 8;
    float grid_item_width = 96;
    float grid_spacing = 8;
};

}
