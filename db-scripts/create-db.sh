
#!/bin/bash

# ---------------- DB INIT ----------------

DB="./var/game/db/game.db"

# Create database directory if it doesn't exist
mkdir -p "$(dirname "$DB")"

if [ ! -f "$DB" ]; then
    echo "[INIT] Creating database..."

    sqlite3 "$DB" <<EOF
    PRAGMA foreign_keys = ON;
    
CREATE TABLE players (
    username TEXT PRIMARY KEY,
    password TEXT NOT NULL,
    created_at INTEGER
);

CREATE TABLE progress (
    username TEXT PRIMARY KEY NOT NULL,
    level INTEGER DEFAULT 0,
    completed INTEGER DEFAULT 0,
    score INTEGER DEFAULT 0,
    gaveup INTEGER DEFAULT 0,
    last_updated INTEGER,
    FOREIGN KEY(username) REFERENCES players(username)
);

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

CREATE TABLE levels (
    level INTEGER PRIMARY KEY,
    name TEXT NOT NULL UNIQUE,
    hash TEXT NOT NULL,
    score INTEGER NOT NULL
);

CREATE TABLE level_content (
    level INTEGER PRIMARY KEY,
    messages TEXT,
    final_hint TEXT,
    FOREIGN KEY(level) REFERENCES levels(level)
);
EOF

    if [ $? -ne 0 ]; then
        echo "[ERROR] Database creation failed!"
        exit 1
    fi
fi

# Set database permissions
chown root:root "$DB"
chmod 600 "$DB"

echo "[SUCCESS] Database initialized successfully!"










