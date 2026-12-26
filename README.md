# PersonaZ 

Per-app Android device-spoofing Zygisk module compatible with **KernelSU**, **APatch**, and **Magisk** (via built-in Zygisk, **Zygisk Next**, **ReZygisk**, or **NeoZygisk**), with a mobile-first on-device WebUI.

## Architecture

1. **Zygisk Companion IPC**: `preAppSpecialize` never reads `/data/adb` directly inside an app sandbox. It queries a privileged companion handler registered with `REGISTER_ZYGISK_COMPANION`.
2. **Zero-Footprint Exclusion**: Critical OS packages (`android`, `com.android.systemui`, `com.google.android.gms`, `com.android.vending`) and any unselected app (including banking apps) immediately invoke `Option::DLCLOSE_MODULE_LIBRARY`.
3. **In-Memory Build Overrides**: `postAppSpecialize` updates `android.os.Build` and `android.os.Build$VERSION` static fields via JNI inside a guarded local frame with exception clearing.
4. **Scoped Native Property Hooks**: Optional Zygisk `pltHookRegister` intercepts `__system_property_get`, `__system_property_find`, `__system_property_read`, and `__system_property_read_callback` strictly inside matched app processes for allowlisted `ro.product.*`, `ro.build.*`, and `ro.soc.*` keys.
5. **No Global `resetprop`**: System-wide properties remain completely untouched.

## Safety Guardrails

- **Real SDK Cap**: Refuses to raise `ro.build.version.sdk` or `Build.VERSION.SDK_INT` above the device's real API level.
- **Blocked Prefixes**: Denies `ro.boot.*`, `ro.crypto.*`, `ro.secure`, `ro.debuggable`, `ro.product.cpu.abi*`, `ro.product.first_api_level`, `partition.*`, `selinux.*`, and `persist.*`.
- **Safe-Mode Disable Flag**: Creating `/data/adb/personaz/disable` or `/data/adb/modules/personaz/disable` immediately bypasses all hooks.

### Single-Command ADB Rollback / Disable

```bash
adb shell su -c "touch /data/adb/personaz/disable /data/adb/modules/personaz/disable && pkill -f personaz || true && reboot"
```

To re-enable later:

```bash
adb shell su -c "rm -f /data/adb/personaz/disable /data/adb/modules/personaz/disable && reboot"
```

## Build Instructions

### Option A: Local NDK + CMake Build (Linux / macOS / WSL)

1. Install Android NDK r26d or r27c, CMake 3.22+, Ninja, and `zip`.
2. Export `ANDROID_NDK_HOME` and run:

```bash
export ANDROID_NDK_HOME="/path/to/android-ndk-r27c"
chmod +x build.sh
./build.sh
```

The flashable archive is written to `dist/personaz-v1.0.0.zip`.

### Option B: GitHub Actions CI

Push this extracted directory to a GitHub repository. The included `.github/workflows/build.yml` automatically builds `arm64-v8a.so` and `armeabi-v7a.so` with 16 KB ELF page alignment and publishes `PersonaZ-flashable-module` as a downloadable artifact.

### Option C: `ndk-build`

```bash
$ANDROID_NDK_HOME/ndk-build NDK_PROJECT_PATH=. NDK_APPLICATION_MK=jni/Application.mk APP_BUILD_SCRIPT=jni/Android.mk
```

Then copy `libs/arm64-v8a/libpersonaz.so` to `zygisk/arm64-v8a.so` and `libs/armeabi-v7a/libpersonaz.so` to `zygisk/armeabi-v7a.so`.

## Compatibility & WebUI

- **KernelSU / APatch**: Open the module's **WebUI** button directly inside the manager app. Uses the native `ksu.exec` bridge.
- **Magisk**: Requires a WebUI companion app (such as KsuWebUIStandalone) or edit `/data/adb/personaz/config.json` directly. Opening `webroot/index.html` without the `ksu.exec` bridge displays a clear fallback notice.
- **Persistent Config**: Stored at `/data/adb/personaz/config.json` so your profiles and per-app rules survive module upgrades.

## Warnings

- Spoofing device model strings can violate game Terms of Service and trigger anti-cheat bans. Use at your own risk on test or non-competitive accounts.
- Build and property spoofing only unlocks client-side whitelisted UI toggles (such as high-FPS presets). It does not add physical GPU, RAM, or thermal headroom.
- 
## Proof
- Here quick screen shot pic to prove the module is working.

| Proof 1 | Proof 2 |
| :---: | :---: |
| <img width="240" alt="8252" src="https://github.com/user-attachments/assets/5509573f-2756-413d-87a6-b6f307f262b4" /> | <img width="240" alt="8253" src="https://github.com/user-attachments/assets/879495b9-aff8-41dd-84e8-5bc887ec8a6e" /> |

<img width="240" alt="8254" src="https://github.com/user-attachments/assets/1475a8e0-9dbc-4ad6-ace1-0b59fc1af02b" />

- If incounter any buges or error just report it.
- Want any changes in the module request your suggestions I will try my best to import it. 
