#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

use std::ffi::{CStr, CString};
use std::os::raw::{c_char, c_double, c_int, c_longlong, c_void};
use std::path::PathBuf;
use std::sync::OnceLock;

use serde_json::{json, Value};
use tauri::{AppHandle, Emitter};

extern "C" {
    fn wapi_set_event_callback(
        cb: Option<extern "C" fn(c_int, *const c_char, c_double, *mut c_void)>,
        user: *mut c_void,
    );
    fn wapi_free(ptr: *mut c_void);
    fn wapi_init() -> c_int;
    fn wapi_snapshot() -> *mut c_char;
    fn wapi_set_flag(name: *const c_char, value: c_int) -> *mut c_char;
    fn wapi_field_count() -> c_int;
    fn wapi_validate_identity(identity_json: *const c_char, advanced: c_int, has_battery: c_int) -> *mut c_char;
    fn wapi_save_customization(identity_json: *const c_char, advanced: c_int) -> *mut c_char;
    fn wapi_reroll_field(identity_json: *const c_char, field: c_int) -> *mut c_char;
    fn wapi_apply_preset(identity_json: *const c_char, kind: c_int, index: c_int) -> *mut c_char;
    fn wapi_randomize_identity(identity_json: *const c_char) -> *mut c_char;
    fn wapi_presets() -> *mut c_char;
    fn wapi_start_spoof() -> c_int;
    fn wapi_start_revert() -> c_int;
    fn wapi_boot_check() -> *mut c_char;
    fn wapi_probe() -> *mut c_char;
    fn wapi_import_account(cookie_raw: *const c_char) -> *mut c_char;
    fn wapi_remove_account(id: c_longlong);
    fn wapi_launch_roblox(account_id: c_longlong) -> *mut c_char;
    fn wapi_open_data_folder();
}

static APP: OnceLock<AppHandle> = OnceLock::new();

fn take_string(ptr: *mut c_char) -> String {
    if ptr.is_null() {
        return String::new();
    }
    let text = unsafe { CStr::from_ptr(ptr) }.to_string_lossy().into_owned();
    unsafe { wapi_free(ptr as *mut c_void) };
    text
}

fn take_json(ptr: *mut c_char) -> Value {
    serde_json::from_str(&take_string(ptr)).unwrap_or(Value::Null)
}

fn c_string(text: &str) -> CString {
    CString::new(text.replace('\0', "")).unwrap_or_else(|_| CString::new("").unwrap())
}

extern "C" fn on_wapi_event(kind: c_int, text: *const c_char, value: c_double, _user: *mut c_void) {
    let text = if text.is_null() {
        String::new()
    } else {
        unsafe { CStr::from_ptr(text) }.to_string_lossy().into_owned()
    };
    if let Some(app) = APP.get() {
        let _ = app.emit(
            "wapi-event",
            json!({ "kind": kind, "text": text, "value": value }),
        );
    }
}

#[tauri::command]
fn snapshot() -> Value {
    take_json(unsafe { wapi_snapshot() })
}

#[tauri::command]
fn set_flag(name: String, value: bool) -> Value {
    let key = c_string(&name);
    let _ = take_string(unsafe { wapi_set_flag(key.as_ptr(), if value { 1 } else { 0 }) });
    snapshot()
}

#[tauri::command]
fn field_count() -> i32 {
    unsafe { wapi_field_count() }
}

#[tauri::command]
fn validate_identity(identity: Value, advanced: bool, has_battery: bool) -> String {
    let json = serde_json::to_string(&identity).unwrap_or_default();
    let text = c_string(&json);
    take_string(unsafe {
        wapi_validate_identity(text.as_ptr(), advanced as c_int, has_battery as c_int)
    })
}

#[tauri::command]
fn save_customization(identity: Value, advanced: bool) -> Result<Value, String> {
    let json = serde_json::to_string(&identity).unwrap_or_default();
    let text = c_string(&json);
    let error = take_string(unsafe { wapi_save_customization(text.as_ptr(), advanced as c_int) });
    if error.is_empty() {
        Ok(snapshot())
    } else {
        Err(error)
    }
}

#[tauri::command]
fn reroll_field(identity: Value, field: i32) -> Value {
    let json = serde_json::to_string(&identity).unwrap_or_default();
    let text = c_string(&json);
    take_json(unsafe { wapi_reroll_field(text.as_ptr(), field) })
}

#[tauri::command]
fn apply_preset(identity: Value, kind: i32, index: i32) -> Value {
    let json = serde_json::to_string(&identity).unwrap_or_default();
    let text = c_string(&json);
    take_json(unsafe { wapi_apply_preset(text.as_ptr(), kind, index) })
}

#[tauri::command]
fn randomize_identity(identity: Value) -> Value {
    let json = serde_json::to_string(&identity).unwrap_or_default();
    let text = c_string(&json);
    take_json(unsafe { wapi_randomize_identity(text.as_ptr()) })
}

#[tauri::command]
fn presets() -> Value {
    take_json(unsafe { wapi_presets() })
}

#[tauri::command]
fn start_spoof() -> Result<(), String> {
    if unsafe { wapi_start_spoof() } == 0 {
        Ok(())
    } else {
        Err("A spoof flow is already running.".to_string())
    }
}

#[tauri::command]
fn start_revert() -> Result<(), String> {
    if unsafe { wapi_start_revert() } == 0 {
        Ok(())
    } else {
        Err("A spoof flow is already running.".to_string())
    }
}

#[tauri::command]
async fn boot_check() -> String {
    tauri::async_runtime::spawn_blocking(|| take_string(unsafe { wapi_boot_check() }))
        .await
        .unwrap_or_default()
}

#[tauri::command]
async fn probe() -> Value {
    tauri::async_runtime::spawn_blocking(|| take_json(unsafe { wapi_probe() }))
        .await
        .unwrap_or(Value::Null)
}

#[tauri::command]
async fn import_account(cookie: String) -> Value {
    tauri::async_runtime::spawn_blocking(move || {
        let raw = c_string(&cookie);
        take_json(unsafe { wapi_import_account(raw.as_ptr()) })
    })
    .await
    .unwrap_or(Value::Null)
}

#[tauri::command]
fn remove_account(id: i64) -> Value {
    unsafe { wapi_remove_account(id as c_longlong) };
    snapshot()
}

#[tauri::command]
fn launch_roblox(account_id: i64) -> Value {
    take_json(unsafe { wapi_launch_roblox(account_id as c_longlong) })
}

#[tauri::command]
fn open_data_folder() {
    unsafe { wapi_open_data_folder() };
}

#[tauri::command]
fn avatar_data(avatars_dir: String, file: String) -> Vec<u8> {
    if file.is_empty() || file.contains("..") || file.contains('/') || file.contains('\\') {
        return Vec::new();
    }
    let mut path = PathBuf::from(avatars_dir);
    path.push(file);
    std::fs::read(path).unwrap_or_default()
}

fn main() {
    unsafe { wapi_init() };

    tauri::Builder::default()
        .invoke_handler(tauri::generate_handler![
            snapshot,
            set_flag,
            field_count,
            validate_identity,
            save_customization,
            reroll_field,
            apply_preset,
            randomize_identity,
            presets,
            start_spoof,
            start_revert,
            boot_check,
            probe,
            import_account,
            remove_account,
            launch_roblox,
            open_data_folder,
            avatar_data
        ])
        .setup(|app| {
            let _ = APP.set(app.handle().clone());
            unsafe { wapi_set_event_callback(Some(on_wapi_event), std::ptr::null_mut()) };
            Ok(())
        })
        .run(tauri::generate_context!())
        .expect("error while running Wraith Spoofer");
}
