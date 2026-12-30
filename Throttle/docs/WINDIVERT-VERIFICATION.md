# WinDivert 2.2.2-A — SHA-256 verification

The two WinDivert runtime files that Throttle deploys next to its binary were
verified against the official WinDivert 2.2.2-A distribution.

## Official source

- Release page: https://github.com/basil00/WinDivert/releases/tag/v2.2.2
- Asset: `WinDivert-2.2.2-A.zip` (downloaded 2026-12-30, 405,137 bytes)
- Compared files: `WinDivert-2.2.2-A/x64/WinDivert.dll` and
  `WinDivert-2.2.2-A/x64/WinDivert64.sys`

## Result (2026-12-30): identical

| File | SHA-256 (official zip = `vendor/` copy) |
|---|---|
| `WinDivert.dll` | `C1E060EE19444A259B2162F8AF0F3FE8C4428A1C6F694DCE20DE194AC8D7D9A2` |
| `WinDivert64.sys` | `8DA085332782708D8767BCACE5327A6EC7283C17CFB85E40B03CD2323A90DDC2` |

These values also match the hashes that the OpenNetLimit project documents for
the WinDivert 2.2.2 files from the `Native.WinDivert` NuGet package — two
independent sources agree with the bundled copies.

## How to re-verify manually (PowerShell, from the repo root)

```powershell
# 1. Official zip laden und entpacken
Invoke-WebRequest "https://github.com/basil00/WinDivert/releases/download/v2.2.2/WinDivert-2.2.2-A.zip" `
  -OutFile "$env:TEMP\WinDivert-2.2.2-A.zip" -UseBasicParsing
Expand-Archive "$env:TEMP\WinDivert-2.2.2-A.zip" "$env:TEMP\wd-official" -Force

# 2. Hashes vergleichen: offiziell vs. vendor/ vs. deploy-Ziel
$paths = @(
  "$env:TEMP\wd-official\WinDivert-2.2.2-A\x64\WinDivert.dll",
  "$env:TEMP\wd-official\WinDivert-2.2.2-A\x64\WinDivert64.sys",
  "vendor\WinDivert-2.2.2-A\x64\WinDivert.dll",
  "vendor\WinDivert-2.2.2-A\x64\WinDivert64.sys",
  "target\release\WinDivert.dll",
  "target\release\WinDivert64.sys"
)
$paths | ForEach-Object { "{0}  {1}" -f (Get-FileHash $_ -Algorithm SHA256).Hash, $_ }
```

All six lines must show the two hash values from the table above.

## Automatic check in the build

`build.rs` hashes the vendor files on every Windows build and refuses to
deploy them next to the binary when the SHA-256 does not match the official
values above (fail-closed; the build fails with an explanatory
`cargo:warning`). Override — not recommended — with:

```powershell
$env:THROTTLE_ALLOW_UNVERIFIED_WINDIVERT = "1"
cargo build --release
```

## Notes

- The x86 copies under `vendor/WinDivert-2.2.2-A/x86/` are not deployed; the
  build targets x64 only.
- Antivirus/EDR products sometimes flag `WinDivert64.sys` (false positive —
  the same signed driver backs many applications). If it is quarantined,
  restore it and allow it **after** verifying the hash above. A failed driver
  start can leave a stale `WinDivert` service registration pointing at the
  old file location; Throttle's driver-failure report (`src/backend/diagnose.rs`)
  detects this case (Windows error 2 "file not found" with the file present)
  and explains it in the error window and in `%APPDATA%\Throttle\throttle.log`.