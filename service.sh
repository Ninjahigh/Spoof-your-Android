#!/system/bin/sh
MODDIR="${0%/*}"
PERSIST_DIR="/data/adb/personaz"
LOG_DIR="${PERSIST_DIR}/logs"
LOG_FILE="${LOG_DIR}/personaz.log"

# Wait for boot completion before logging runtime diagnostics
while [ "$(getprop sys.boot_completed)" != "1" ]; do
    sleep 2
done

mkdir -p "$LOG_DIR"

# Rotate log if > 512 KiB
if [ -f "$LOG_FILE" ]; then
    SIZE=$(wc -c < "$LOG_FILE" 2>/dev/null || echo 0)
    if [ "$SIZE" -gt 524288 ]; then
        mv -f "$LOG_FILE" "${LOG_FILE}.old"
    fi
fi

# Detect active Zygisk provider
ZYGISK_PROVIDER="None detected"
if [ -d "/data/adb/modules/zygisksu" ] && [ ! -f "/data/adb/modules/zygisksu/disable" ]; then
    ZYGISK_PROVIDER="Zygisk Next"
elif [ -d "/data/adb/modules/rezygisk" ] && [ ! -f "/data/adb/modules/rezygisk/disable" ]; then
    ZYGISK_PROVIDER="ReZygisk"
elif [ -d "/data/adb/modules/neozygisk" ] && [ ! -f "/data/adb/modules/neozygisk/disable" ]; then
    ZYGISK_PROVIDER="NeoZygisk"
elif magisk --sqlite "SELECT value FROM settings WHERE key='zygisk'" 2>/dev/null | grep -q "value=1"; then
    ZYGISK_PROVIDER="Magisk Built-in Zygisk"
fi

SDK=$(getprop ro.build.version.sdk)
echo "[$(date '+%F %T')] [BOOT] PersonaZ service ready | host_sdk=${SDK} | zygisk=${ZYGISK_PROVIDER}" >> "$LOG_FILE"
