#!/bin/bash
set -e

DIR="$(cd "$(dirname "$0")" && pwd)"

# Build image
sudo docker build -t game-server:theDaemon -f "$DIR/docker/Dockerfile" "$DIR"

# Remove existing container (if any)
sudo docker rm -f game-server 2>/dev/null || true

# Start container
sudo docker run -d --name game-server -p 2222:22 -v "$DIR/var/game:/var/game" -v /etc/localtime:/etc/localtime:ro --cpus=3 --memory=6g --pids-limit=9000 --hostname=theDaemon game-server:theDaemon

# Enter container
sudo docker exec -it game-server bash