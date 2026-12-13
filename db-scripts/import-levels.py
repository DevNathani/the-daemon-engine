#!/usr/bin/env python3

import csv
import sqlite3
import sys
from pathlib import Path

DB = Path("./var/game/db/game.db")


def import_levels(csv_path):
    if not DB.exists():
        raise FileNotFoundError(f"Database not found: {DB}")

    levels = []

    # Read and validate CSV
    with open(csv_path, "r", encoding="utf-8-sig", newline="") as file:
        reader = csv.reader(file, strict=True)

        for row_number, row in enumerate(reader, start=1):
            if not row or all(not field.strip() for field in row):
                continue

            if len(row) != 4:
                raise ValueError(
                    f"Row {row_number}: expected 4 columns, got {len(row)}"
                )

            level, name, hash_value, score = (
                field.strip() for field in row
            )

            try:
                level = int(level)
            except ValueError:
                raise ValueError(
                    f"Row {row_number}: invalid level number '{level}'"
                )

            try:
                score = int(score)
            except ValueError:
                raise ValueError(
                    f"Row {row_number}: invalid score '{score}'"
                )

            if level < 0:
                raise ValueError(
                    f"Row {row_number}: level cannot be negative"
                )

            if score < 0:
                raise ValueError(
                    f"Row {row_number}: score cannot be negative"
                )

            if not name or not hash_value:
                raise ValueError(
                    f"Row {row_number}: name or hash is empty"
                )

            levels.append((level, name, hash_value, score))

    if not levels:
        raise ValueError("No valid level records found in CSV")

    # Reject duplicate level numbers
    level_numbers = [record[0] for record in levels]

    if len(level_numbers) != len(set(level_numbers)):
        raise ValueError("Duplicate level numbers found in CSV")

    # Reject duplicate names
    level_names = [record[1] for record in levels]

    if len(level_names) != len(set(level_names)):
        raise ValueError("Duplicate level names found in CSV")

    print("[+] Importing levels...\n")

    # Import inside a single transaction
    with sqlite3.connect(DB, timeout=5) as conn:
        conn.execute("PRAGMA foreign_keys = ON")

        for level, name, hash_value, score in levels:
            conn.execute(
                """
                INSERT INTO levels (level, name, hash, score)
                VALUES (?, ?, ?, ?)
                ON CONFLICT(level) DO UPDATE SET
                    name = excluded.name,
                    hash = excluded.hash,
                    score = excluded.score
                """,
                (level, name, hash_value, score)
            )

            print(f"[+] Level {level} → {name} | Score: {score}")

    print("\n=================================")
    print("SUMMARY")
    print("=================================")
    print(f"Imported : {len(levels)}")
    print("=================================")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        print("Usage: python3 import_levels.py <levels.csv>")
        sys.exit(1)

    try:
        import_levels(sys.argv[1])

    except (ValueError, OSError, sqlite3.Error, csv.Error) as error:
        print(f"[ERROR] {error}")
        sys.exit(1)
