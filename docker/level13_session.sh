#!/usr/bin/env bash
# Level 13 user-space session loader (bash).
# Start:   source /path/to/level13_session.sh [path/to/level13_dir]
# Cleanup: source /path/to/level13_session.sh --cleanup

_l13_script="${BASH_SOURCE[0]:-$0}"
_l13_bin_dir="$(cd "$(dirname "$_l13_script")" && pwd)"
_l13_user="$(id -un)"
_l13_state_file="${XDG_STATE_HOME:-$HOME/.local/state}/ithaca_watch_dir"
_l13_mode="start"
_l13_dir_arg=""

for _l13_arg in "$@"; do
    case "$_l13_arg" in
        --cleanup) _l13_mode="cleanup" ;;
        *) _l13_dir_arg="$_l13_arg" ;;
    esac
done

_l13_stop_watcher() {
    command -v pkill >/dev/null 2>&1 || return 0
    pkill -u "$_l13_user" -x ithaca_watch 2>/dev/null || true
    command -v pgrep >/dev/null 2>&1 || return 0
    _l13_tries=0
    while pgrep -r R,S,D,T -u "$_l13_user" -x ithaca_watch >/dev/null 2>&1 && [ "$_l13_tries" -lt 10 ]; do
        sleep 0.05
        _l13_tries=$((_l13_tries + 1))
    done
    if pgrep -r R,S,D,T -u "$_l13_user" -x ithaca_watch >/dev/null 2>&1; then
        pkill -KILL -u "$_l13_user" -x ithaca_watch 2>/dev/null || true
    fi
}

_l13_cleanup_vars() {
    unset _l13_script _l13_bin_dir _l13_user _l13_state_file _l13_mode _l13_dir_arg _l13_arg \
          _l13_filtered _l13_repo_dir _l13_dir _l13_ledger _l13_keeper_bin _l13_watch_bin \
          _l13_cur_cron _l13_tries
    unset -f _l13_stop_watcher _l13_cleanup_vars 2>/dev/null || true
}

if [ "$_l13_mode" = "cleanup" ]; then
    _l13_stop_watcher
    if command -v crontab >/dev/null 2>&1; then
        _l13_cur_cron="$(crontab -l 2>/dev/null || true)"
        if printf '%s\n' "$_l13_cur_cron" | grep -qE 'harbour_keeper|tide_ledger\.txt|headland_beacon_check|dock_ship_count'; then
            _l13_filtered="$(printf '%s\n' "$_l13_cur_cron" | grep -vE '^# *(===|ROYAL HARBOUR|Signed by|Station:|"Never leave|replace it|Dawn duty|Hourly duty|Night watch)|headland_beacon_check|dock_ship_count|tide_ledger\.txt|harbour_keeper' || true)"
            if [ -n "$_l13_filtered" ]; then
                printf '%s\n' "$_l13_filtered" | crontab -
            else
                crontab -r 2>/dev/null || true
            fi
        fi
    fi
    rm -f "$_l13_state_file" \
        "${XDG_STATE_HOME:-$HOME/.local/state}"/ithaca_seal_* \
        "${XDG_STATE_HOME:-$HOME/.local/state}"/ithaca_lost_* \
        "/tmp/ithaca_seal_$(id -u)_"* \
        "/tmp/ithaca_lost_$(id -u)_"*
else
    _l13_repo_dir="$(cd "$_l13_bin_dir/../.." 2>/dev/null && pwd || printf '%s' "$_l13_bin_dir")"

    if [ -n "$_l13_dir_arg" ]; then
        _l13_dir="$_l13_dir_arg"
    elif [ -d "$HOME/royal_harbour/watch_post" ]; then
        _l13_dir="$HOME"
    elif [ -d "$HOME/level-13-ithaca/royal_harbour/watch_post" ]; then
        _l13_dir="$HOME/level-13-ithaca"
    else
        _l13_dir="$_l13_repo_dir/game/level-13-ithaca"
    fi

    if [ ! -d "$_l13_dir" ]; then
        echo "level13_session: directory not found: $_l13_dir" >&2
        _l13_cleanup_vars
        if [ "${BASH_SOURCE[0]:-$0}" != "$0" ]; then return 1; else exit 1; fi
    fi
    _l13_dir="$(cd "$_l13_dir" && pwd)"
    _l13_ledger="$_l13_dir/royal_harbour/watch_post/tide_ledger.txt"

    _l13_keeper_bin=""
    for _l13_arg in "/usr/bin/harbour_keeper" "/opt/game/bin/player/harbour_keeper" "$_l13_bin_dir/harbour_keeper" "$(command -v harbour_keeper 2>/dev/null || true)"; do
        if [ -n "$_l13_arg" ] && [ -x "$_l13_arg" ]; then
            _l13_keeper_bin="$_l13_arg"
            break
        fi
    done

    _l13_watch_bin=""
    for _l13_arg in "/usr/local/bin/ithaca_watch" "/opt/game/bin/player/ithaca_watch" "$_l13_bin_dir/ithaca_watch" "$(command -v ithaca_watch 2>/dev/null || true)"; do
        if [ -n "$_l13_arg" ] && [ -x "$_l13_arg" ]; then
            _l13_watch_bin="$_l13_arg"
            break
        fi
    done

    if [ "$_l13_dir" != "$HOME/level-13-ithaca" ]; then
        mkdir -p "$(dirname "$_l13_state_file")"
        printf '%s' "$_l13_dir" > "$_l13_state_file"
    fi

    if [ ! -f "$_l13_ledger" ] && [ -n "$_l13_keeper_bin" ]; then
        "$_l13_keeper_bin" --init "$_l13_dir"
    fi

    if command -v crontab >/dev/null 2>&1; then
        _l13_cur_cron="$(crontab -l 2>/dev/null || true)"
        if ! printf '%s\n' "$_l13_cur_cron" | grep -qE "harbour_keeper|tide_ledger\.txt"; then
            {
                [ -n "$_l13_cur_cron" ] && printf '%s\n' "$_l13_cur_cron"
                printf '# =======================================================================\n'
                printf '#   ROYAL HARBOUR OF ITHACA — NIGHT WATCH ORDERS OF THE LORDS\n'
                printf '#   Signed by Antinous & Eurymachus, Great Hall Council\n'
                printf '#   Station: Watch Post  |  Berth 4 (Escape Ship)\n'
                printf '#   "Never leave the post unguarded. If the tide ledger disappears,\n'
                printf '#    replace it immediately so the harbour seal remains locked."\n'
                printf '# =======================================================================\n'
                printf '# Dawn duty — inspect the cliff signal fire:\n'
                printf '0 5 * * * true  # headland_beacon_check\n'
                printf '# Hourly duty — count the black ships along the stone dock:\n'
                printf '0 * * * * true  # dock_ship_count\n'
                printf '# Night watch — guard the watch post and restore the ledger immediately if missing:\n'
                printf '* * * * * harbour_keeper\n'
            } | crontab -
        fi
    else
        echo "level13_session: 'crontab' not found; harbour cron check skipped." >&2
    fi

    _l13_stop_watcher

    if [ -n "$_l13_watch_bin" ]; then
        ( setsid "$_l13_watch_bin" "$_l13_dir" </dev/null >/dev/null 2>&1 & )
        sleep 0.1
    else
        echo "level13_session: 'ithaca_watch' binary not found." >&2
    fi
fi

_l13_cleanup_vars
