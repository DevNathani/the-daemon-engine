# Container & Runtime Permissions

This document details all Linux users, groups, sudoers policies, SSH/PAM restrictions, filesystem ownership/modes, SUID binaries, level workspace sync rules, and database/log permissions inside the **`game-server:theDaemon`** container (configured across `docker/Dockerfile`, `docker/init_state.sh`, `docker/*_sudoers`, `docker/90-daemon.conf`, `db-scripts/create-db.sh`, and C/Bash utilities).

---

## 1. Users & Groups

| Entity | Type | Primary / Supplementary Groups | Provisioned By | Role & Access Scope |
|---|---|---|---|---|
| `root` | System User (`UID 0`) | `root` | Base Fedora image | Owns `/opt/game/*`, `/var/game/*`, `/etc/game/*`, SUID binaries, and system configs; SSH login disabled |
| `admin` | Admin User | `admin` (primary), `gameadmin` | `docker/Dockerfile` | Container operator account; owns `/opt/game/bin/admin`; granted passwordless `sudo` via `%gameadmin` |
| `<player>` | Player Users (`UID >= 1000`) | `<player>` (primary), `game` | `addplayer` (`private/scripts/admin/addplayer.c`) | Isolated SSH accounts; restricted to `/home/<player>` (`700`) and player-exposed `/usr/local/bin/*` commands |
| `game` | Group | — | `docker/Dockerfile` | Identifies player accounts for `/etc/bashrc` hook, PAM `maxlogins`, and sudo denial |
| `gameadmin` | Group | — | `docker/Dockerfile` | Identifies admin accounts for `sudoers` privileges |
| `utmp` | System Group | — | Base image / `docker/init_state.sh` | Group owner of `/run/utmp` (`0664`) for SSH session accounting |
| `wheel` | System Group | — | Base image / `docker/Dockerfile` | Allowed group for `/usr/bin/su` (`4750`) |

> `addplayer` explicitly refuses to modify any account with `UID < 1000`, and `killplayer.sh` refuses to terminate any account with `UID < 1000`.

---

## 2. Sudoers & System Binary Restrictions

### Sudoers (`/etc/sudoers.d/`)

| File | Host Source | Owner : Group | Mode | Policy |
|---|---|---|---|---|
| `/etc/sudoers.d/game` | `docker/game_sudoers` | `root:root` | `440` | `Defaults env_reset`, `secure_path="/usr/sbin:/usr/bin:/sbin:/bin"`, `%game ALL=(ALL) !ALL` (denies all `sudo` usage to players) |
| `/etc/sudoers.d/admin` | `docker/admin_sudoers` | `root:root` | `440` | `Defaults env_reset`, `secure_path="/usr/sbin:/usr/bin:/sbin:/bin"`, `%gameadmin ALL=(ALL) NOPASSWD: ALL` |

### Restricted System Binaries & Files (`docker/Dockerfile`)

| Path | Owner : Group | Mode | Reason |
|---|---|---|---|
| `/usr/bin/su` | `root:wheel` | `4750` | Prevents players (not in `wheel`) from invoking `su` |
| `/usr/bin/newgrp` | `root:root` | `750` | Restricts group switching by regular users |
| `/bin/login` | `root:root` | `700` | Blocks direct `/bin/login` execution by players |
| `/etc/profile` | `root:root` | `644` | Read-only system profile for non-root users |
| `/usr/bin/nc`, `/usr/bin/ncat`, `/usr/bin/socat` | `root:root` | `000` | Disables raw socket/network listener utilities |
| `python3` | — | Removed (`dnf remove -y python3`) | Prevents players from spinning up Python servers or scripts inside the container |

---

## 3. SSH, PAM & Shell Session Hardening

### OpenSSH (`/etc/ssh/sshd_config` in `docker/Dockerfile`)
- **Global restrictions:** `PermitRootLogin no`, `PasswordAuthentication yes`, `UsePAM yes`, `LoginGraceTime 30`, `AllowTcpForwarding no`, `X11Forwarding no`, `PermitTunnel no`, `MaxStartups 50:30:100`, `PrintLastLog no`.
- **Admin override (`Match User admin`):** `MaxSessions 10`, `AllowTcpForwarding yes`.

### PAM & Cron (`/etc/security/limits.d/` & `/etc/pam.d/crond`)
- `/etc/security/limits.d/90-daemon.conf` (`docker/90-daemon.conf`):
  ```text
  @game    -    maxlogins    1
  ```
  Restricts each player in group `game` to a single concurrent login session.
- `/etc/pam.d/crond`: `pam_loginuid.so` is commented out and `system-auth` is replaced with `pam_keyinit.so revoke` + `pam_permit.so` so container `crond` executes player cron jobs (such as Level 13 `harbour_keeper`) without failing under `maxlogins=1`.

### Shell Startup & Resource Limits
- `/etc/game/.bashrc` (`root:root`, `444`): Installed from `private/templates/bashrc` and sourced by `/etc/bashrc` when `$- == *i*` and `id -nG "$USER"` includes `game`.
- **Player soft & hard `ulimit`s (`private/templates/bashrc`):**
  - `-u 25` (max processes)
  - `-f 20480` (10 MiB max file size)
  - `-v 524288` (512 MiB virtual memory)
  - `-s 8192` (8 MiB stack size)
  - `-c 0` (core dumps disabled)
  - `-n 1024` (max open file descriptors)
- **Player login template (`private/templates/bash_profile`):** Sets `TMOUT=900` (`readonly`, `export`) and `ulimit`s (`-u 25`, `-f 20480`, `-v 524288`, `-c 0`). *(Note: `Dockerfile` hooks `/etc/game/.bashrc` via `/etc/bashrc` directly.)*
- **Admin shell files:** `/home/admin/.bashrc` and `/home/admin/.bash_profile` (`admin:admin`, `644`).

---

## 4. Home Directories (`/home`)

| Path | Owner : Group | Mode | Enforced By | Notes |
|---|---|---|---|---|
| `/home` | `root:root` | `711` | `docker/init_state.sh` | Traverse-only for non-root users; blocks `ls /home` player enumeration |
| `/home/<player>` | `<player>:<player>` | `700` | `addplayer.c`, `load_level.c` | Private player workspace; verified via `lstat()`/`S_ISDIR()` before `chown`/`chmod` |
| `/home/admin` | `admin:admin` | `700` (default `useradd -m`) | `docker/Dockerfile` | Admin home directory; `.bashrc` and `.bash_profile` are `admin:admin` (`644`) |

---

## 5. Game Binaries, Assets & Symlinks (`/opt/game` & `/usr/local/bin`)

### Directories & Assets

| Path | Owner : Group | Mode | Notes |
|---|---|---|---|
| `/opt/game/assets/*` | `root:root` | `444` | Read-only presentation assets (`club_logo.txt`, `game_logo.txt`, `error.txt`) |
| `/opt/game/bin` | `root:root` | `711` | Traverse-only; prevents directory listing |
| `/opt/game/bin/admin` | `admin:admin` | `700` | Admin-only directory; inaccessible to players |
| `/opt/game/bin/admin/*` | `admin:admin` | `755` / `700` (inherited from `COPY` + `chown -R`) | Executed by `admin` using `sudo` (`admin_bashrc` aliases) |
| `/etc/game/level13_session.sh` | `root:root` | `755` | Level 13 user-space session/watcher helper |

### Player Binaries (`/opt/game/bin/player/`)

| Binary | Owner : Group | Mode | Privilege & Purpose |
|---|---|---|---|
| `check_and_advance` | `root:root` | `4711` (SUID) | Validates real UID (`getuid()`/`getpwuid()`), checks SHA-256 key hash in DB, updates progress/submissions |
| `giveup` | `root:root` | `4711` (SUID) | Validates real UID, records `gaveup=1` in DB, reveals final hint |
| `load_level` | `root:root` | `4711` (SUID) | Validates real UID, reads level from DB, `rsync`s `/opt/game/levels/levelX/` into `/home/<user>`, resets ownership/mode |
| `unlock` | `root:root` | `111` | Execute-only wrapper invoking `check_and_advance` and `load_level` |
| `reload` | `root:root` | `111` | Execute-only wrapper invoking `load_level` |
| `game_complete` | `root:root` | `111` | Execute-only completion screen binary |
| `odyssey_cutscene` | `root:root` | `111` | Execute-only ASCII cutscene binary |
| `odyssey_tty_cutscene` | `root:root` | `111` | Execute-only TTY ASCII cutscene binary |
| `harbour_keeper` | `root:root` | `711` | Level 13 keeper binary; creates `tide_ledger.txt` with mode `0644` (`O_CREAT \| O_EXCL \| O_NOFOLLOW`) |
| `ithaca_watch` | `root:root` | `711` | Level 13 background watcher binary |
| `instructions` | `root:root` | `755` (default `COPY`) | Displays game rules and command usage |

### Utility Binaries (`/opt/game/bin/utils/`)

| Binary | Owner : Group | Mode | Privilege & Purpose |
|---|---|---|---|
| `get_level` | `root:root` | `4711` (SUID) | Resolves real UID via `getuid()` and reads current level from SQLite DB |
| `get_level_name` | `root:root` | `4711` (SUID) | Resolves player username and reads level name from SQLite DB |

### Exposed Command Symlinks

| Symlink | Target |
|---|---|
| `/usr/local/bin/unlock` | `/opt/game/bin/player/unlock` |
| `/usr/local/bin/reload` | `/opt/game/bin/player/reload` |
| `/usr/local/bin/giveup` | `/opt/game/bin/player/giveup` |
| `/usr/local/bin/instructions` | `/opt/game/bin/player/instructions` |
| `/usr/local/bin/ithaca_watch` | `/opt/game/bin/player/ithaca_watch` |
| `/usr/bin/harbour_keeper` | `/opt/game/bin/player/harbour_keeper` |

---

## 6. Levels & Player Workspaces (`/opt/game/levels`)

- **Authoritative templates:** `/opt/game/levels` (and all contents) are `root:root` (`chown -R root:root /opt/game/levels` in `docker/Dockerfile`). Players have no write access to templates.
- **Sync behavior (`private/scripts/player/load_level.c`):**
  1. Verifies `/opt/game/levels/level<N>/` via `lstat()` and `S_ISDIR()`.
  2. Syncs template to `/home/<user>` using `/usr/bin/rsync -rlptD --delete --no-links --exclude=hash`, preserving file permissions (`-p`) while blocking symlinks (`--no-links`) and excluding any `hash` file.
  3. Runs `/usr/bin/chown -R -- <user>:<user> /home/<user>`.
  4. Enforces `chmod 0700 /home/<user>`.
- **Intentional per-file challenge permissions inside `game/levels/` (preserved by `rsync -p`):**
  - **Mode `000` (permission puzzle files):** `level2/settlement/grain_record.txt`, `level2/watch_post/guard_record.txt`
  - **Mode `755` (executable challenge artifacts):** `level2/raiders_camp/inspect_spoils`, `level5/mechanisms/harbour_device`, `level6` pig executables (`lazy-pig`, `circes_room/*-pig`, `dining_hall/*-pig`, `yard/*-pig`), `level9` (`faint_song`, `front_bow/.locked_box`, `lower_deck/cargo_room/.locked_box`), `level10` (`narrow_passage/strait_watcher`, `scylla_cliffs/upper_crag/forge_seal`, `ship_deck/watcher_alcove/the_silver_hair_guy`), and `level13` (`royal_harbour/argos`, `royal_harbour/watch_post/harbour_seal`).
  - **All other level files & directories:** Standard `644` (files) and `755` (directories), owned by `<user>:<user>` once copied into `/home/<user>`.

---

## 7. Database, Logs & Runtime State (`/var/game`, `/run`, `/var/spool`)

`docker/init_state.sh` runs as `root` on every container start and enforces these permissions before `sshd` starts:

| Path | Owner : Group | Mode | Enforced By | Notes |
|---|---|---|---|---|
| `/var` | `root:root` | `755` | `docker/init_state.sh` | Standard traversal |
| `/var/game` | `root:root` | `755` | `docker/init_state.sh` | Mount point for `./var/game` |
| `/var/game/db` | `root:root` | `700` | `docker/init_state.sh` | Blocks non-root access to `game.db` and SQLite `game.db-wal` / `game.db-shm` companion files |
| `/var/game/db/game.db` | `root:root` | `600` | `docker/init_state.sh`, `db-scripts/create-db.sh` | Only `root` (and SUID-root binaries) can read/write game state |
| `/var/game/logs` | `root:root` | `700` | `docker/init_state.sh`, `cpu_guard.c` | `killplayer.sh` also checks that `/var/game/logs` is a real directory and not a symlink |
| `/var/game/logs/cpu_guard.log` | `root:root` | `600` | `docker/init_state.sh`, `cpu_guard.c` | `cpu_guard` opens with `O_NOFOLLOW` and `fchmod(fd, 0600)` |
| `/var/game/logs/sshmonitor.log` | `root:root` | `600` | `docker/init_state.sh` | Root-only log for `sshmonitor` |
| `/var/game/logs/killplayer.log` | `root:root` | `600` | `killplayer.sh` | Verified non-symlink regular file; `chmod 600` enforced before write |
| `/run/utmp` | `root:utmp` | `0664` | `docker/init_state.sh` | Recreated at container boot for SSH login tracking |
| `/var/spool/cron` | `root:root` | `700` | `docker/init_state.sh` | Cron spool directory for `crond` |

### Host-Side Note on `var/game`
Because `./var/game` is bind-mounted into `/var/game`, `docker/init_state.sh`'s `chown root:root` affects the host directory as well (appearing as `root:root` under standard Docker or `nobody:nobody` under user-namespaced runtimes, with `755` on `var/game` and `700` on `db/` and `logs/`). Running `./db.sh` or inspecting `var/game/db/game.db` on the host therefore requires `sudo`, and `./db.sh` must be run before the first `./run.sh` so `/var/game/db/game.db` exists when `init_state.sh` runs `chown`/`chmod`.

