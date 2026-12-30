//! Build script: embed a Windows application manifest requesting
//! Administrator elevation (release builds only), embed the application icon,
//! and deploy the SHA-256-verified WinDivert runtime files next to the binary.

fn main() {
    // Only embed in release builds: the manifest also lands in test binaries,
    // which then refuse to run without elevation (os error 740).
    #[cfg(target_os = "windows")]
    if std::env::var("PROFILE").as_deref() == Ok("release") {
        use embed_manifest::manifest::ExecutionLevel;
        use embed_manifest::{embed_manifest, new_manifest};

        embed_manifest(
            new_manifest("Throttle.App")
                .requested_execution_level(ExecutionLevel::RequireAdministrator),
        )
        .expect("failed to embed requireAdministrator manifest");
    }

    // Embed the application icon into the executable so it shows in Explorer,
    // the taskbar, and shortcuts. Non-fatal: a missing resource compiler must
    // not break the build (the in-app window icon is set separately at runtime).
    #[cfg(target_os = "windows")]
    if std::path::Path::new("assets/throttle.ico").exists() {
        let mut res = winresource::WindowsResource::new();
        res.set_icon("assets/throttle.ico");
        if let Err(e) = res.compile() {
            println!("cargo:warning=icon embed skipped: {e}");
        }
    }

    // Place WinDivert.dll + WinDivert64.sys next to the built binary, after
    // verifying them against the official WinDivert 2.2.2-A release.
    // See docs/WINDIVERT-VERIFICATION.md.
    #[cfg(target_os = "windows")]
    deploy_windivert();

    println!("cargo:rerun-if-changed=build.rs");
    println!("cargo:rerun-if-changed=throttle.exe.manifest");
    println!("cargo:rerun-if-changed=assets/throttle.ico");
    println!("cargo:rerun-if-changed=vendor/WinDivert-2.2.2-A/x64/WinDivert.dll");
    println!("cargo:rerun-if-changed=vendor/WinDivert-2.2.2-A/x64/WinDivert64.sys");
}

/// SHA-256 (lowercase hex) of the official WinDivert 2.2.2-A x64 runtime
/// files, downloaded from https://github.com/basil00/WinDivert/releases/tag/v2.2.2
/// and verified byte-identical to the vendor/ copies on 2026-12-30.
const EXPECTED_DLL_SHA256: &str =
    "c1e060ee19444a259b2162f8af0f3fe8c4428a1c6f694dce20de194ac8d7d9a2";
const EXPECTED_SYS_SHA256: &str =
    "8da085332782708d8767bcace5327a6ec7283c17cfb85e40b03cd2323a90ddc2";

/// Copy the two WinDivert runtime files into `target/<profile>/`, refusing to
/// deploy anything whose SHA-256 does not match the official release values.
/// Set `THROTTLE_ALLOW_UNVERIFIED_WINDIVERT=1` to deploy anyway (logged).
#[cfg(target_os = "windows")]
fn deploy_windivert() {
    let manifest_dir = std::path::PathBuf::from(
        std::env::var("CARGO_MANIFEST_DIR").expect("CARGO_MANIFEST_DIR not set"),
    );
    let profile = std::env::var("PROFILE").unwrap_or_else(|_| "debug".to_string());
    let out_dir = manifest_dir.join("target").join(profile);
    if std::fs::create_dir_all(&out_dir).is_err() {
        println!(
            "cargo:warning=WinDivert deploy skipped: cannot create {}",
            out_dir.display()
        );
        return;
    }
    let src_dir = manifest_dir
        .join("vendor")
        .join("WinDivert-2.2.2-A")
        .join("x64");
    for (file, expected) in [
        ("WinDivert.dll", EXPECTED_DLL_SHA256),
        ("WinDivert64.sys", EXPECTED_SYS_SHA256),
    ] {
        let from = src_dir.join(file);
        let bytes = match std::fs::read(&from) {
            Ok(b) => b,
            Err(e) => {
                println!("cargo:warning=WinDivert deploy skipped: {file}: {e}");
                continue;
            }
        };
        let hash = sha256_hex(&bytes);
        if hash != expected {
            if std::env::var("THROTTLE_ALLOW_UNVERIFIED_WINDIVERT").is_ok() {
                println!(
                    "cargo:warning=!!! UNVERIFIED WinDivert runtime DEPLOYED: {file} SHA256 {hash} \
                     != official {expected}. Override THROTTLE_ALLOW_UNVERIFIED_WINDIVERT is set - \
                     this build ships an UNVERIFIED kernel driver. !!!"
                );
            } else {
                println!(
                    "cargo:warning=WinDivert {file}: SHA256 {hash} does NOT match the official \
                     WinDivert 2.2.2-A value {expected}. Refusing to deploy. Replace the vendor \
                     file with the official one, or set THROTTLE_ALLOW_UNVERIFIED_WINDIVERT=1."
                );
                std::process::exit(1);
            }
        } else {
            println!("cargo:warning=WinDivert {file}: SHA256 {hash} OK (official 2.2.2-A)");
        }
        let to = out_dir.join(file);
        if let Err(e) = std::fs::write(&to, &bytes) {
            println!("cargo:warning=WinDivert deploy failed for {file}: {e}");
        }
    }
}

#[cfg(target_os = "windows")]
fn sha256_hex(bytes: &[u8]) -> String {
    use sha2::{Digest, Sha256};
    Sha256::digest(bytes)
        .iter()
        .map(|b| format!("{b:02x}"))
        .collect()
}