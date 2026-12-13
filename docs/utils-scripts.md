# Utils Scripts & Database Library Reference

This document details the utility binaries under `private/scripts/utils/` (installed at `/opt/game/bin/utils/` inside the container) and the shared C database layer (`game/lib/db.h`, `game/lib/db.c`) they rely on.

---

## Summary Table

| Binary | Source | Container Path | Mode | Purpose |
|---|---|---|---|---|
| `get_level` | `private/scripts/utils/get_level.c` | `/opt/game/bin/utils/get_level` | `4711` (SUID) | Prints the calling player's current integer level to `stdout` |
| `get_level_name` | `private/scripts/utils/get_level_name.c` | `/opt/game/bin/utils/get_level_name` | `4711` (SUID) | Prints the Odyssey name of the calling player's current level to `stdout` |

---

## 1. `get_level.c` (`get_level`)

- **Source:** `private/scripts/utils/get_level.c` (SUID `4711`, linked with `game/lib/db.c -lsqlite3`)
- **Callers:**
  - `/etc/game/.bashrc` (`__refresh_level`) to populate the cached `LEVEL_LABEL` used in the player's `PS1` prompt.
  - `reload_level.c` (`reload`) via `pipe()` + `fork()` to detect whether the player is on Level 13 (`Ithaca`) before/after reloading.
- **How it works:**
  1. Identifies the real calling user safely via `getuid()` -> `getpwuid(uid)->pw_name`.
  2. Opens `/var/game/db/game.db` (or the dev DB when compiled with `-DDEV`) via `db_open()`.
  3. Calls `db_get_level(db, user)` and closes the database.
  4. If `level < 0` (missing player or query failure), prints an error to `stderr` and exits `1`.
  5. Prints `<level>\n` to `stdout` and exits `0`.

---

## 2. `get_level_name.c` (`get_level_name`)

- **Source:** `private/scripts/utils/get_level_name.c` (SUID `4711`, linked with `game/lib/db.c -lsqlite3`)
- **Callers:**
  - `/etc/game/.bashrc` (`__refresh_level`) to format `LEVEL_LABEL="I<lvl> : <Name>"`.
- **How it works:**
  1. Resolves the username using `getlogin()`, falling back to `getenv("USER")` if `getlogin()` returns `NULL`. *(Note: Unlike `get_level.c`, it does not use `getuid()`/`getpwuid()`, and ignores any CLI arguments—it always queries the current user's level in `progress` and looks up that level's name in `levels`.)*
  2. Opens SQLite via `db_open()`.
  3. Calls `db_get_level(db, user)` followed by `db_get_level_name(db, level)`.
  4. Prints `<name>\n` to `stdout` and exits `0` (or logs an error to `stderr` and exits `1` if missing).

---

## 3. Shared Database Abstraction (`game/lib/db.h` & `game/lib/db.c`)

All database-backed `player`, `admin`, and `utils` C binaries link against `game/lib/db.c`:

- **Database Path Selection:**
  - `#ifdef DEV`: `/home/k1ra/game-server/var/game/db/game.db`
  - Production (default): `/var/game/db/game.db`
- **Connection Pragmas (`db_open()`):**
  - `sqlite3_busy_timeout(db, 5000)` (waits up to 5 seconds on lock contention)
  - `PRAGMA journal_mode=WAL;`
  - `PRAGMA synchronous=NORMAL;`
  - `PRAGMA foreign_keys=ON;`
- **Provided API Functions:**
  - Lifecycle & queries: `db_open()`, `db_close()`, `db_prepare()`, `db_step()`
  - Lookups: `db_get_level()`, `db_get_level_name()`, `db_get_level_hash()`, `db_get_level_score()`, `db_get_level_message()`, `db_get_final_hint()`, `db_get_max_level()`
  - Mutations: `db_update_progress()`, `db_set_giveup()`, `db_insert_submission()`
- **Thread-Safety Note:** Helper lookups returning `const char *` (such as `db_get_level_name()` and `db_get_level_hash()`) use static buffers internally, matching the single-threaded CLI process model.

