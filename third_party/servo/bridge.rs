mod accessibility;

use std::cell::RefCell;
use std::ffi::{CStr, c_char, c_void};
use std::ptr;
use std::rc::{Rc, Weak};

use dpi::PhysicalSize;
use euclid::Scale;
use serde_json::{Map, Value};
use servo::{
    Code, DeviceIntRect, DevicePoint, EventLoopWaker, InputEvent, JSValue,
    JavaScriptEvaluationError, KeyState, KeyboardEvent, LoadStatus, Location, Modifiers,
    MouseButton, MouseButtonAction, MouseButtonEvent, MouseLeftViewportEvent, MouseMoveEvent,
    NamedKey, Opts, Preferences, Servo, ServoBuilder, SoftwareRenderingContext, WebView,
    WebViewBuilder, WebViewDelegate, WheelDelta, WheelEvent, WheelMode, accesskit::TreeUpdate,
};

use accessibility::{Accessibility, SnapshotNode};

struct Waker(extern "C" fn());

impl EventLoopWaker for Waker {
    fn clone_box(&self) -> Box<dyn EventLoopWaker> {
        Box::new(Self(self.0))
    }

    fn wake(&self) {
        self.0();
    }
}

struct Callbacks {
    frame_ready: extern "C" fn(*mut c_void),
    load_changed: extern "C" fn(bool, *mut c_void),
    data: *mut c_void,
    accessibility: RefCell<Accessibility>,
}

struct Delegate(Weak<Callbacks>);

impl WebViewDelegate for Delegate {
    fn notify_new_frame_ready(&self, _view: WebView) {
        if let Some(callbacks) = self.0.upgrade() {
            (callbacks.frame_ready)(callbacks.data);
        }
    }

    fn notify_load_status_changed(&self, _view: WebView, status: LoadStatus) {
        if let Some(callbacks) = self.0.upgrade() {
            let loading = !matches!(status, LoadStatus::Complete | LoadStatus::Stopped);
            (callbacks.load_changed)(loading, callbacks.data);
        }
    }

    fn notify_accessibility_tree_update(&self, view: WebView, update: TreeUpdate) {
        if let (Some(callbacks), Some(id)) = (self.0.upgrade(), view.accesskit_tree_id()) {
            callbacks.accessibility.borrow_mut().update(id, update);
        }
    }

    fn notify_page_title_changed(&self, _view: WebView, _title: Option<String>) {
        if let Some(callbacks) = self.0.upgrade() {
            callbacks.accessibility.borrow_mut().dirty = true;
        }
    }
}

pub struct Page {
    callbacks: Rc<Callbacks>,
    view: WebView,
    engine: Servo,
}

#[unsafe(no_mangle)]
pub extern "C" fn aqr_servo_start(wake: extern "C" fn()) -> *mut Servo {
    let opts = Opts {
        temporary_storage: true,
        ..Opts::default()
    };
    let engine = ServoBuilder::default()
        .opts(opts)
        .preferences(Preferences {
            accessibility_enabled: true,
            ..Preferences::default()
        })
        .event_loop_waker(Box::new(Waker(wake)))
        .build();
    Box::into_raw(Box::new(engine))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn aqr_servo_stop(engine: *mut Servo) {
    drop(unsafe { Box::from_raw(engine) });
}

#[unsafe(no_mangle)]
pub extern "C" fn aqr_servo_dispatch(engine: &Servo) {
    engine.spin_event_loop();
}

#[unsafe(no_mangle)]
pub extern "C" fn aqr_servo_open_page(
    engine: &Servo,
    frame_ready: extern "C" fn(*mut c_void),
    load_changed: extern "C" fn(bool, *mut c_void),
    data: *mut c_void,
) -> *mut Page {
    let Ok(context) = SoftwareRenderingContext::new(PhysicalSize::new(1, 1)) else {
        return ptr::null_mut();
    };
    let callbacks = Rc::new(Callbacks {
        frame_ready,
        load_changed,
        data,
        accessibility: RefCell::default(),
    });
    let view = WebViewBuilder::new(engine, Rc::new(context))
        .delegate(Rc::new(Delegate(Rc::downgrade(&callbacks))))
        .build();
    view.set_focused(false);
    view.set_accessibility_active(true);
    Box::into_raw(Box::new(Page { callbacks, view, engine: engine.clone() }))
}

#[unsafe(no_mangle)]
pub extern "C" fn aqr_servo_accessibility_snapshot(
    page: &Page,
    scale: f32,
    new_id: extern "C" fn() -> u64,
    append: extern "C" fn(&SnapshotNode, *mut c_void),
    data: *mut c_void,
) -> bool {
    page.callbacks.accessibility.borrow_mut().snapshot(
        scale,
        page.view.page_title().as_deref().unwrap_or_default(),
        new_id,
        append,
        data,
    )
}

#[unsafe(no_mangle)]
pub extern "C" fn aqr_servo_accessibility_click(page: &Page, id: u64) -> bool {
    let Some(request) = page.callbacks.accessibility.borrow().click(id) else {
        return false;
    };
    page.engine.forward_accessibility_action(request);
    true
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn aqr_servo_close_page(page: *mut Page) {
    drop(unsafe { Box::from_raw(page) });
}

#[unsafe(no_mangle)]
pub extern "C" fn aqr_servo_resize(page: &Page, width: u32, height: u32, scale: f32) {
    page.view.set_hidpi_scale_factor(Scale::new(scale));
    page.view.resize(PhysicalSize::new(width, height));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn aqr_servo_load(page: &Page, url: *const c_char) -> bool {
    let Ok(url) = unsafe { CStr::from_ptr(url) }.to_str() else {
        return false;
    };
    let Ok(url) = url.parse() else {
        return false;
    };
    page.view.load(url);
    true
}

fn script_json(value: JSValue) -> Result<Value, &'static str> {
    match value {
        JSValue::Undefined | JSValue::Null => Ok(Value::Null),
        JSValue::Boolean(value) => Ok(Value::Bool(value)),
        JSValue::Number(value) => Ok(Value::from(value)),
        JSValue::String(value) => Ok(Value::String(value)),
        JSValue::Array(values) => values
            .into_iter()
            .map(script_json)
            .collect::<Result<Vec<_>, _>>()
            .map(Value::Array),
        JSValue::Object(values) => values
            .into_iter()
            .map(|(key, value)| script_json(value).map(|value| (key, value)))
            .collect::<Result<Map<_, _>, _>>()
            .map(Value::Object),
        JSValue::Element(_) | JSValue::ShadowRoot(_) | JSValue::Frame(_) | JSValue::Window(_) => {
            Err("The Servo script returned a DOM reference that cannot be represented as JSON.")
        }
    }
}

fn script_error(error: JavaScriptEvaluationError) -> String {
    match error {
        JavaScriptEvaluationError::DocumentNotFound => "The Servo script's document closed.",
        JavaScriptEvaluationError::CompilationFailure => "Servo could not compile the script.",
        JavaScriptEvaluationError::EvaluationFailure(Some(error)) => return error.message,
        JavaScriptEvaluationError::EvaluationFailure(None) => "The Servo script failed.",
        JavaScriptEvaluationError::InternalError => "Servo could not evaluate the script.",
        JavaScriptEvaluationError::WebViewNotReady => {
            "The Servo page is not ready to evaluate scripts."
        }
        JavaScriptEvaluationError::SerializationError(_) => {
            "Servo could not serialize the script result."
        }
    }
    .to_owned()
}

type ScriptResult = extern "C" fn(u64, bool, *const c_char, usize, *mut c_void);

#[unsafe(no_mangle)]
pub unsafe extern "C" fn aqr_servo_evaluate(
    page: &Page,
    script: *const c_char,
    length: usize,
    id: u64,
    done: ScriptResult,
) {
    let bytes = unsafe { std::slice::from_raw_parts(script.cast::<u8>(), length) };
    let Ok(script) = std::str::from_utf8(bytes) else {
        let error = "Servo needs a UTF-8 script.";
        done(
            id,
            false,
            error.as_ptr().cast(),
            error.len(),
            page.callbacks.data,
        );
        return;
    };
    let callbacks = Rc::downgrade(&page.callbacks);
    page.view.evaluate_javascript(script, move |result| {
        let Some(callbacks) = callbacks.upgrade() else {
            return;
        };
        let (success, text) = match result {
            Ok(value) => match script_json(value) {
                Ok(json) => (true, json.to_string()),
                Err(error) => (false, error.to_owned()),
            },
            Err(error) => (false, script_error(error)),
        };
        done(
            id,
            success,
            text.as_ptr().cast(),
            text.len(),
            callbacks.data,
        );
    });
}

type Pixels = extern "C" fn(*const u8, u32, u32, *mut c_void);

#[unsafe(no_mangle)]
pub extern "C" fn aqr_servo_paint(page: &Page, capture: Option<Pixels>, data: *mut c_void) {
    page.view.paint();
    if let Some(capture) = capture {
        let context = page.view.rendering_context();
        let bounds = DeviceIntRect::from_size(context.size2d().to_i32());
        if let Some(image) = context.read_to_image(bounds) {
            capture(image.as_ptr(), image.width(), image.height(), data);
        }
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn aqr_servo_focus(page: &Page, focused: bool) {
    page.view.set_focused(focused);
}

#[unsafe(no_mangle)]
pub extern "C" fn aqr_servo_mouse_move(page: &Page, x: f32, y: f32) {
    let point = DevicePoint::new(x, y).into();
    page.view
        .notify_input_event(InputEvent::MouseMove(MouseMoveEvent::new(point)));
}

#[unsafe(no_mangle)]
pub extern "C" fn aqr_servo_mouse_leave(page: &Page) {
    page.view.notify_input_event(InputEvent::MouseLeftViewport(
        MouseLeftViewportEvent::default(),
    ));
}

#[unsafe(no_mangle)]
pub extern "C" fn aqr_servo_mouse_button(page: &Page, x: f32, y: f32, button: u16, pressed: bool) {
    let point = DevicePoint::new(x, y).into();
    let action = if pressed {
        MouseButtonAction::Down
    } else {
        MouseButtonAction::Up
    };
    page.view
        .notify_input_event(InputEvent::MouseButton(MouseButtonEvent::new(
            action,
            MouseButton::from(button),
            point,
        )));
}

#[unsafe(no_mangle)]
pub extern "C" fn aqr_servo_wheel(
    page: &Page,
    x: f32,
    y: f32,
    dx: f64,
    dy: f64,
    modifiers: KeyModifiers,
) {
    let point = DevicePoint::new(x, y).into();
    let delta = WheelDelta {
        x: dx,
        y: dy,
        z: 0.0,
        mode: WheelMode::DeltaPixel,
    };
    page.view
        .notify_input_event(InputEvent::Wheel(WheelEvent::new(
            delta,
            point,
            modifiers.into(),
        )));
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct KeyModifiers {
    shift: bool,
    control: bool,
    alt: bool,
    super_key: bool,
}

impl From<KeyModifiers> for Modifiers {
    fn from(keys: KeyModifiers) -> Self {
        let mut modifiers = Self::empty();
        modifiers.set(Self::SHIFT, keys.shift);
        modifiers.set(Self::CONTROL, keys.control);
        modifiers.set(Self::ALT, keys.alt);
        modifiers.set(Self::META, keys.super_key);
        modifiers
    }
}

#[repr(C)]
pub struct KeyEvent {
    key: *const c_char,
    code: *const c_char,
    location: u32,
    pressed: bool,
    repeat: bool,
    modifiers: KeyModifiers,
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn aqr_servo_key(page: &Page, event: &KeyEvent) {
    let key = unsafe { CStr::from_ptr(event.key) }
        .to_str()
        .ok()
        .and_then(|key| key.parse().ok())
        .unwrap_or(NamedKey::Unidentified.into());
    let code = unsafe { CStr::from_ptr(event.code) }
        .to_str()
        .ok()
        .and_then(|code| code.parse().ok())
        .unwrap_or(Code::Unidentified);
    let location = match event.location {
        1 => Location::Left,
        2 => Location::Right,
        3 => Location::Numpad,
        _ => Location::Standard,
    };
    let state = if event.pressed {
        KeyState::Down
    } else {
        KeyState::Up
    };
    page.view
        .notify_input_event(InputEvent::Keyboard(KeyboardEvent::new_without_event(
            state,
            key,
            code,
            location,
            event.modifiers.into(),
            event.repeat,
            false,
        )));
}
