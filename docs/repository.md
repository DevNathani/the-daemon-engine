# Repository Structure

This document describes the layout of **The Daemon (`TheDaemon`)** repository, ignored/sensitive files, and how host files map into the Docker container.

For ownership, file modes, SUID bits, sudoers, SSH/PAM limits, and database/log permissions, see [Container & Runtime Permissions](permissions.md).

---

## 1. Repository Layout

```text
linux-game/
├── README.md                   # Concise project overview, prerequisites, setup, and compile commands
├── db.sh                       # End-to-end DB initialization & CSV import wrapper (requires sudo)
├── run.sh                      # Builds game-server:theDaemon image and launches the container
├── Passwords.txt               # Local credential notes (not copied into the player container)
├── .gitignore                  # Excludes runtime state (var/, var/game/), build objects, and level hash files
│
├── CSVs/                       # Authoritative seed data imported into SQLite
│   ├── levels.csv              # Level index, Odyssey name, SHA-256 key hash, and level score
│   ├── level-content.csv       # Level narrative messages and final give-up hints
│   └── players.csv             # Player roster (usernames & credentials)
│
├── db-scripts/                 # Host-side database schema and Python import utilities
│   ├── create-db.sh            # Creates ./var/game/db/game.db (5-table schema)
│   ├── import-levels.py        # Imports CSVs/levels.csv into levels table
│   ├── import-level-content.py # Imports CSVs/level-content.csv into level_content table
│   └── import-players.py       # Imports CSVs/players.csv into players and progress tables
│
├── docker/                     # Container build, hardening, and startup definitions
│   ├── Dockerfile              # Fedora base, packages, SSH config, SUID bits, symlinks, and shell hooks
│   ├── init_state.sh           # Container ENTRYPOINT: initializes /run/utmp, /var/game, and crond
│   ├── 90-daemon.conf          # PAM limits config (/etc/security/limits.d/90-daemon.conf)
│   ├── game_sudoers            # Sudoers policy for %game
│   ├── admin_sudoers           # Sudoers policy for %gameadmin
│   └── level13_session.sh      # Level 13 (Ithaca) user-space harbour watch/cron session helper
│
├── docs/                       # Detailed technical documentation
│   ├── repository.md
│   └── permissions.md
│   └── architecture-flow.md
│   └── admin-scripts.md
│   └── database.md
│   └── player-scripts.md
│   └── utils-scripts.md
│
├── game/                       # Runtime game assets copied into /opt/game inside the container
│   ├── assets/                 # ASCII art and terminal presentation files (club_logo.txt, game_logo.txt, error.txt)
│   ├── bin/                    # Production-compiled binaries copied to /opt/game/bin/
│   │   ├── admin/              # Admin binaries & scripts 
│   │   ├── player/             # Player binaries 
│   │   └── utils/              # Helper binaries
│   ├── levels/                 # Odyssey challenge templates
│   └── lib/                    # Shared C SQLite database layer (db.h, db.c)
│
├── private/                    # Host-only sources, dev binaries, and shell templates (NOT copied wholesale into container)
│   ├── binaries/               # Development-compiled binaries (-DDEV) for local testing
│   │   ├── admin/
│   │   ├── player/
│   │   └── utils/
│   ├── scripts/                # Authoritative C/C++ and shell sources
│   │   ├── admin/              # Admin tool sources (.c, .cpp, .h, .sh)
│   │   ├── player/             # Player command and cutscene sources (.c)
│   │   └── utils/              # Utility sources (.c)
│   └── templates/              # Bash startup files copied into container during Docker build
│       ├── bashrc              # Player interactive shell (/etc/game/.bashrc, sourced via /etc/bashrc for group game)
│       ├── bash_profile        # Player login template
│       ├── admin_bashrc        # Admin interactive shell (/home/admin/.bashrc)
│       └── admin_bash_profile  # Admin login profile (/home/admin/.bash_profile)
│
├── testing-scripts/            # Verification and load-testing helpers
│   └── sim-ssh-test.sh         # Simulates concurrent SSH player sessions against port 2222
│
└── var/                        # Git-ignored persistent runtime state bind-mounted into the container
    └── game/
        ├── db/                 # SQLite database directory (game.db, plus WAL/SHM files at runtime)
        └── logs/               # Runtime daemon and administrative audit logs
```

---

## 2. Version Control & Sensitive Files (`.gitignore`)

`.gitignore` prevents runtime state, credentials/hashes, and build artifacts from being tracked:

- **Runtime state:** `var`, `var/game/`, `var/game/*` (keeps `game.db` and operational logs out of Git).
- **Challenge secrets:** `**/hash` (prevents raw key/hash files inside level working trees from leaking via Git).
- **Build & local artifacts:** `*.o`, `*.pid`, `.vscode/`, `known_hosts`, `backups`, `.DB_STORE`, `THUMBS.db`.

---

## 3. Host-to-Container Mapping

### Build-Time (`docker/Dockerfile`)
Only runtime-needed assets are baked into the `game-server:theDaemon` image:

| Host Source | Container Destination | Purpose |
|---|---|---|
| `game/assets` | `/opt/game/assets` | ASCII logos and error presentation text |
| `game/bin` | `/opt/game/bin` | Compiled `player/`, `admin/`, and `utils/` binaries |
| `game/levels` | `/opt/game/levels` | Authoritative Odyssey level templates (`level0`–`level13`) |
| `private/templates/bashrc` | `/etc/game/.bashrc` | Interactive player shell config (hooked in `/etc/bashrc`) |
| `private/templates/admin_bashrc` | `/home/admin/.bashrc` | Admin interactive shell config and command aliases |
| `private/templates/admin_bash_profile` | `/home/admin/.bash_profile` | Admin login profile |
| `docker/level13_session.sh` | `/etc/game/level13_session.sh` | Level 13 (Ithaca) harbour watch/cron session helper |
| `docker/90-daemon.conf` | `/etc/security/limits.d/90-daemon.conf` | PAM login limit for `@game` |
| `docker/game_sudoers` | `/etc/sudoers.d/game` | Player `sudo` restriction |
| `docker/admin_sudoers` | `/etc/sudoers.d/admin` | Admin `sudo` rule |
| `docker/init_state.sh` | `/usr/local/bin/init_state.sh` | Container `ENTRYPOINT` initialization script |

> **Important:** `private/scripts/`, `private/binaries/`, `CSVs/`, `db-scripts/`, and `game/lib/` stay on the host and are **not** copied into `/opt/game/` inside the container.

### Run-Time (`run.sh`)
`run.sh` bind-mounts the host's persistent runtime directory into the container:

```bash
-v "$DIR/var/game:/var/game"
```

Because `var/game/` is bind-mounted from the host, database state and logs survive container rebuilds and restarts.

### Database Path Resolution (`game/lib/db.c`)
- **Production (`-DDEV` omitted):** `/var/game/db/game.db` (matches the container bind mount).
- **Development (`-DDEV` defined):** `/home/k1ra/game-server/var/game/db/game.db` (configured in `game/lib/db.c`; `db-scripts/` uses `./var/game/db/game.db` relative to the repository root).
