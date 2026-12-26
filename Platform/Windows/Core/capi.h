/* C ABI for the Wraith Spoofer core, used by the Tauri/Rust Windows UI. */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/* Flow events delivered to the registered callback (any thread): */
/* 0 = log step started, 1 = log step done, 2 = log step failed,        */
/* 3 = progress value, 4 = flow finished successfully, 5 = flow failed. */
typedef void (*wapi_event_cb)(int kind, const char *text, double value, void *user);

void wapi_set_event_callback(wapi_event_cb cb, void *user);
void wapi_free(void *ptr);

/* Loads state, accounts and machine info; runs the boot check. */
int wapi_init(void);

/* Full UI snapshot as JSON (state, editable identity, environment, accounts). */
char *wapi_snapshot(void);

/* Persists a boolean setting: "cleanTraces" or "deepDisk". */
char *wapi_set_flag(const char *name, int value);

/* Customize Value editing commands (identity JSON in/out). */
int wapi_field_count(void);
char *wapi_validate_identity(const char *identity_json, int advanced, int has_battery);
char *wapi_save_customization(const char *identity_json, int advanced);
char *wapi_reroll_field(const char *identity_json, int field);
char *wapi_apply_preset(const char *identity_json, int kind, int index);
char *wapi_randomize_identity(const char *identity_json);
char *wapi_presets(void);

/* Spoof / revert flows run on a worker thread and report through the callback. */
int wapi_start_spoof(void);
int wapi_start_revert(void);

char *wapi_boot_check(void);
char *wapi_probe(void);

/* Accounts. */
char *wapi_import_account(const char *cookie_raw);
void wapi_remove_account(long long id);
char *wapi_launch_roblox(long long account_id);

void wapi_open_data_folder(void);

#ifdef __cplusplus
}
#endif
