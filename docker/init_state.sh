#!/bin/bash
set -e

echo "[INIT] Starting game container..."

# ---------------- SSH LOGIN ACCOUNTING ----------------

echo "[INIT] Initializing SSH login accounting..."

# Ensure runtime directory exists
mkdir -p /run

# Ensure the utmp group exists
if ! getent group utmp >/dev/null; then
    echo "[ERROR] utmp group does not exist."
    exit 1
fi

# Create/reset active login accounting database
# Container startup occurs before sshd, so no active sessions exist.
install -o root -g utmp -m 0664 /dev/null /run/utmp

echo "[INIT] SSH login accounting initialized."

# ---------------- BASIC PERMISSIONS ----------------

chown root:root /home
chmod 711 /home

# ---------------- ROOT PATH ----------------

chown root:root /var
chmod 755 /var

# ---------------- GAME ROOT ----------------

chown root:root /var/game
chmod 755 /var/game

# ---------------- DATABASE ----------------

chown root:root /var/game/db
chmod 700 /var/game/db

chown root:root /var/game/db/game.db
chmod 600 /var/game/db/game.db

# ---------------- LOGS ----------------

mkdir -p /var/game/logs

chown root:root /var/game/logs
chmod 700 /var/game/logs

touch /var/game/logs/cpu_guard.log
touch /var/game/logs/sshmonitor.log
chown root:root /var/game/logs/cpu_guard.log
chmod 600 /var/game/logs/cpu_guard.log
chown root:root /var/game/logs/sshmonitor.log
chmod 600 /var/game/logs/sshmonitor.log


# ---------------- CRON DAEMON ----------------

echo "[INIT] Starting cron daemon..."

mkdir -p /var/spool/cron
chown root:root /var/spool/cron
chmod 700 /var/spool/cron
rm -f /run/crond.pid
/usr/sbin/crond -m off

echo "[INIT] Cron daemon started."

# ---------------- DONE ----------------

echo "[INIT] Database secured."
echo "[INIT] Logs directory secured."
echo "[INIT] Initialization complete."

exec "$@"
