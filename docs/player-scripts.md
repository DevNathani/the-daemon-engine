# Player Scripts Reference

This document details every player-facing C program and compiled binary under `private/scripts/player/` and `game/bin/player/` (installed at `/opt/game/bin/player/` inside the container).

---

## Summary Table

| Command / Binary | Source File | Container Path & Symlink | Mode | Purpose |
|---|---|---|---|---|
| `unlock` | `private/scripts/player/unlock.c` | `/opt/game/bin/player/unlock` -> `/usr/local/bin/unlock` | `111` | Prompts for key, delegates verification to `check_and_advance`, and triggers `load_level` |
| `check_and_advance` | `private/scripts/player/check_and_advance.c` | `/opt/game/bin/player/check_and_advance` | `4711` (SUID) | Validates SHA-256 key hash, updates `progress` & `submissions` transactionally |
| `load_level` | `private/scripts/player/load_level.c` | `/opt/game/bin/player/load_level` | `4711` (SUID) | Syncs current level template via `rsync`, fixes ownership/perms, shows `SCENE` |
| `reload` | `private/scripts/player/reload_level.c` | `/opt/game/bin/player/reload` -> `/usr/local/bin/reload` | `111` | Cleans up Level 13 if active, calls `load_level`, restarts Level 13 if active |
| `giveup` | `private/scripts/player/giveup.c` | `/opt/game/bin/player/giveup` -> `/usr/local/bin/giveup` | `4711` (SUID) | Sets `gaveup=1` (`0` points for level), logs submission, prints `final_hint` |
| `game_complete` | `private/scripts/player/game_complete.c` | `/opt/game/bin/player/game_complete` | `111` | Plays completion cutscene and prints final Odyssey report & score |
| `instructions` | `private/scripts/player/instructions.c` | `/opt/game/bin/player/instructions` -> `/usr/local/bin/instructions` | `755` | Prints game objective, rules, commands, and help tips |
| `harbour_keeper` | `private/scripts/player/harbour_keeper.c` | `/opt/game/bin/player/harbour_keeper` -> `/usr/bin/harbour_keeper` | `711` | Level 13 (`Ithaca`) ledger initializer/respawner (`tide_ledger.txt`) |
| `odyssey_cutscene` / `odyssey_tty_cutscene` | `private/scripts/player/odyssey_cutscene.c`, `odyssey_tty_cutscene.c` | `/opt/game/bin/player/odyssey_*cutscene` | `111` | Indexed-color ASCII frame-packed cutscene players |
| `ithaca_watch` | *(Prebuilt binary in `game/bin/player/`)* | `/opt/game/bin/player/ithaca_watch` -> `/usr/local/bin/ithaca_watch` | `711` | Level 13 (`Ithaca`) background watcher daemon launched by `/etc/game/level13_session.sh` |

---

## 1. `unlock.c` (`unlock`)

- **Source:** `private/scripts/player/unlock.c`
- **Wrapper:** In `/etc/game/.bashrc`, the shell function `unlock()` invokes `/usr/local/bin/unlock`, `cd`s back to `$HOME`, refreshes the cached level label (`__refresh_level`), and updates `PS1`.
- **How it works:**
  1. Ignores `SIGPIPE` so an early child exit does not kill the wrapper.
  2. Resolves the caller's username from the real UID (`getuid()` -> `getpwuid()`).
  3. Prompts `"Enter Key: "`, reads up to 255 characters (`MAXP = 256`), rejects oversized lines or empty input, and trims leading/trailing whitespace.
  4. Creates a pipe, forks, redirects pipe read-end to `stdin`, and `execl`s `/opt/game/bin/player/check_and_advance <user>`.
  5. Writes `<key>\n` via `write_all()`, closes the pipe, and waits for `check_and_advance`.
  6. Interprets exit codes:
     - `2`: Prints `"Wrong key"` and exits `1`.
     - `1`: Prints internal submission error and exits `1`.
     - `3`: Prints `"Congratulations! You have already completed the game."` and exits `0`.
     - `0`: Forks and `execl`s `/opt/game/bin/player/load_level <user> 1` (`just_solved = 1`).

---

## 2. `check_and_advance.c` (`check_and_advance`)

- **Source:** `private/scripts/player/check_and_advance.c` (SUID `4711`, linked with `-lsqlite3 -lcrypto`)
- **Arguments:** `check_and_advance <username>` (key is read from `stdin`)
- **How it works:**
  1. Verifies `argv[1]` strictly matches `getpwuid(getuid())->pw_name` (prevents spoofing another player).
  2. Reads and validates the submitted key from `stdin` (non-empty, `< 256` bytes) and computes its lowercase hex `SHA-256` digest (`OpenSSL` `SHA256()`).
  3. Opens SQLite via `db_open()` and starts `BEGIN IMMEDIATE;` to serialize concurrent unlock attempts.
  4. Queries `progress` (`level`, `score`, `gaveup`, `completed`). If `completed == 1`, rolls back and returns `3`.
  5. Fetches `levels.hash` for the current level, verifies 64-char hex length, and performs constant-time comparison with `CRYPTO_memcmp()`. On mismatch, rolls back and returns `2`.
  6. On match:
     - If `gaveup == 0`, fetches `levels.score` via `db_get_level_score()` and adds it to `score`.
     - Computes `new_level = level + 1` and checks `db_get_max_level()` to set `completed_flag = (new_level > max_level) ? 1 : 0`.
     - Calls `db_update_progress()` (also resets `gaveup = 0` and updates `last_updated`).
     - Appends an audit row via `db_insert_submission(db, user, level, gaveup, 1)`.
     - Commits and exits `0`.
- **Exit Codes:** `0` = advanced, `1` = error, `2` = wrong key, `3` = game already completed.

---

## 3. `load_level.c` (`load_level`)

- **Source:** `private/scripts/player/load_level.c` (SUID `4711`, linked with `-lsqlite3`)
- **Arguments:** `load_level <username> [just_solved]` (`just_solved` is `0` or `1`, default `0`)
- **How it works:**
  1. Validates `argv[1]` matches `getpwuid(getuid())->pw_name` and validates `just_solved`.
  2. Clears the terminal (`CLR_SCREEN`) and queries `progress` (`level`, `completed`).
  3. If `completed == 1` (or `level > max_level`), closes DB and `execl`s `/opt/game/bin/player/game_complete <user>`.
  4. If `just_solved == 1`, prints the previous level's completion narrative from `level_content.messages` (`show_previous_level_message()`).
  5. Validates `/opt/game/levels/level<N>/` with `lstat()` + `S_ISDIR()`.
  6. Syncs the level template into `/home/<user>` using `/usr/bin/rsync -rlptD --delete --no-links --exclude=hash`.
  7. Runs `/usr/bin/chown -R -- <user>:<user> /home/<user>` and `chmod 0700 /home/<user>`.
  8. Prints `/home/<user>/SCENE` if present.

---

## 4. `reload_level.c` (`reload`)

- **Source:** `private/scripts/player/reload_level.c`
- **Wrapper:** In `/etc/game/.bashrc`, `reload()` calls `/usr/local/bin/reload`, `cd`s to `$HOME`, runs `__refresh_level 0`, and updates `PS1`.
- **How it works:**
  1. Resolves the real user (`getuid()` / `getpwuid()`) and home directory.
  2. Forks and reads `/opt/game/bin/utils/get_level` over a pipe to get the player's current level.
  3. If `level == 13` and `/etc/game/level13_session.sh` is readable/executable, runs `bash /etc/game/level13_session.sh --cleanup` before syncing.
  4. Executes `/opt/game/bin/player/load_level <user>`.
  5. If `level == 13`, changes directory to `$HOME` (recovering if `rsync --delete` removed the current working directory) and restarts the Level 13 session via `bash /etc/game/level13_session.sh <home_dir>`.

---

## 5. `giveup.c` (`giveup`)

- **Source:** `private/scripts/player/giveup.c` (SUID `4711`, linked with `-lsqlite3`)
- **How it works:**
  1. Identifies the caller via `getuid()` / `getpwuid()`.
  2. Prompts `"Are you sure you want to run this? (y/n): "` (`n`/`N` aborts cleanly with exit `0`; invalid input exits `1`).
  3. Opens SQLite and starts `BEGIN IMMEDIATE;`.
  4. Fetches current `level` (`db_get_level`) and `progress.completed`. If already completed (`completed == 1`), rolls back and exits `0`.
  5. Retrieves `levels.name` and `level_content.final_hint`, sets `progress.gaveup = 1` (`db_set_giveup`), and inserts a submission row (`db_insert_submission(db, user, level, 1, 0)`).
  6. Commits before printing the Island name, interpreted `final_hint`, and `"You will receive 0 points for this level"`.

---

## 6. `game_complete.c` (`game_complete`)

- **Source:** `private/scripts/player/game_complete.c` (linked with `-lsqlite3`, executed by `load_level` under SUID-root context)
- **Arguments:** `game_complete <username>`
- **How it works:**
  1. Verifies `argv[1]` matches `getpwuid(getuid())->pw_name`.
  2. Queries `progress` (`score`, `completed`) and aborts if `completed != 1`.
  3. If `stdout` is a TTY and `/opt/game/bin/player/odyssey_tty_cutscene` is executable, forks, **drops privileges** (`setgid(getgid())` and `setuid(getuid())`), and runs the cutscene binary while masking `SIGINT` in the parent.
  4. Restores the terminal and uses `nanosleep()`-based typewriter output (`typewriter()`, `delay_ms()`) to display the Odyssey homecoming message and **Final Report** (Player, Event `The Daemon`, Voyage `Troy -> Ithaca`, Date, Time, `HOMECOMING ACHIEVED`, and Final Score).

---

## 7. `instructions.c` (`instructions`)

- **Source:** `private/scripts/player/instructions.c`
- **How it works:** Clears the terminal and prints paced sections covering the objective (`unlock`), Daemon rules (keys are always hidden within `~/<user>`, play fair, do not interfere with others/system), available commands (`unlock`, `giveup`, `reload`), scoring info, and help usage (`--help`, `man <command>`). *(Note: the printed text still lists the legacy `(level + 1) * 5` scoring line, while runtime scoring is driven by `levels.score` in `check_and_advance.c`.)*

---

## 8. `harbour_keeper.c` (`harbour_keeper`)

- **Source:** `private/scripts/player/harbour_keeper.c`
- **Arguments:** `[--init] [level13_dir]`
- **How it works:** Part of the Level 13 (`Ithaca`) challenge.
  1. Resolves the Level 13 directory from CLI arg, `$XDG_STATE_HOME/ithaca_watch_dir` (or `~/.local/state/ithaca_watch_dir`), `$HOME`, or `$HOME/level-13-ithaca`.
  2. Checks if `<level_dir>/royal_harbour/watch_post/tide_ledger.txt` exists via `lstat()`. If it already exists (or any non-`ENOENT` error occurs), exits `0` quietly.
  3. If missing, atomically creates `tide_ledger.txt` with `O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW` and mode `0644`, writing either `INIT_LEDGER_TEXT` (when invoked with `--init`) or `RESPAWN_LEDGER_TEXT` (when triggered periodically by the player's `* * * * * harbour_keeper` cron job).

---

## 9. `odyssey_cutscene.c` & `odyssey_tty_cutscene.c`

- **Source:** `private/scripts/player/odyssey_cutscene.c`, `private/scripts/player/odyssey_tty_cutscene.c`
- **How they work:** Store indexed 256-color RGB palettes (`PAL`) and XOR/RLE frame-compressed (`PACKED_DATA`) ASCII animation frames (`192x54` at `24 fps`). Both `unpack_frames()` into `PIX_POOL` / `FRAMES` and delegate playback to `ascii_player_run_indexed()` (from `../engine/ascii_player.h` at build time). `game_complete.c` invokes `/opt/game/bin/player/odyssey_tty_cutscene`.

---

## 10. `ithaca_watch` (Compiled Binary)

- **Binary Location:** `game/bin/player/ithaca_watch` (installed to `/opt/game/bin/player/ithaca_watch` and symlinked at `/usr/local/bin/ithaca_watch`; source is not stored in `private/scripts/player/`).
- **Runtime Role:** Launched detached (`setsid`) by `/etc/game/level13_session.sh` when a player is on Level 13 (`Ithaca`), managing state files under `$XDG_STATE_HOME` / `~/.local/state/` and `/tmp/ithaca_*_<uid>_*`. Stopped and cleaned up automatically on `reload`, level transitions, or admin reset/jump/delete via `l13_cleanup.h`.

