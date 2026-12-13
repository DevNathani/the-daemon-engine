# Database Design

**The Daemon (`TheDaemon`)** uses **SQLite 3** as the authoritative store for player credentials, progression, submission audit history, level verification hashes, scoring, and narrative content.

---

## 1. Database Paths & Environments

| Context | Path | Defined In |
|---|---|---|
| **Production (Container)** | `/var/game/db/game.db` | `game/lib/db.c` (default), bind-mounted from `./var/game/db` via `run.sh` |
| **Development (`-DDEV`)** | `/home/k1ra/game-server/var/game/db/game.db` | `game/lib/db.c` (`#ifdef DEV`) |
| **Setup & Import Scripts** | `./var/game/db/game.db` | `db-scripts/create-db.sh`, `db-scripts/import-*.py` (run from repo root via `./db.sh`) |

> **Security:** `/var/game/db` is enforced at `root:root` (`700`) and `game.db` at `root:root` (`600`) by `docker/init_state.sh` and `db-scripts/create-db.sh`, protecting the database and SQLite WAL companion files (`game.db-wal`, `game.db-shm`) from direct player access.

---

## 2. Entity-Relationship Diagram

```mermaid
erDiagram
    players ||--|| progress : "tracks state"
    players ||--o{ submissions : "logs attempts"
    levels ||--o| level_content : "has narrative & hint"

    players {
        TEXT username PK
        TEXT password
        INTEGER created_at
    }

    progress {
        TEXT username PK
        INTEGER level
        INTEGER completed
        INTEGER score
        INTEGER gaveup
        INTEGER last_updated
    }

    submissions {
        INTEGER submission_id PK
        TEXT username FK
        INTEGER level
        INTEGER gaveup
        INTEGER completed
        INTEGER time
    }

    levels {
        INTEGER level PK
        TEXT name
        TEXT hash
        INTEGER score
    }

    level_content {
        INTEGER level PK
        TEXT messages
        TEXT final_hint
    }
```

---

## 3. Table Schemas (`db-scripts/create-db.sh`)

All schemas are created with `PRAGMA foreign_keys = ON;`.

### `players`
Authoritative roster imported from `CSVs/players.csv`.

```sql
CREATE TABLE players (
    username TEXT PRIMARY KEY,
    password TEXT NOT NULL,
    created_at INTEGER
);
```
- `password` stores plaintext credentials intentionally so `addplayer` can provision and synchronize Linux passwords via `chpasswd`.

### `progress`
Authoritative per-player state (1:1 with `players`).

```sql
CREATE TABLE progress (
    username TEXT PRIMARY KEY NOT NULL,
    level INTEGER DEFAULT 0,
    completed INTEGER DEFAULT 0,
    score INTEGER DEFAULT 0,
    gaveup INTEGER DEFAULT 0,
    last_updated INTEGER,
    FOREIGN KEY(username) REFERENCES players(username)
);
```
- `level`: Active level index (`0`–`1` in the starter base template; incremented to `max_level + 1` upon solving the final level).
- `completed`: `0` while active, `1` once all levels are solved (`new_level > MAX(levels.level)`).
- `score`: Cumulative score earned across completed levels.
- `gaveup`: `1` if `giveup` was used on the current level (reset to `0` upon advancing via `check_and_advance` or admin `jumpplayer`/`resetplayer`).
- `last_updated`: Unix epoch seconds (`strftime('%s','now')`).

### `submissions`
Append-only audit history of level completions and give-up actions.

```sql
CREATE TABLE submissions (
    submission_id INTEGER PRIMARY KEY AUTOINCREMENT,
    username TEXT NOT NULL,
    level INTEGER NOT NULL,
    gaveup INTEGER NOT NULL DEFAULT 0
        CHECK(gaveup IN (0, 1)),
    completed INTEGER NOT NULL DEFAULT 0
        CHECK(completed IN (0, 1)),
    time INTEGER NOT NULL,
    FOREIGN KEY(username) REFERENCES players(username)
);
```
- Records both solve events (`completed = 1`, `gaveup = 0` or `1`) and give-up events (`gaveup = 1`, `completed = 0`).
- Read by `playermonitor` to compute per-level completion timestamps and elapsed minutes.

### `levels`
Level metadata, key verification hashes, and point values.

```sql
CREATE TABLE levels (
    level INTEGER PRIMARY KEY,
    name TEXT NOT NULL UNIQUE,
    hash TEXT NOT NULL,
    score INTEGER NOT NULL
);
```
- `hash`: 64-character lowercase hex SHA-256 digest of the level's solution key.
- `score`: Points awarded upon solving the level without giving up (configured in `CSVs/levels.csv`, e.g., `5` and `10` in the starter base levels).

### `level_content`
Level-specific story text and hints (separated from `levels` metadata).

```sql
CREATE TABLE level_content (
    level INTEGER PRIMARY KEY,
    messages TEXT,
    final_hint TEXT,
    FOREIGN KEY(level) REFERENCES levels(level)
);
```
- `messages`: Displayed by `load_level` when advancing after solving the level (`just_solved = 1`).
- `final_hint`: Displayed by `giveup` after recording `gaveup = 1`.

---

## 4. Key Architectural Decisions

1. **Database-Authoritative State:** Player home directories (`/home/<player>`) are disposable workspaces synced via `rsync --delete`; all progression lives in `progress`. Resetting or deleting a workspace never corrupts game state.
2. **Append-Only Submission Log:** `db_insert_submission()` always uses a plain `INSERT INTO submissions` (never `INSERT OR REPLACE`), preserving multiple attempts, give-ups, and post-jump completions.
3. **Dynamic Level Scaling:** `db_get_max_level()` queries `SELECT MAX(level) FROM levels` at runtime so new levels can be added via CSV import without changing binary source code.
4. **Decoupled Account Provisioning vs Progress:** `import-players.py` only populates `players`; `addplayer` reconciles Linux system accounts and initializes missing `progress` rows (`INSERT OR IGNORE`). `deleteplayer` removes Linux accounts (`userdel -r`) while preserving SQLite history.
5. **Fresh Schema Initialization:** `create-db.sh` creates the database only if the file does not already exist (`if [ ! -f "$DB" ]`) and sets permissions to `600` (`root:root`).

---

## 5. Connection Settings, Concurrency & Transactions

### SQLite Pragmas (`game/lib/db.c`)
Every C/C++ database utility opens SQLite through `db_open()`, which configures:

| Setting | Value | Purpose |
|---|---|---|
| `sqlite3_busy_timeout` | `5000 ms` (monitors also set `3000 ms`) | Waits for transient write locks instead of immediately failing with `SQLITE_BUSY` |
| `PRAGMA journal_mode` | `WAL` | Allows concurrent readers alongside a single writer |
| `PRAGMA synchronous` | `NORMAL` | Balances durability and write throughput under WAL |
| `PRAGMA foreign_keys` | `ON` | Enforces `progress`, `submissions`, and `level_content` foreign keys per connection |

### Transaction Boundaries
All state-mutating operations acquire an immediate write lock before reading state, preventing race conditions such as double-advancing a level:

- **`check_and_advance.c`:** `BEGIN IMMEDIATE` -> read `progress` -> verify `completed != 1` & `CRYPTO_memcmp` SHA-256 hash -> read `levels.score` & `MAX(level)` -> update `progress` -> insert `submissions` -> `COMMIT` (or `ROLLBACK`).
- **`giveup.c`:** `BEGIN IMMEDIATE` -> verify `completed != 1` -> read `levels.name` & `level_content.final_hint` -> `db_set_giveup()` -> `db_insert_submission()` -> `COMMIT`.
- **`resetplayer.c`:** `BEGIN IMMEDIATE` -> `DELETE FROM submissions WHERE username = ?` -> reset `progress` to `level=0, score=0, completed=0, gaveup=0` -> `COMMIT`.
- **`jumpplayer.c`:** `BEGIN IMMEDIATE` -> `UPDATE progress SET level=?, gaveup=0, completed=0` -> `COMMIT`.

---

## 6. Initialization & CSV Import Pipeline (`db.sh`)

`./db.sh` executes setup in strict foreign-key dependency order:

```text
1. sudo ./db-scripts/create-db.sh
2. sudo python3 ./db-scripts/import-levels.py ./CSVs/levels.csv
3. sudo python3 ./db-scripts/import-level-content.py ./CSVs/level-content.csv
4. sudo python3 ./db-scripts/import-players.py ./CSVs/players.csv
```

| Script | CSV Format (No Header) | Conflict / Duplicate Behavior |
|---|---|---|
| `import-levels.py` | `level,name,hash,score` | Rejects duplicate levels/names in CSV; upserts via `ON CONFLICT(level) DO UPDATE` |
| `import-level-content.py` | `level,messages,final_hint` | Rejects duplicate levels in CSV; upserts via `ON CONFLICT(level) DO UPDATE` |
| `import-players.py` | `username,password` | Rejects duplicate usernames in CSV; skips usernames already in `players` |

After `./db.sh` (and container startup via `./run.sh`), running `sudo /opt/game/bin/admin/addplayer` provisions Linux accounts and initializes `progress` rows for newly imported players.

---

## 7. C Database API (`game/lib/db.h` & `game/lib/db.c`)

| Function | Operation | Notes |
|---|---|---|
| `db_open()` / `db_close()` | Connection lifecycle | Configures busy timeout, WAL, synchronous mode, and foreign keys |
| `db_prepare()` / `db_step()` | Statement helpers | Wraps `sqlite3_prepare_v2()` and `sqlite3_step()` |
| `db_get_level()` | `SELECT level FROM progress WHERE username=?` | Returns `-1` on error/missing row (`0` is valid) |
| `db_get_level_name()` | `SELECT name FROM levels WHERE level=?` | Returns static 128-byte buffer (single-threaded CLI use) |
| `db_get_level_hash()` | `SELECT hash FROM levels WHERE level=?` | Returns static 128-byte buffer (single-threaded CLI use) |
| `db_get_level_score()` | `SELECT score FROM levels WHERE level=?` | Returns `-1` on missing/NULL/error |
| `db_update_progress()` | `UPDATE progress SET level=?, score=?, completed=?, gaveup=0, last_updated=...` | Requires `sqlite3_changes(db) == 1` |
| `db_set_giveup()` | `UPDATE progress SET gaveup=1, last_updated=...` | Requires `sqlite3_changes(db) == 1` |
| `db_insert_submission()` | `INSERT INTO submissions (username, level, gaveup, completed, time)` | Plain `INSERT` using `strftime('%s','now')` |
| `db_get_level_message()` | `SELECT messages FROM level_content WHERE level=?` | Returns static 1024-byte buffer |
| `db_get_final_hint()` | `SELECT final_hint FROM level_content WHERE level=?` | Returns static 1024-byte buffer |
| `db_get_max_level()` | `SELECT MAX(level) FROM levels` | Enables dynamic level counts |

