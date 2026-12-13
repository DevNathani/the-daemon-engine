# Admin Scripts Reference

This document details all administrative C/C++ utilities, headers, and Bash scripts under `private/scripts/admin/` and `game/bin/admin/` (installed at `/opt/game/bin/admin/` inside the container).

All admin tools reside in `/opt/game/bin/admin` (`admin:admin`, `700`) and are typically invoked by `admin` using `sudo` via aliases defined in `/home/admin/.bashrc` (`private/templates/admin_bashrc`).

---

## Summary Table

| Tool / File | Source | Alias (`admin_bashrc`) | Privilege Required | Purpose |
|---|---|---|---|---|
| `addplayer` | `private/scripts/admin/addplayer.c` | `addp` | `root` (`geteuid() == 0`) | Reconciles Linux accounts, passwords, `game` group, `/home/<user>`, and `progress` rows from `players` table |
| `deleteplayer` | `private/scripts/admin/deleteplayer.c` | `delp` | `root` (`geteuid() == 0`) | Cleans Level 13 state and runs `userdel -r <user>` while preserving SQLite records |
| `resetplayer` | `private/scripts/admin/resetplayer.c` | `resp` | `root` (`geteuid() == 0`) | Clears `submissions` and resets `progress` to level `0`, score `0` (does not reload workspace) |
| `jumpplayer` | `private/scripts/admin/jumpplayer.c` | `jump` | `root` (`geteuid() == 0`) | Moves a player to a target level in `progress` (preserves score & submissions) |
| `leaderboard` | `private/scripts/admin/leaderboard.c` | `leaderboard` | DB read (`root` via `sudo`) | Live top-10 leaderboard refreshing every 2 seconds |
| `levelmonitor` | `private/scripts/admin/levelmonitor.c` | `lvlmon` | DB read (`root` via `sudo`) | Live ranking of all players by level and score (`DONE` / `PLAYING`) every 2 seconds |
| `playermonitor` | `private/scripts/admin/playermonitor.c` | `player-logs` | DB read (`root` via `sudo`) | Live matrix of per-player level completion times/elapsed minutes (red = gave up) every 2 seconds |
| `sshmonitor` | `private/scripts/admin/sshmonitor.cpp` | `sshmon-monitor`, `sshmon-enforce` | `root` for `--mode enforce` | Detects and optionally terminates duplicate SSH sessions for `game` players |
| `cpu_guard` | `private/scripts/admin/cpu_guard.c` | `guardCPU` | `root` | Linux `/proc` + `pidfd` CPU watchdog (`> 15%` CPU -> `SIGTERM`, then `SIGKILL` after `3s`) |
| `cpu_guard.sh` | `game/bin/admin/cpu_guard.sh` | — | `root` | Legacy Bash CPU watchdog using `ps` (superseded by `cpu_guard.c`) |
| `killplayer.sh` | `private/scripts/admin/killplayer.sh` | `killp` | `root` (`EUID == 0`) | Terminates all processes owned by a player (`SIGTERM`, then `SIGKILL` retries) with audit logging |
| `l13_cleanup.h` | `private/scripts/admin/l13_cleanup.h` | *(header)* | `root` | Shared Level 13 (`ithaca_watch`, cron, `/tmp`, `~/.local/state`) cleanup helper |

---

## 1. `addplayer.c` (`addplayer` / `addp`)

- **Source:** `private/scripts/admin/addplayer.c` (linked with `db.c -lsqlite3`)
- **Usage:** `sudo /opt/game/bin/admin/addplayer` (no CLI arguments; reads all rows from SQLite `players` table)
- **How it works:**
  1. Verifies `geteuid() == 0`, ignores `SIGPIPE`, and confirms the `game` Linux group exists.
  2. Iterates through `SELECT username, password FROM players`.
  3. Validates username format (`[a-zA-Z_][a-zA-Z0-9_-]{0,31}`) and password (`!contains('\n', '\r', ':')`).
  4. Runs `useradd -m <user>` (without shell interpolation via `fork`/`execvp`) if missing; refuses to modify any account with `UID < 1000`.
  5. Syncs the Linux password by piping `user:pass\n` into `chpasswd`.
  6. Adds the user to the `game` group via `usermod -aG game <user>`.
  7. Reconciles `/home/<user>` (`reconcile_home()`): ensures directory is real (`lstat`/`S_ISDIR`), owned by `uid:gid`, and mode `0700`.
  8. Ensures a row exists in `progress` via `INSERT OR IGNORE INTO progress (..., 0, 0, 0, 0, now)` and prints a sync summary.

---

## 2. `deleteplayer.c` (`deleteplayer` / `delp`)

- **Source:** `private/scripts/admin/deleteplayer.c` (includes `l13_cleanup.h`)
- **Usage:** `sudo /opt/game/bin/admin/deleteplayer <username>`
- **How it works:**
  1. Requires `geteuid() == 0` and validates `<username>`.
  2. Looks up `getpwnam(user)`; refuses to delete any account with `UID < 1000` (`GAME_UID_MIN`).
  3. Verifies `pw->pw_dir` equals `/home/<username>`.
  4. Calls `cleanup_player_level13(user)` to stop `ithaca_watch`, strip Level 13 cron entries, and remove `/tmp` & state files.
  5. Executes `userdel -r <username>` to remove the Linux account and home directory, while **intentionally preserving** SQLite records in `players`, `progress`, and `submissions`.

---

## 3. `resetplayer.c` (`resetplayer` / `resp`)

- **Source:** `private/scripts/admin/resetplayer.c` (linked with `db.c -lsqlite3`, includes `l13_cleanup.h`)
- **Usage:** `sudo /opt/game/bin/admin/resetplayer <username>`
- **How it works:**
  1. Requires `geteuid() == 0`, validates `<username>` (`[a-zA-Z0-9_]{1,32}`), and blocks protected accounts (`root`, `admin`, `netadmin`).
  2. Verifies the Linux user exists via `getpwnam()`.
  3. Opens SQLite (`sqlite3_busy_timeout(db, 3000)`) and inside `BEGIN IMMEDIATE` -> `COMMIT`:
     - `DELETE FROM submissions WHERE username = ?`
     - `UPDATE progress SET level = 0, score = 0, completed = 0, gaveup = 0, last_updated = strftime('%s','now') WHERE username = ?` (requires `sqlite3_changes(db) == 1`).
  4. Calls `cleanup_player_level13(username)`.
  5. **Intentionally does not reload `/home/<username>`**; instructs the admin to tell the player to reconnect and run `load_level`.

---

## 4. `jumpplayer.c` (`jumpplayer` / `jump`)

- **Source:** `private/scripts/admin/jumpplayer.c` (linked with `db.c -lsqlite3`, includes `l13_cleanup.h`)
- **Usage:** `sudo /opt/game/bin/admin/jumpplayer <username> <target_level>`
- **How it works:**
  1. Requires `geteuid() == 0`, validates `<username>`, parses non-negative integer `<target_level>`, confirms Linux user exists (`getpwnam`), and verifies `target_level` exists in `levels`.
  2. Inside `BEGIN IMMEDIATE` -> `COMMIT`, updates `progress` (`level = ?, gaveup = 0, completed = 0, last_updated = now`), preserving `score` and `submissions` history.
  3. Calls `cleanup_player_level13(username)` and reminds the admin that the workspace was not reloaded (the player must reconnect/run `load_level`).

---

## 5. `leaderboard.c` (`leaderboard`)

- **Source:** `private/scripts/admin/leaderboard.c` (linked with `db.c -lsqlite3`)
- **Usage:** `sudo /opt/game/bin/admin/leaderboard`
- **How it works:** Clears the terminal and polls SQLite every 2 seconds (`REFRESH_INTERVAL = 2`, `sqlite3_busy_timeout = 3000`) until `SIGINT`/`SIGTERM`:
  - Runs `SELECT username, level, score, last_updated FROM progress ORDER BY score DESC, level DESC, last_updated ASC LIMIT 10`.
  - Formats `last_updated` via `localtime_r()` + `strftime("%Y-%m-%d %H:%M:%S")` and displays Rank, Player, Level, Score, and Time.

---

## 6. `levelmonitor.c` (`levelmonitor` / `lvlmon`)

- **Source:** `private/scripts/admin/levelmonitor.c` (linked with `db.c -lsqlite3`)
- **Usage:** `sudo /opt/game/bin/admin/levelmonitor`
- **How it works:** Refreshes every 2 seconds (`SIGINT`/`SIGTERM` safe) and queries `SELECT username, level, score, completed FROM progress ORDER BY level DESC, score DESC`, printing Rank, Player, Level, Score, and Status (`DONE` or `PLAYING`).

---

## 7. `playermonitor.c` (`playermonitor` / `player-logs`)

- **Source:** `private/scripts/admin/playermonitor.c` (linked with `db.c -lsqlite3`)
- **Usage:** `sudo /opt/game/bin/admin/playermonitor`
- **How it works:** Dynamically allocates player and level matrices (`max_level` queried dynamically from DB) and refreshes every 2 seconds:
  - Reads `submissions`, `progress`, and `players`, sorting players by score.
  - Renders a live matrix (`PLAYER | L0 | L1 | ... | SCORE`), showing completion timestamp and elapsed minutes per level (`HH:MM (Xm)`), highlighted in **red** if `gaveup == 1` for that level.

---

## 8. `sshmonitor.cpp` (`sshmonitor` — SSHMonitor V2)

- **Source:** `private/scripts/admin/sshmonitor.cpp` (`g++ -std=c++17`)
- **Usage:**
  ```bash
  sshmonitor [--mode monitor|enforce] [--interval 1-60] [--timeout-ms 100-10000] [--log-file PATH] [--once]
  ```
- **How it works:**
  1. Verifies `geteuid() == 0` if `--mode enforce` is used and resolves the `game` group GID.
  2. Scans active SSH sessions for users in the `game` group (using alternate screen in continuous interactive mode, or single pass with `--once`).
  3. In `monitor` mode (default): detects and displays duplicate concurrent SSH sessions per player.
  4. In `enforce` mode: terminates duplicate sessions with `SIGTERM`, waits up to `--timeout-ms` (default `1000 ms`) using `pidfd`/`poll` verification, and logs events to `--log-file` (e.g., `/var/game/logs/sshmonitor.log` in `sshmon-enforce`).
  *(Note: `admin_bashrc` defines `sshmon-monitor` and `sshmon-enforce` aliases; verify spacing in `sshmon-monitor` alias before relying on it.)*

---

## 9. `cpu_guard.c` (`cpu_guard` / `guardCPU`) & `cpu_guard.sh`

- **Primary Binary Source:** `private/scripts/admin/cpu_guard.c` (compiled to `game/bin/admin/cpu_guard`)
- **Usage:** `sudo /opt/game/bin/admin/cpu_guard`
- **How it works:**
  1. Enforces `CPU_THRESHOLD = 15.0%`, `MONITOR_INTERVAL = 2s`, `TERM_GRACE = 3s`, targeting only members of group `game` (explicitly excluding `root`, `admin`, `netadmin`).
  2. Prepares `/var/game/logs` (`0700`) and `/var/game/logs/cpu_guard.log` (`0600` via `O_NOFOLLOW` + `fchmod`).
  3. Samples `/proc/<pid>/stat` CPU jiffies across intervals without spawning external tools, tracking process start times to prevent PID-reuse races.
  4. For any `game` player process exceeding `15.0%` CPU: opens a `pidfd` (`SYS_pidfd_open`), sends `SIGTERM` (`SYS_pidfd_send_signal`), and if still alive after `3s`, sends `SIGKILL`, logging every `[TERM]` and `[KILL]` event to `/var/game/logs/cpu_guard.log`.
- **Legacy Shell Variant (`game/bin/admin/cpu_guard.sh`):** An earlier Bash implementation using `ps` and `kill -TERM`/`kill -KILL` with identical thresholds (`15%`, `2s`, `3s`); superseded by `cpu_guard.c`.

---

## 10. `killplayer.sh` (`killp`)

- **Source:** `private/scripts/admin/killplayer.sh`
- **Usage:** `sudo /opt/game/bin/admin/killplayer.sh <username>`
- **How it works:**
  1. Requires `EUID == 0`, validates `<username>`, blocks `root`/`admin`/`netadmin`, and refuses any account with `UID < 1000`.
  2. Verifies `/var/game/logs` is a real non-symlink directory and `/var/game/logs/killplayer.log` is a non-symlink regular file (`chmod 600`).
  3. Checks `pgrep -u <uid>`; if processes exist:
     - Sends `pkill -TERM -u <uid>` and waits `TERM_GRACE = 3s`.
     - Retries `pkill -KILL -u <uid>` up to `5` times (`1s` apart) while processes remain.
     - Verifies zero remaining processes via `pgrep` and logs all actions to `/var/game/logs/killplayer.log`.

---

## 11. `l13_cleanup.h` (Shared Cleanup Header)

- **Source:** `private/scripts/admin/l13_cleanup.h`
- **Used by:** `deleteplayer.c`, `jumpplayer.c`, `resetplayer.c`
- **How it works:** Provides `cleanup_player_level13(const char *username)` for `UID >= 1000` accounts:
  1. Terminates `ithaca_watch` (`pkill -TERM`, waits up to `500 ms`, escalates to `pkill -KILL`).
  2. Reads `crontab -u <username> -l`, strips Level 13 lines (`harbour_keeper`, `tide_ledger.txt`, `headland_beacon_check`, `dock_ship_count`, and Royal Harbour comment headers), and updates or removes (`crontab -r`) the user's crontab.
  3. Unlinks `/tmp/ithaca_seal_<uid>_*`, `/tmp/ithaca_lost_<uid>_*`, and `<home>/.local/state/ithaca_*`.

