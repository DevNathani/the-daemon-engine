#!/bin/bash

# =========================================================
# THE DAEMON - KILL PLAYER
#
# Terminates ALL processes belonging to a player.
#
# Strategy:
#   1. Validate player and UID.
#   2. Send SIGTERM to all player processes.
#   3. Wait 3 seconds.
#   4. Repeatedly send SIGKILL to remaining processes.
#   5. Verify termination.
#   6. Record audit logs.
# =========================================================

set -u

# ---------------------------------------------------------
# CONFIGURATION
# ---------------------------------------------------------

TERM_GRACE=3
KILL_RETRIES=5
KILL_INTERVAL=1

LOG_FILE="/var/game/logs/killplayer.log"

EXCLUDED_USERS=("root" "admin" "netadmin")

# ---------------------------------------------------------
# LOGGING
# ---------------------------------------------------------

log() {
    local message="$1"

    printf '[%s] %s\n' \
        "$(date '+%Y-%m-%d %H:%M:%S')" \
        "$message" >> "$LOG_FILE"
}

# ---------------------------------------------------------
# ARGUMENT VALIDATION
# ---------------------------------------------------------

if [[ $# -ne 1 || -z "${1:-}" ]]; then
    echo "Usage: $0 <username>"
    exit 1
fi

PLAYER="$1"

# ---------------------------------------------------------
# ROOT PRIVILEGE CHECK
# ---------------------------------------------------------

if [[ "$EUID" -ne 0 ]]; then
    echo "[ERROR] This script must run as root."
    exit 1
fi

# ---------------------------------------------------------
# USERNAME VALIDATION
# ---------------------------------------------------------

if [[ ! "$PLAYER" =~ ^[a-zA-Z_][a-zA-Z0-9_-]{0,31}$ ]]; then
    echo "[ERROR] Invalid username."
    exit 1
fi

# ---------------------------------------------------------
# PROTECTED ACCOUNTS
# ---------------------------------------------------------

for excluded in "${EXCLUDED_USERS[@]}"; do

    if [[ "$PLAYER" == "$excluded" ]]; then
        echo "[ERROR] Refusing to terminate protected account: $PLAYER"
        exit 1
    fi

done

# ---------------------------------------------------------
# VERIFY PLAYER EXISTS
# ---------------------------------------------------------

if ! id "$PLAYER" >/dev/null 2>&1; then
    echo "[ERROR] User does not exist: $PLAYER"
    exit 1
fi

UID_VALUE=$(id -u "$PLAYER") || {
    echo "[ERROR] Cannot determine player UID."
    exit 1
}

# Never target system accounts.

if (( UID_VALUE < 1000 )); then
    echo "[ERROR] Refusing to terminate system account."
    exit 1
fi

# ---------------------------------------------------------
# VERIFY LOGGING
# ---------------------------------------------------------

if [[ ! -d /var/game/logs || -L /var/game/logs ]]; then
    echo "[ERROR] Invalid log directory."
    exit 1
fi

if [[ ! -f "$LOG_FILE" && ! -e "$LOG_FILE" ]]; then
    if ! touch "$LOG_FILE"; then
        echo "[ERROR] Cannot create audit log."
        exit 1
    fi
fi

if [[ -L "$LOG_FILE" || ! -f "$LOG_FILE" ]]; then
    echo "[ERROR] Invalid audit log file."
    exit 1
fi

if ! chmod 600 "$LOG_FILE"; then
    echo "[ERROR] Cannot secure audit log."
    exit 1
fi

if ! log "[START] USER=$PLAYER UID=$UID_VALUE"; then
    echo "[ERROR] Cannot write audit log."
    exit 1
fi

# ---------------------------------------------------------
# INITIAL PROCESS CHECK
# ---------------------------------------------------------

echo "[INFO] Checking processes for $PLAYER..."

if ! pgrep -u "$UID_VALUE" >/dev/null 2>&1; then

    echo "[INFO] No running processes found for $PLAYER"

    log "[INFO] No processes found: USER=$PLAYER"

    exit 0
fi

# ---------------------------------------------------------
# STAGE 1: GRACEFUL TERMINATION
# ---------------------------------------------------------

echo "[INFO] Sending SIGTERM to $PLAYER..."

if pkill -TERM -u "$UID_VALUE" 2>/dev/null; then

    echo "[INFO] SIGTERM sent successfully."

    log "[TERM] SIGTERM sent: USER=$PLAYER UID=$UID_VALUE"

else
    echo "[WARN] SIGTERM could not be sent to all processes."

    log "[WARN] SIGTERM returned non-zero: USER=$PLAYER"
fi

# Allow processes to terminate gracefully.

sleep "$TERM_GRACE"

# ---------------------------------------------------------
# STAGE 2: FORCE TERMINATION
# ---------------------------------------------------------

attempt=1

while (( attempt <= KILL_RETRIES )); do

    if ! pgrep -u "$UID_VALUE" >/dev/null 2>&1; then
        break
    fi

    echo "[WARN] Remaining processes detected. SIGKILL attempt $attempt..."

    if pkill -KILL -u "$UID_VALUE" 2>/dev/null; then

        log "[KILL] SIGKILL attempt=$attempt USER=$PLAYER UID=$UID_VALUE"

    else

        log "[WARN] SIGKILL returned non-zero: USER=$PLAYER ATTEMPT=$attempt"

    fi

    sleep "$KILL_INTERVAL"

    ((attempt++))

done

# ---------------------------------------------------------
# STAGE 3: FINAL VERIFICATION
# ---------------------------------------------------------

if pgrep -u "$UID_VALUE" >/dev/null 2>&1; then

    echo "[ERROR] Some processes could not be terminated."

    log "[FAIL] Processes remain: USER=$PLAYER UID=$UID_VALUE"

    echo "[INFO] Remaining processes:"

    pgrep -a -u "$UID_VALUE" || true

    exit 1
fi

# ---------------------------------------------------------
# SUCCESS
# ---------------------------------------------------------

echo "[SUCCESS] All processes terminated for $PLAYER."

log "[SUCCESS] All processes terminated: USER=$PLAYER UID=$UID_VALUE"

exit 0
