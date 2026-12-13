
#!/bin/bash

# =========================================================
# THE DAEMON - CPU WATCHDOG
# Process-based CPU monitoring (No cgroups)
# =========================================================

THRESHOLD=15
INTERVAL=2
TERM_GRACE=3

GAME_GROUP="game"

LOG_FILE="/var/game/logs/cpu_guard.log"
# Administrative accounts that must never be targeted.
EXCLUDED_USERS=("root" "admin" "netadmin")

declare -A GROUP_CACHE
declare -A TERM_SENT

# ---------------------------------------------------------
# Logging
# ---------------------------------------------------------

log() {
    local message="$1"
    local timestamp

    timestamp=$(date '+%Y-%m-%d %H:%M:%S')

    if ! printf '[%s] %s\n' "$timestamp" "$message" >> "$LOG_FILE"; then
        printf '[ERROR] Failed to write to %s\n' "$LOG_FILE" >&2
        return 1
    fi

    printf '[%s] %s\n' "$timestamp" "$message"
}
# ---------------------------------------------------------
# Check whether user belongs to game group
# ---------------------------------------------------------

is_game_player() {
    local user="$1"

    [[ "$user" == "root" ]] && return 1

    for excluded in "${EXCLUDED_USERS[@]}"; do
        [[ "$user" == "$excluded" ]] && return 1
    done

    if [[ -z "${GROUP_CACHE[$user]+present}" ]]; then

        local groups

        groups=$(id -nG "$user" 2>/dev/null) || return 1

        if [[ " $groups " == *" $GAME_GROUP "* ]]; then
            GROUP_CACHE[$user]=1
        else
            GROUP_CACHE[$user]=0
        fi
    fi

    [[ "${GROUP_CACHE[$user]}" == "1" ]]
}

# ---------------------------------------------------------
# Verify process identity before escalation
# ---------------------------------------------------------

same_process() {
    local pid="$1"
    local expected_user="$2"

    local current

    current=$(ps -p "$pid" -o user= 2>/dev/null)

    [[ "$current" == "$expected_user" ]] || return 1

    is_game_player "$current"
}

# ---------------------------------------------------------
# Process termination
# ---------------------------------------------------------

terminate_process() {

    local user="$1"
    local pid="$2"
    local command="$3"
    local cpu="$4"

    local now
    now=$(date +%s)

    # First attempt: graceful termination.

    if [[ -z "${TERM_SENT[$pid]+present}" ]]; then

        if kill -TERM "$pid" 2>/dev/null; then

            TERM_SENT[$pid]=$now

            log "[TERM] USER=$user PID=$pid CMD=$command CPU=${cpu}%"

        fi

        return
    fi

    # Escalate only after grace period.

    local elapsed=$((now - TERM_SENT[$pid]))

    if (( elapsed >= TERM_GRACE )); then

        if kill -0 "$pid" 2>/dev/null &&
           same_process "$pid" "$user"; then

            if kill -KILL "$pid" 2>/dev/null; then
                log "[KILL] USER=$user PID=$pid CMD=$command CPU=${cpu}%"
            fi
        fi

        unset 'TERM_SENT[$pid]'
    fi
}

# ---------------------------------------------------------
# Main watchdog
# ---------------------------------------------------------

if [[ "$EUID" -ne 0 ]]; then
    echo "[ERROR] CPU watchdog must run as root."
    exit 1
fi

mkdir -p "$(dirname "$LOG_FILE")" || exit 1

touch "$LOG_FILE" || {
    echo "[ERROR] Cannot create log file: $LOG_FILE" >&2
    exit 1
}

if [[ ! -w "$LOG_FILE" ]]; then
    echo "[ERROR] Log file is not writable: $LOG_FILE" >&2
    exit 1
fi

log "[INFO] CPU Watchdog started (threshold=${THRESHOLD}%)" || exit 1

while true; do

    # Clear cache periodically to account for group changes.
    GROUP_CACHE=()

    # Collect processes exceeding threshold.
    while read -r user pid command cpu; do

        [[ -z "$pid" ]] && continue

        # Only monitor game players.
        if ! is_game_player "$user"; then
            unset 'TERM_SENT[$pid]'
            continue
        fi

        # Ignore invalid CPU values.
        [[ "$cpu" =~ ^[0-9]+([.][0-9]+)?$ ]] || continue

        # Check CPU threshold.
        if awk -v cpu="$cpu" -v limit="$THRESHOLD" \
            'BEGIN { exit !(cpu > limit) }'; then

            terminate_process "$user" "$pid" "$command" "$cpu"

        else
            unset 'TERM_SENT[$pid]'
        fi

    done < <(
        ps -eo user=,pid=,comm=,%cpu= |
        awk -v t="$THRESHOLD" '$4 > t {print $1, $2, $3, $4}'
    )

    # Remove entries for processes that no longer exist.
    for pid in "${!TERM_SENT[@]}"; do
        if ! kill -0 "$pid" 2>/dev/null; then
            unset 'TERM_SENT[$pid]'
        fi
    done

    sleep "$INTERVAL"

done
