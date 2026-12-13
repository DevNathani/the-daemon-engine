
#!/usr/bin/env python3

import csv
import sqlite3
import sys
from pathlib import Path

DB = Path("./var/game/db/game.db")


def import_level_content(csv_path):
    if not DB.exists():
        raise FileNotFoundError(f"Database not found: {DB}")

    records = []

    # Read and validate CSV
    with open(csv_path, "r", encoding="utf-8-sig", newline="") as file:
        reader = csv.reader(file, strict=True)

        for row_number, row in enumerate(reader, start=1):
            if not row or all(not field.strip() for field in row):
                continue

            if len(row) != 3:
                raise ValueError(
                    f"Row {row_number}: expected 3 columns, got {len(row)}"
                )

            level, message, hint = row

            try:
                level = int(level.strip())
            except ValueError:
                raise ValueError(
                    f"Row {row_number}: invalid level '{level}'"
                )

            if level < 0:
                raise ValueError(f"Row {row_number}: negative level")

            records.append((level, message, hint))

    if not records:
        raise ValueError("No records found in CSV")

    levels = [record[0] for record in records]

    if len(levels) != len(set(levels)):
        raise ValueError("Duplicate level numbers found")

    # Import inside one transaction
    with sqlite3.connect(DB, timeout=5) as conn:
        conn.execute("PRAGMA foreign_keys = ON")

        for record in records:
            conn.execute(
                """
                INSERT INTO level_content
                    (level, messages, final_hint)
                VALUES (?, ?, ?)
                ON CONFLICT(level) DO UPDATE SET
                    messages = excluded.messages,
                    final_hint = excluded.final_hint
                """,
                record
            )

    print(f"[SUCCESS] Imported {len(records)} level content records.")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        print("Usage: python3 import_level_content.py <content.csv>")
        sys.exit(1)

    try:
        import_level_content(sys.argv[1])
    except (ValueError, OSError, sqlite3.Error) as error:
        print(f"[ERROR] {error}")
        sys.exit(1)
