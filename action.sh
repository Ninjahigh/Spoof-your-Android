#!/system/bin/sh
# Triggered by the "Action" button in Magisk / KernelSU / APatch module manager.
MODDIR="${0%/*}"
PERSIST_DIR="/data/adb/personaz"
LOG_FILE="${PERSIST_DIR}/logs/personaz.log"

echo "=== PersonaZ Status ==="
if [ -f "${PERSIST_DIR}/disable" ] || [ -f "${MODDIR}/disable" ]; then
    echo "State: DISABLED (safe-mode flag present)"
else
    echo "State: ACTIVE"
fi

echo "Host SDK: $(getprop ro.build.version.sdk) (Android $(getprop ro.build.version.release))"
echo "Config: ${PERSIST_DIR}/config.json"

if [ -f "${PERSIST_DIR}/config.json" ]; then
    ENABLED_COUNT=$(grep -c '"enabled": true' "${PERSIST_DIR}/config.json" 2>/dev/null || echo 0)
    echo "Enabled app entries: ${ENABLED_COUNT}"
else
    echo "Enabled app entries: 0 (config missing)"
fi

echo ""
echo "Last 10 log lines:"
if [ -f "$LOG_FILE" ]; then
    tail -n 10 "$LOG_FILE"
else
    echo "(no logs yet)"
fi
