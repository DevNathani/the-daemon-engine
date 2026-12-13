# The Daemon

**A containerized, multi-user Linux SSH wargame engine built for an event hosted by the Application Club.**

**The Daemon** places players inside a controlled Linux environment over SSH where they explore filesystem-based challenges, inspect system state, and apply practical Linux skills to uncover hidden keys. Beyond running the live club event, the codebase is architected as a reusable, theme-agnostic engine—decoupling level templates, narrative content, and ASCII assets from the underlying C/C++ runtime, security boundaries, and database layer.

> **Note:** Detailed technical specifications, schemas, operational runbooks, and sequence diagrams live in the [`docs/`](docs/) directory.

---

## Event Context & Engineering Highlights

Designed and built to host a live competitive Linux/systems challenge for the **Application Club**, **The Daemon** solves the core operational challenges of running an interactive multi-player SSH game on a single host:

- **Multi-Player Isolation & Container Hardening:** Runs inside a Fedora-based Docker container (`--cpus=3`, `--memory=6g`, `--pids-limit=9000`) exposing OpenSSH (`2222:22`). Enforces single-session limits per player via PAM (`maxlogins 1`), disables root login and port/X11 forwarding, restricts network/escape tooling (`nc`, `ncat`, `socat`, `python3`), and isolates each account in `chmod 700` home directories.
- **SUID Privilege Separation in C:** Security-critical actions (key verification, level provisioning, progression updates, and hint/give-up handling) execute through root-owned `4711` SUID C binaries that validate real caller UIDs (`getpwuid(getuid())`), sanitize inputs, and isolate workspace syncing (`rsync`) from player-writable paths.
- **Cryptographic Key Verification & Atomic State:** Level keys are stored as SHA-256 digests (`OpenSSL`) and checked in constant time (`CRYPTO_memcmp`). Player state resides in a server-authoritative 5-table SQLite database (`WAL` mode, foreign keys enabled, `BEGIN IMMEDIATE` transactions, `5000 ms` busy timeout) so workspace resets never corrupt scores or audit logs.
- **Real-Time Abuse Prevention & Event Telemetry (`C11` / `C++17`):** Includes custom administrative tooling for live event operations—`cpu_guard` (a C11 process monitor using `pidfd_open`/`pidfd_send_signal` to enforce CPU thresholds on player processes), `sshmonitor` (a C++17 session monitor/enforcer), live `leaderboard`, `levelmonitor`, `playermonitor`, and player lifecycle utilities.
- **Reusable, Data-Driven Campaign Engine:** Ships with a 2-level starter campaign (`level0` **Entry** and `level1` **Vault**) to validate the full progression loop (`unlock`, `giveup`, `reload`, and `game_complete`), while allowing new club events to be configured purely through CSVs (`CSVs/`), level directories (`game/levels/`), and terminal assets (`game/assets/`).

---

## Overview

- **Core Game Loop:**
  ```text
  SSH login → explore workspace → find hidden key → unlock → advance level → complete game
  ```
- **Skills Practiced:** Filesystem navigation, Linux permissions, encoding/decoding, standard streams, environment inspection, and shell debugging through hands-on exploration.
- **Starter Base Campaign:** Includes `level0` (**Entry**) and `level1` (**Vault**) as a verified baseline template for future themed Application Club events.

---

## Architecture & Tech Stack

The platform runs inside a **Fedora-based Docker container** exposing **OpenSSH** (`2222:22` by default):

- **Access & Shell (`OpenSSH` + `Bash`):** Each player receives a dedicated Linux account (`game` group) with a custom interactive prompt (`theDaemon [user] [L<level>:<Name>] <dir> ->`), club/game intro presentation, and shell session limits (`TMOUT` / `ulimit`).
- **Privileged Utilities (`C` + `C++17` + `SUID`):** Key verification, level loading, progression updates, give-ups, and live admin monitors are compiled binaries installed under `/opt/game/bin/`.
- **Persistence (`SQLite`):** Player accounts, level metadata, narrative content, progression, and append-only submission logs are persisted in `/var/game/db/game.db` (mounted via `var/game`).
- **Workspace Provisioning (`rsync`):** Authoritative root-owned level templates live in `/opt/game/levels/` and are synced into each player's private home directory (`/home/<player>`) on level load or `reload`.

---

## Repository Structure

| Path | Purpose |
|---|---|
| `game/levels/` | Level templates (`level0`, `level1`, ...) synced into player workspaces |
| `game/lib/` | Shared C database abstraction (`db.c`, `db.h`) |
| `game/bin/` | Production `player/`, `admin/`, and `utils/` binaries copied into the container |
| `game/assets/` | Terminal ASCII logos (including Application Club branding) and error/intro assets |
| `private/binaries/` | Development-compiled `player/`, `admin/`, and `utils/` binaries (`-DDEV`) |
| `private/scripts/` | Source code for `player/`, `admin/`, and `utils/` C/C++ utilities and scripts |
| `private/templates/` | Shell startup templates (`bashrc`, `bash_profile`, `admin_bashrc`, `admin_bash_profile`) |
| `db-scripts/` & `db.sh` | SQLite schema creation and CSV import scripts |
| `CSVs/` | Level definitions, level narrative/hint content, and player rosters |
| `docker/` | `Dockerfile`, PAM/limits config (`90-daemon.conf`), sudoers, and container init scripts (`init_state.sh`) |
| `testing-scripts/` | Automated SSH concurrency and session behavior test scripts (`sim-ssh-test.sh`) |
| `var/game/` | Persistent runtime volume directory (`db/`, `logs/`) |
| `run.sh` | Builds the `game-server:theDaemon` Docker image and launches the container |

---

## Gameplay & Commands

### Progression & Scoring
- Players explore their home workspace to locate each level's hidden key and submit it using `unlock`.
- Submitted keys are SHA-256 hashed (`OpenSSL`) and verified in constant time (`CRYPTO_memcmp`) against the SQLite database.
- Completing a level awards its configured database point value (`levels.score`); invoking `giveup` reveals the final hint and locks that level's score to `0` points.

### Player Commands
| Command | Description |
|---|---|
| `unlock` | Submit the key for the current level and advance on success |
| `giveup` | Reveal the final hint for the current level (awards `0` points) |
| `reload` | Reset the current level workspace from its authoritative template |
| `instructions` | Display game rules and available commands |

### Admin & Utility Commands
| Scope | Commands |
|---|---|
| **Admin** | `addplayer`, `deleteplayer`, `resetplayer`, `jumpplayer`, `leaderboard`, `levelmonitor`, `playermonitor`, `sshmonitor`, `cpu_guard`, `killplayer.sh` |
| **Utils** | `get_level`, `get_level_name` |

---

## Database Overview

The Mark II SQLite schema uses five relational tables:

- **`players`** — Player credentials and account creation timestamps.
- **`progress`** — Authoritative per-player state (`level`, `completed`, `score`, `gaveup`, `last_updated`).
- **`submissions`** — Append-only audit log of level completions and give-up events.
- **`levels`** — Level numbers, level names, SHA-256 key hashes, and point values.
- **`level_content`** — Level-specific narrative messages and final hints.

---

## Security Model

- **Player Isolation:** Dedicated Linux accounts with `chmod 700` home directories; level templates and engine binaries remain root-owned.
- **Least Privilege:** SUID C binaries verify caller real UIDs, sanitize arguments, and execute parameterized SQL queries; restricted `sudoers` rules govern administrative actions.
- **Container & SSH Hardening:** SSH root login and port/X11 forwarding are disabled, `nc`/`ncat`/`socat` and `python3` are restricted/removed inside the player container, PAM enforces `maxlogins 1` for players, and shell `ulimit` / `TMOUT` policies bound interactive sessions.
- **Server-Authoritative State:** Player progress is stored in `/var/game/db/game.db` rather than mutable player directories, ensuring workspace resets never tamper with or corrupt scores.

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

<details>
<summary><strong>1. Player Scripts (Development &amp; Production Build Commands)</strong></summary>

**Development (`private/binaries/player/`):**
```bash
mkdir -p private/binaries/player && \
gcc -Wall -Wextra -g -DDEV -Igame/lib private/scripts/player/check_and_advance.c game/lib/db.c -o private/binaries/player/check_and_advance -lsqlite3 -lcrypto && \
gcc -Wall -Wextra -g -DDEV -Igame/lib private/scripts/player/load_level.c game/lib/db.c -o private/binaries/player/load_level -lsqlite3 && \
gcc -Wall -Wextra -g -DDEV -Igame/lib private/scripts/player/giveup.c game/lib/db.c -o private/binaries/player/giveup -lsqlite3 && \
gcc -Wall -Wextra -g -DDEV -Igame/lib private/scripts/player/game_complete.c game/lib/db.c -o private/binaries/player/game_complete -lsqlite3 && \
gcc -Wall -Wextra -g private/scripts/player/unlock.c -o private/binaries/player/unlock && \
gcc -Wall -Wextra -g private/scripts/player/reload_level.c -o private/binaries/player/reload && \
gcc -Wall -Wextra -g private/scripts/player/instructions.c -o private/binaries/player/instructions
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
gcc -Wall -Wextra private/scripts/player/instructions.c -o game/bin/player/instructions
```

</details>

<details>
<summary><strong>2. Admin Scripts (Development &amp; Production Build Commands)</strong></summary>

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

</details>

<details>
<summary><strong>3. Utils Scripts (Development &amp; Production Build Commands)</strong></summary>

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

</details>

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
