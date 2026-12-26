fn main() {
    let manifest_dir = std::env::var("CARGO_MANIFEST_DIR").unwrap();
    let core_dir = std::path::Path::new(&manifest_dir).join("..");
    let lib_dir = core_dir.join("build").join("windows");
    println!("cargo:rerun-if-changed=../Core/capi.h");
    println!("cargo:rerun-if-changed=web");
    println!("cargo:rerun-if-changed=tauri.conf.json");
    println!("cargo:rerun-if-changed=capabilities");
    println!("cargo:rustc-link-search=native={}", lib_dir.display());
    println!("cargo:rustc-link-lib=static=wraithcore");
    /* The C++ core in wraithcore.lib uses the MSVC C++ standard library. */
    if std::env::var("CARGO_CFG_TARGET_ENV").as_deref() == Ok("msvc") {
        println!("cargo:rustc-link-lib=dylib=msvcprt");
    }
    for lib in [
        "winhttp", "bcrypt", "crypt32", "advapi32", "setupapi", "shell32", "ole32", "oleaut32",
        "wbemuuid", "user32", "gdi32", "iphlpapi", "ws2_32", "oleacc", "shlwapi", "comctl32",
        "dwmapi", "ntdll", "propsys", "winmm", "uxtheme", "gdiplus",
    ] {
        println!("cargo:rustc-link-lib=dylib={lib}");
    }
    let attrs = tauri_build::Attributes::new().windows_attributes(
        tauri_build::WindowsAttributes::new()
            .window_icon_path("../Resources/wraith.ico")
            .app_manifest(include_str!("../App/wraith.manifest")),
    );
    tauri_build::try_build(attrs).expect("tauri-build failed");
}
