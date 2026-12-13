#!/bin/bash

set -e

echo " Starting The Daemon DB Setup"

# Create database
sudo ./db-scripts/create-db.sh
echo "[SUCCESS] Database created"

# Import levels first (parent table)
echo
echo "Importing levels..."
sudo python3 ./db-scripts/import-levels.py ./CSVs/levels.csv

# Import level content (depends on levels)
echo
echo "Importing level content..."
sudo python3 ./db-scripts/import-level-content.py ./CSVs/level-content.csv

# Import players
echo
echo "Importing players..."
sudo python3 ./db-scripts/import-players.py ./CSVs/players.csv

echo
echo " All imports completed successfully!"
