#!/system/bin/sh
SKIPUNZIP=0

PERSIST_DIR="/data/adb/personaz"
LOG_DIR="${PERSIST_DIR}/logs"

ui_print "*****************************************"
ui_print " PersonaZ v1.0.0"
ui_print " Per-App Zygisk Device Spoofing Module"
ui_print "*****************************************"

# Detect root manager and Zygisk runtime
if [ -n "${KSU}" ]; then
    ui_print "- Root manager: KernelSU (ver ${KSU_VER:-unknown})"
elif [ -n "${APATCH}" ]; then
    ui_print "- Root manager: APatch (ver ${APATCH_VER:-unknown})"
else
    ui_print "- Root manager: Magisk (ver ${MAGISK_VER:-unknown})"
fi

if [ ! -d "$MODPATH/zygisk" ]; then
    abort "! Missing zygisk/*.so libraries. Compile native libs before packaging."
fi

# Verify at least one matching ABI exists
ARCH=$(getprop ro.product.cpu.abi)
ui_print "- Device ABI: ${ARCH}"
case "$ARCH" in
    arm64-v8a)
        [ -f "$MODPATH/zygisk/arm64-v8a.so" ] || abort "! Missing zygisk/arm64-v8a.so"
        ;;
    armeabi-v7a|armeabi)
        [ -f "$MODPATH/zygisk/armeabi-v7a.so" ] || abort "! Missing zygisk/armeabi-v7a.so"
        ;;
    *)
        ui_print "! Warning: Unsupported ABI ${ARCH}; module targets arm64-v8a and armeabi-v7a."
        ;;
esac

# Create persistent config directory surviving module updates
mkdir -p "$PERSIST_DIR" "$LOG_DIR"
if [ ! -f "${PERSIST_DIR}/config.json" ]; then
    if [ -f "$MODPATH/config/default_config.json" ]; then
        cp "$MODPATH/config/default_config.json" "${PERSIST_DIR}/config.json"
        ui_print "- Installed default config to ${PERSIST_DIR}/config.json"
    fi
else
    ui_print "- Preserved existing ${PERSIST_DIR}/config.json"
fi

# Ensure clean permissions
set_perm_recursive "$MODPATH" 0 0 0755 0644
set_perm "$MODPATH/post-fs-data.sh" 0 0 0755
set_perm "$MODPATH/service.sh" 0 0 0755
set_perm "$MODPATH/action.sh" 0 0 0755
set_perm "$MODPATH/uninstall.sh" 0 0 0755
set_perm_recursive "$PERSIST_DIR" 0 0 0755 0644

ui_print "- Install complete. Open WebUI (KernelSU/APatch) to select target apps."
ui_print "- Remember: No global resetprop changes are applied."
