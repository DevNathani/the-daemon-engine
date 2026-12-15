# The Daemon

**A containerized, multi-user Linux SSH wargame engine built for _The Daemon_, hosted by the Application Club.**

This branch (`main` / `base-game`) contains the **reusable base game engine** along with **2 demo levels** (`level0` **Entry** and `level1` **Vault**). It separates the core C/C++ runtime, SUID privilege boundaries, container hardening, and SQLite state layer from level workspaces, CSV campaign data, and terminal branding—so new themed Linux challenges can be built directly on top of it.

> **Using or Collaborating on This Engine:** Want to use **The Daemon Engine** for your own club event, workshop, or themed Linux challenge, or collaborate on new themes, challenges, and engine improvements? Contributions, forks, issues, and pull requests are welcome—swap the demo levels, `CSVs/`, and `game/assets/` to build your own campaign, or check [`docs/`](docs/) to dive into the internals.

---

## Overview

- **Game Loop:** `SSH login` → `load_level` → explore `~` → find key → `unlock` → `check_and_advance` → next level / `game_complete`
- **Isolation & Security:** Fedora Docker container (`--cpus=3`, `--memory=6g`, `--pids-limit=9000`), OpenSSH (`2222:22`), PAM `maxlogins 1` for players, `chmod 700` home directories, `python3` removed, `nc`/`ncat`/`socat` disabled, `sudo` blocked for players, and `4711` SUID C binaries verifying caller UIDs and SHA-256 hashes (`OpenSSL` `CRYPTO_memcmp`).
- **Persistence & Ops:** Server-authoritative 5-table SQLite DB (`WAL` mode, `BEGIN IMMEDIATE`) bind-mounted from `var/game/db/game.db`, plus live admin tools (`cpu_guard`, `sshmonitor`, `leaderboard`, `levelmonitor`, `playermonitor`, and player lifecycle scripts).

### Demo Levels Included

| Level | Name | Points | Workspace | Demonstrates |
|---|---|---|---|---|
| `0` | **Entry** | `5` | `SCENE`, `notes/readme.txt` | Basic CLI navigation (`ls`, `cd`, `cat`) & `unlock` |
| `1` | **Vault** | `10` | `SCENE`, `vault/.secret_key.txt` | Hidden file inspection (`ls -la`), scoring & `game_complete` |

Sample demo players (`player1`, `player2`, `player3`) are seeded in [`CSVs/players.csv`](CSVs/players.csv).

---

## Linux System Requirements

To run **The Daemon** on a Linux host:

- **OS & Architecture:** Linux host (`x86_64` to use the precompiled binaries in `game/bin/` directly; other architectures must recompile from `private/scripts/`).
- **Privileges:** `sudo` / root access (required by `./db.sh` and `./run.sh` to set `root:root` `600` DB permissions and run Docker).
- **Resources & Network:** Free TCP port `2222` (mapped to container SSH port `22`), and sufficient host CPU/RAM for the container limits in `run.sh` (`--cpus=3`, `--memory=6g`).
- **Required Host Packages (Run):**
  - `docker` (with the Docker daemon running)
  - `sqlite3`
  - `python3`
  - `openssh-clients` (`ssh`)
- **Optional Packages (Recompiling C/C++ Binaries & Load Testing):**
  - `gcc`, `g++`
  - `sqlite-devel` / `libsqlite3-dev` (`-lsqlite3`)
  - `openssl-devel` / `libssl-dev` (`-lcrypto`)
  - `sshpass` (for `testing-scripts/sim-ssh-test.sh`)

```bash
# Fedora (runtime + build/test)
sudo dnf install docker sqlite python3 openssh-clients gcc gcc-c++ sqlite-devel openssl-devel sshpass

# Ubuntu / Debian (runtime + build/test)
sudo apt install docker.io sqlite3 python3 openssh-client gcc g++ libsqlite3-dev libssl-dev sshpass
```

---

## Quick Start

1. **Initialize the SQLite database** (creates `./var/game/db/game.db` and imports `CSVs/`):
   ```bash
   ./db.sh
   ```
2. **Build and launch the container** (builds `game-server:theDaemon`, mounts `./var/game`, exposes SSH on `2222`):
   ```bash
   ./run.sh
   ```
3. **Provision player Linux accounts** (inside the container, or via `ssh -p 2222 admin@127.0.0.1` using `addp`):
   ```bash
   /opt/game/bin/admin/addplayer
   ```
4. **Log in as a demo player:**
   ```bash
   ssh -p 2222 player1@127.0.0.1
   ```

---

## Customizing for Your Own Theme

To build a custom campaign on top of this base engine:

1. **Levels (`game/levels/level<N>/`):** Add level directories (`level0`, `level1`, ..., `levelN`), each with a `SCENE` briefing file and challenge files (`rsync -p` preserves permissions; `hash` files are excluded).
2. **Keys & Scores (`CSVs/levels.csv`):** Set `level,name,sha256_hash,score` (no header; generate hashes with `printf '%s' 'key' | sha256sum`).
3. **Messages & Hints (`CSVs/level-content.csv`):** Set `level,message,final_hint` (no header).
4. **Players & Branding:** Update `CSVs/players.csv` (`username,password`), ASCII banners in `game/assets/`, and (if changing event copy) `private/templates/bashrc`, `instructions.c`, and `game_complete.c`. Then re-run `./db.sh` and `./run.sh`.

---

## Commands at a Glance

- **Player:** `unlock` (submit key), `giveup` (show final hint, `0` pts), `reload` (reset workspace), `instructions` (rules & help)
- **Admin (`/opt/game/bin/admin/`):** `addplayer` (`addp`), `deleteplayer` (`delp`), `resetplayer` (`resp`), `jumpplayer` (`jump`), `leaderboard`, `levelmonitor` (`lvlmon`), `playermonitor` (`player-logs`), `sshmonitor` (`sshmon-monitor`, `sshmon-enforce`), `cpu_guard` (`guardCPU`), `killplayer.sh` (`killp`)
- **Utils (`/opt/game/bin/utils/`):** `get_level`, `get_level_name`

---

## Compiling from Source (Optional)

Precompiled production binaries live in `game/bin/`. Recompile into `private/binaries/` (`-DDEV`) or `game/bin/` (production) only if you modify C/C++ sources in `private/scripts/` or target a non-`x86_64` host:

<details>
<summary><strong>Build Commands (Player, Admin &amp; Utils)</strong></summary>

**Player (`game/bin/player/`):**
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

**Admin (`game/bin/admin/`):**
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

**Utils (`game/bin/utils/`):**
```bash
mkdir -p game/bin/utils && \
gcc -Wall -Wextra -Igame/lib private/scripts/utils/get_level.c game/lib/db.c -o game/bin/utils/get_level -lsqlite3 && \
gcc -Wall -Wextra -Igame/lib private/scripts/utils/get_level_name.c game/lib/db.c -o game/bin/utils/get_level_name -lsqlite3
```

*(Add `-g -DDEV` and output to `private/binaries/...` for local dev builds against the `DEV` `DB_PATH` in `game/lib/db.c`.)*

</details>

---

## Documentation

Full architecture, security model, database schema, and per-command references are in [`docs/`](docs/):

- [Repository Structure](docs/repository.md)
- [Container & Runtime Permissions](docs/permissions.md)
- [Database Design](docs/database.md)
- [Player Interaction & Architecture Flow](docs/architecture-flow.md)
- [Player Scripts Reference](docs/player-scripts.md)
- [Admin Scripts Reference](docs/admin-scripts.md)
- [Utils Scripts & Database Library Reference](docs/utils-scripts.md)
