
#!/usr/bin/env python3

import csv
import sqlite3
import sys
from pathlib import Path
import time

DB = Path("./var/game/db/game.db")


def import_players(csv_path):
    if not DB.exists():
        raise FileNotFoundError(f"Database not found: {DB}")

    created = 0
    skipped = 0
    players = []

    # Read and validate CSV
    with open(csv_path, "r", encoding="utf-8-sig", newline="") as file:
        reader = csv.reader(file, strict=True)

        for row_number, row in enumerate(reader, start=1):
            if not row or all(not field.strip() for field in row):
                continue

            if len(row) != 2:
                raise ValueError(
                    f"Row {row_number}: expected 2 columns, got {len(row)}"
                )

            username, password = (field.strip() for field in row)

            if not username or not password:
                raise ValueError(
                    f"Row {row_number}: username or password is empty"
                )

            players.append((username, password))

    if not players:
        raise ValueError("No valid player records found in CSV")

    # Reject duplicate usernames within the CSV itself
    usernames = [username for username, _ in players]

    if len(usernames) != len(set(usernames)):
        raise ValueError("Duplicate usernames found in CSV")

    print("[+] Importing players...\n")

    # Import inside a single transaction
    with sqlite3.connect(DB, timeout=5) as conn:
        conn.execute("PRAGMA foreign_keys = ON")

        timestamp = int(time.time())

        for username, password in players:
            cursor = conn.execute(
                "SELECT 1 FROM players WHERE username = ?",
                (username,)
            )

            if cursor.fetchone():
                print(f"[=] Already exists: {username}")
                skipped += 1
                continue

            conn.execute(
                """
                INSERT INTO players (username, password, created_at)
                VALUES (?, ?, ?)
                """,
                (username, password, timestamp)
            )

            print(f"[+] Adding: {username}")
            created += 1

    print("\n=================================")
    print("SUMMARY")
    print("=================================")
    print(f"Created : {created}")
    print(f"Skipped : {skipped}")
    print("=================================")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        print("Usage: python3 import_players.py <players.csv>")
        sys.exit(1)

    try:
        import_players(sys.argv[1])

    except (ValueError, OSError, sqlite3.Error, csv.Error) as error:
        print(f"[ERROR] {error}")
        sys.exit(1)
