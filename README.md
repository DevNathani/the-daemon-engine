# The Daemon

**The Daemon** is a terminal-based Linux SSH wargame hosted by the **Application Club**, built around an **Odyssey** theme. Players connect via SSH, step into the journey of Odysseus returning from Troy to Ithaca, and advance through 14 filesystem-based trials by applying practical Linux skills to uncover hidden keys.

> **Note:** Detailed technical specifications, schemas, operational runbooks, and design notes belong in the `docs/` directory. This README provides a concise overview of each part of the system.

---

## Overview & Theme

- **Theme:** *The Odyssey* — 14 progressive levels (Levels `0`–`13`, from **Troy** to **Ithaca**).
- **Objective:** Teach Linux fundamentals—filesystem navigation, permissions, encoding/decoding, streams, environment inspection, and shell debugging—through hands-on exploration.
- **Core Game Loop:**
  ```text
  SSH login → explore workspace → find hidden key → unlock → advance level → reach Ithaca
  ```

---

## Architecture & Tech Stack

The game runs inside a **Fedora-based Docker container** exposing **OpenSSH** (`2222:22` by default):

- **Access & Shell (`OpenSSH` + `Bash`):** Each player receives an isolated Linux account (`game` group) with a customized interactive shell prompt (`theDaemon [user] [R<level>:<Name>] <dir> ->`), Odyssey prologue/animations, and resource limits.
- **Privileged Utilities (`C` + `SUID`):** Security-sensitive operations (key verification, level loading, progression updates, give-ups, and admin tools) are implemented as compiled C/C++ binaries under `/opt/game/bin/`.
- **Persistence (`SQLite`):** Game state, player accounts, level metadata, narrative content, and submission history are stored in `/var/game/db/game.db` with WAL mode, foreign-key enforcement, and `BEGIN IMMEDIATE` transactions.
- **Workspaces (`rsync`):** Authoritative root-owned level templates live in `/opt/game/levels/` and are synced into each player's private home directory (`/home/<player>`) on level load.

---

## Repository Structure

| Path | Purpose |
|---|---|
| `game/levels/` | Level templates (`level0`–`level13`) for the Odyssey challenges |
| `game/lib/` | Shared C database abstraction (`db.c`, `db.h`) |
| `game/bin/` | Production `player/`, `admin/`, and `utils/` binaries copied into the container |
| `game/assets/` | Terminal ASCII logos and presentation assets |
| `private/binaries/` | Development-compiled `player/`, `admin/`, and `utils/` binaries (`-DDEV`) |
| `private/scripts/` | Source code for `player/`, `admin/`, and `utils/` C/C++ utilities and scripts |
| `private/templates/` | Shell startup templates (`bashrc`, `bash_profile`, `admin_bashrc`, `admin_bash_profile`) |
| `db-scripts/` & `db.sh` | SQLite schema creation and CSV import scripts |
| `CSVs/` | Level definitions, level narrative/hint content, and player rosters |
| `docker/` | `Dockerfile`, PAM/limits config (`90-daemon.conf`), sudoers, and container init scripts |
| `testing-scripts/` | Simulation and SSH load/behavior test scripts |
| `var/game/` | Persistent runtime volume directory (`db/`, `logs/`) |
| `run.sh` | Builds the `game-server:theDaemon` image and launches the container |

---

## Gameplay & Commands

### Progression & Scoring
- Players explore their home directory to locate each island's hidden key and submit it via `unlock`.
- Submitted keys are SHA-256 hashed (`OpenSSL`) and verified in constant time (`CRYPTO_memcmp`) against the database.
- Each level awards its configured database score (`levels.score`) upon completion; using `giveup` reveals the final hint and sets the level reward to `0` points.

### Player Commands
| Command | Description |
|---|---|
| `unlock` | Submit the key for the current level and advance on success |
| `giveup` | Reveal the final hint for the current level (awards `0` points) |
| `reload` | Reset the current level workspace from its template |
| `instructions` | Display game rules and available commands |

*(Additional level-specific binaries such as `harbour_keeper`, `ithaca_watch`, `odyssey_cutscene`, and `odyssey_tty_cutscene` support in-game encounters and completion sequences.)*

### Admin & Utility Commands
| Scope | Commands |
|---|---|
| **Admin** | `addplayer`, `deleteplayer`, `resetplayer`, `jumpplayer`, `leaderboard`, `levelmonitor`, `playermonitor`, `sshmonitor`, `cpu_guard`, `killplayer.sh` |
| **Utils** | `get_level`, `get_level_name` |

---

## Database Overview

The redesigned Mark II SQLite schema uses five relational tables:

- **`players`** — Player credentials and account creation timestamps.
- **`progress`** — Authoritative per-player state (`level`, `completed`, `score`, `gaveup`, `last_updated`).
- **`submissions`** — Append-only audit log of level completions and give-up events.
- **`levels`** — Level numbers, Odyssey level names, SHA-256 key hashes, and point values.
- **`level_content`** — Level-specific narrative messages and final hints.

---

## Security Model

- **Player Isolation:** Dedicated Linux accounts with `chmod 700` home directories; level templates and binaries are root-owned.
- **Least Privilege:** SUID C binaries validate real UIDs, sanitize inputs, and use prepared SQL statements; restricted `sudoers` rules govern administrative actions.
- **Hardening:** SSH root login and port/X11 forwarding are disabled, `nc`/`ncat`/`socat` and `python3` are restricted/removed inside the player container, and shell `ulimit` / `TMOUT` policies bound interactive sessions.
- **Server-Authoritative State:** Player progress lives in SQLite rather than the mutable home directory, so resetting a workspace never corrupts progression.

---

## Prerequisites

Install the required host packages before building or running the game:

- **Container Runtime:** `docker` (to build and run the `game-server:theDaemon` container)
- **Compilers & Packing:** `gcc`, `g++`, `upx` (for compiling and packing the C/C++ player, admin, and utility binaries)
- **Database & Imports:** `sqlite3`, `python3` (for database initialization and CSV import scripts via `db.sh`)
- **Build Libraries (Development Headers):** `sqlite` dev headers (`sqlite-devel` / `libsqlite3-dev`) and `openssl` dev headers (`openssl-devel` / `libssl-dev`) for linking `-lsqlite3` and `-lcrypto`
- **Testing & Access:** `openssh-clients` (`ssh`), `sshpass` (for SSH connections and `testing-scripts/sim-ssh-test.sh`)

Example installation on **Fedora**:
```bash
sudo dnf install docker gcc gcc-c++ upx sqlite sqlite-devel openssl-devel python3 openssh-clients sshpass
```

---

## Quick Setup & Run

1. **Initialize the database** (creates the SQLite DB and imports `levels`, `level-content`, and `players` from `CSVs/`):
   ```bash
   ./db.sh
   ```
2. **Build and start the container** (builds `game-server:theDaemon`, mounts `var/game` to `/var/game`, and maps SSH to port `2222`):
   ```bash
   ./run.sh
   ```

---

## Compiling Binaries

Development binaries output to `private/binaries/` (using `-DDEV` for database-backed tools to target the local dev DB path in `game/lib/db.c`), while production binaries output to `game/bin/` (targeting `/var/game/db/game.db`).

### 1. Player Scripts

**Development (`private/binaries/player/`):**
```bash
mkdir -p private/binaries/player && \
gcc -Wall -Wextra -g -DDEV -Igame/lib private/scripts/player/check_and_advance.c game/lib/db.c -o private/binaries/player/check_and_advance -lsqlite3 -lcrypto && \
gcc -Wall -Wextra -g -DDEV -Igame/lib private/scripts/player/load_level.c game/lib/db.c -o private/binaries/player/load_level -lsqlite3 && \
gcc -Wall -Wextra -g -DDEV -Igame/lib private/scripts/player/giveup.c game/lib/db.c -o private/binaries/player/giveup -lsqlite3 && \
gcc -Wall -Wextra -g -DDEV -Igame/lib private/scripts/player/game_complete.c game/lib/db.c -o private/binaries/player/game_complete -lsqlite3 && \
gcc -Wall -Wextra -g private/scripts/player/unlock.c -o private/binaries/player/unlock && \
gcc -Wall -Wextra -g private/scripts/player/reload_level.c -o private/binaries/player/reload && \
gcc -Wall -Wextra -g private/scripts/player/instructions.c -o private/binaries/player/instructions && \
gcc -Wall -Wextra -g private/scripts/player/harbour_keeper.c -o private/binaries/player/harbour_keeper
```

**Production (`game/bin/player/`):**
```bash
mkdir -p game/bin/player && \
gcc -Wall -Wextra -Igame/lib private/scripts/player/check_and_advance.c game/lib/db.c -o game/bin/player/check_and_advance -lsqlite3 -lcrypto && \
gcc -Wall -Wextra -Igame/lib private/scripts/player/load_level.c game/lib/db.c -o game/bin/player/load_level -lsqlite3 && \
gcc -Wall -Wextra -Igame/lib private/scripts/player/giveup.c game/lib/db.c -o game/bin/player/giveup -lsqlite3 && \
gcc -Wall -Wextra -Igame/lib private/scripts/player/game_complete.c game/lib/db.c -o game/bin/player/game_complete -lsqlite3 && \
gcc -Wall -Wextra private/scripts/player/unlock.c -o game/bin/player/unlock && \
gcc -Wall -Wextra private/scripts/player/reload_level.c -o game/bin/player/reload && \
gcc -Wall -Wextra private/scripts/player/instructions.c -o game/bin/player/instructions && \
gcc -Wall -Wextra private/scripts/player/harbour_keeper.c -o game/bin/player/harbour_keeper
```

### 2. Admin Scripts

**Development (`private/binaries/admin/`):**
```bash
mkdir -p private/binaries/admin && \
gcc -std=c11 -g -O0 -Wall -Wextra -Wpedantic -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L private/scripts/admin/cpu_guard.c -o private/binaries/admin/cpu_guard && \
gcc -std=c11 -g -O0 -Wall -Wextra -Wpedantic -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L private/scripts/admin/deleteplayer.c -o private/binaries/admin/deleteplayer && \
gcc -std=c11 -g -O0 -Wall -Wextra -Wpedantic -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L -DDEV -Igame/lib private/scripts/admin/resetplayer.c game/lib/db.c -o private/binaries/admin/resetplayer -lsqlite3 && \
gcc -std=c11 -g -O0 -Wall -Wextra -Wpedantic -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L -DDEV -Igame/lib private/scripts/admin/jumpplayer.c game/lib/db.c -o private/binaries/admin/jumpplayer -lsqlite3 && \
gcc -std=c11 -g -O0 -Wall -Wextra -Wpedantic -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L -DDEV -Igame/lib private/scripts/admin/playermonitor.c game/lib/db.c -o private/binaries/admin/playermonitor -lsqlite3 && \
gcc -std=c11 -g -O0 -Wall -Wextra -Wpedantic -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L -DDEV -Igame/lib private/scripts/admin/leaderboard.c game/lib/db.c -o private/binaries/admin/leaderboard -lsqlite3 && \
gcc -std=c11 -g -O0 -Wall -Wextra -Wpedantic -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L -DDEV -Igame/lib private/scripts/admin/levelmonitor.c game/lib/db.c -o private/binaries/admin/levelmonitor -lsqlite3 && \
gcc -std=c11 -g -O0 -Wall -Wextra -Wpedantic -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L -DDEV -Igame/lib private/scripts/admin/addplayer.c game/lib/db.c -o private/binaries/admin/addplayer -lsqlite3 && \
g++ -std=c++17 -g -O0 -Wall -Wextra -Wpedantic private/scripts/admin/sshmonitor.cpp -o private/binaries/admin/sshmonitor
```

**Production (`game/bin/admin/`):**
```bash
mkdir -p game/bin/admin && \
gcc -std=c11 -O2 -Wall -Wextra -Wpedantic -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L -D_FORTIFY_SOURCE=2 -fstack-protector-strong private/scripts/admin/cpu_guard.c -o game/bin/admin/cpu_guard && \
gcc -std=c11 -O2 -Wall -Wextra -Wpedantic -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L -D_FORTIFY_SOURCE=2 -fstack-protector-strong private/scripts/admin/deleteplayer.c -o game/bin/admin/deleteplayer && \
gcc -std=c11 -O2 -Wall -Wextra -Wpedantic -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L -D_FORTIFY_SOURCE=2 -fstack-protector-strong -Igame/lib private/scripts/admin/resetplayer.c game/lib/db.c -o game/bin/admin/resetplayer -lsqlite3 && \
gcc -std=c11 -O2 -Wall -Wextra -Wpedantic -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L -D_FORTIFY_SOURCE=2 -fstack-protector-strong -Igame/lib private/scripts/admin/jumpplayer.c game/lib/db.c -o game/bin/admin/jumpplayer -lsqlite3 && \
gcc -std=c11 -O2 -Wall -Wextra -Wpedantic -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L -D_FORTIFY_SOURCE=2 -fstack-protector-strong -Igame/lib private/scripts/admin/playermonitor.c game/lib/db.c -o game/bin/admin/playermonitor -lsqlite3 && \
gcc -std=c11 -O2 -Wall -Wextra -Wpedantic -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L -D_FORTIFY_SOURCE=2 -fstack-protector-strong -Igame/lib private/scripts/admin/leaderboard.c game/lib/db.c -o game/bin/admin/leaderboard -lsqlite3 && \
gcc -std=c11 -O2 -Wall -Wextra -Wpedantic -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L -D_FORTIFY_SOURCE=2 -fstack-protector-strong -Igame/lib private/scripts/admin/levelmonitor.c game/lib/db.c -o game/bin/admin/levelmonitor -lsqlite3 && \
gcc -std=c11 -O2 -Wall -Wextra -Wpedantic -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L -D_FORTIFY_SOURCE=2 -fstack-protector-strong -Igame/lib private/scripts/admin/addplayer.c game/lib/db.c -o game/bin/admin/addplayer -lsqlite3 && \
g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic private/scripts/admin/sshmonitor.cpp -o game/bin/admin/sshmonitor
```

### 3. Utils Scripts

**Development (`private/binaries/utils/`):**
```bash
mkdir -p private/binaries/utils && \
gcc -Wall -Wextra -g -DDEV -Igame/lib private/scripts/utils/get_level.c game/lib/db.c -o private/binaries/utils/get_level -lsqlite3 && \
gcc -Wall -Wextra -g -DDEV -Igame/lib private/scripts/utils/get_level_name.c game/lib/db.c -o private/binaries/utils/get_level_name -lsqlite3
```

**Production (`game/bin/utils/`):**
```bash
mkdir -p game/bin/utils && \
gcc -Wall -Wextra -Igame/lib private/scripts/utils/get_level.c game/lib/db.c -o game/bin/utils/get_level -lsqlite3 && \
gcc -Wall -Wextra -Igame/lib private/scripts/utils/get_level_name.c game/lib/db.c -o game/bin/utils/get_level_name -lsqlite3
```

---

## Detailed Documentation

For deep-dive documentation on architecture, database internals, commands, security threat modeling, and operations, see the **`docs/`** directory:

- [Repository Structure](docs/repository.md)
- [Container & Runtime Permissions](docs/permissions.md)
- [Database Design](docs/database.md)
- [Player Interaction & Architecture Flow](docs/architecture-flow.md)
- [Player Scripts Reference](docs/player-scripts.md)
- [Admin Scripts Reference](docs/admin-scripts.md)
- [Utils Scripts & Database Library Reference](docs/utils-scripts.md)
