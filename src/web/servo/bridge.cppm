module aqr.web.servo:bridge;

import std;

namespace aqr::detail {

struct Servo;
struct aqr_servo_view;

struct aqr_servo_modifiers {
    bool shift;
    bool control;
    bool alt;
    bool super;
};

struct aqr_servo_key_event {
    const char* key;
    const char* code;
    std::uint32_t location;
    bool pressed;
    bool repeat;
    aqr_servo_modifiers modifiers;
};

enum class aqr_servo_accessibility_role : std::uint8_t {
    group,
    label,
    separator,
    list,
    document,
    heading,
    link,
};

struct aqr_servo_accessibility_node {
    std::uint64_t id;
    std::size_t parent;
    aqr_servo_accessibility_role role;
    bool focused;
    bool focusable;
    bool disabled;
    bool clickable;
    const char* name;
    std::size_t name_length;
    float x;
    float y;
    float width;
    float height;
};

extern "C" {

using aqr_servo_frame_ready = void (*)(void* data);
using aqr_servo_load_changed = void (*)(bool loading, void* data);
using aqr_servo_pixels = void (*)(const std::uint8_t* pixels, std::uint32_t width, std::uint32_t height, void* data);
using aqr_servo_script_result = void (*)(std::uint64_t id, bool success, const char* text, std::size_t length, void* data);
using aqr_servo_accessibility_id = std::uint64_t (*)();
using aqr_servo_accessibility_append = void (*)(const aqr_servo_accessibility_node* node, void* data);

Servo* aqr_servo_start(void (*wake)());
void aqr_servo_stop(Servo* engine);
void aqr_servo_dispatch(const Servo* engine);
aqr_servo_view* aqr_servo_open_page(const Servo* engine, aqr_servo_frame_ready ready, aqr_servo_load_changed status, void* data);
void aqr_servo_close_page(aqr_servo_view* view);
void aqr_servo_resize(const aqr_servo_view* view, std::uint32_t width, std::uint32_t height, float scale);
bool aqr_servo_load(const aqr_servo_view* view, const char* url);
void aqr_servo_evaluate(const aqr_servo_view* view, const char* script, std::size_t length, std::uint64_t id, aqr_servo_script_result done);
bool aqr_servo_accessibility_snapshot(const aqr_servo_view* view, float scale, aqr_servo_accessibility_id new_id, aqr_servo_accessibility_append append, void* data);
bool aqr_servo_accessibility_click(const aqr_servo_view* view, std::uint64_t id);
// The Servo bridge calls capture synchronously with borrowed pixels when a frame is available.
void aqr_servo_paint(const aqr_servo_view* view, aqr_servo_pixels capture, void* data);
void aqr_servo_focus(const aqr_servo_view* view, bool focused);
void aqr_servo_mouse_move(const aqr_servo_view* view, float x, float y);
void aqr_servo_mouse_leave(const aqr_servo_view* view);
void aqr_servo_mouse_button(const aqr_servo_view* view, float x, float y, std::uint16_t button, bool pressed);
void aqr_servo_wheel(const aqr_servo_view* view, float x, float y, double dx, double dy, aqr_servo_modifiers modifiers);
void aqr_servo_key(const aqr_servo_view* view, const aqr_servo_key_event* event);
}

}
