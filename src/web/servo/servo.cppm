export module aqr.web.servo;

import std;
export import aqr.widgets;

namespace aqr {

/**
    Creates an experimental Servo engine for web_view.
    Call once per process on the UI thread, and share the engine between views.
    The engine supports URL loading, standalone HTML, and mouse and keyboard input.
*/
export std::expected<std::shared_ptr<web_engine>, std::string> create_servo_engine();

}
