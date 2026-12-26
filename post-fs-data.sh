#!/system/bin/sh
MODDIR="${0%/*}"
PERSIST_DIR="/data/adb/personaz"
LOG_DIR="${PERSIST_DIR}/logs"

mkdir -p "$PERSIST_DIR" "$LOG_DIR"

# Safe-mode guardrail: if disable flag exists in either directory, mirror disable
if [ -f "${PERSIST_DIR}/disable" ] || [ -f "${MODDIR}/disable" ]; then
    echo "[$(date '+%F %T')] [SAFE-MODE] Disable flag detected; all hooks bypassed." >> "${LOG_DIR}/personaz.log"
    exit 0
fi

# Ensure config survives fresh reinstall
if [ ! -f "${PERSIST_DIR}/config.json" ] && [ -f "${MODDIR}/config/default_config.json" ]; then
    cp "${MODDIR}/config/default_config.json" "${PERSIST_DIR}/config.json"
fi

# Never invoke resetprop globally here. All spoofing happens per-process in Zygisk.
exit 0
