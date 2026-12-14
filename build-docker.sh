#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"

if ! command -v docker >/dev/null 2>&1; then
    echo "[ERROR] Docker was not found on PATH."
    echo "Install Docker from https://www.docker.com/products/docker-desktop/"
    exit 1
fi

if ! docker info >/dev/null 2>&1; then
    echo "[ERROR] Docker is installed, but the Docker daemon is not running."
    echo "Please start Docker Desktop (or the Docker service) and try again."
    exit 1
fi

mkdir -p discs

if [ "$#" -eq 0 ]; then
    shopt -s nullglob
    bins=(discs/*.bin discs/*.BIN discs/*.iso discs/*.ISO *.bin *.BIN *.iso *.ISO)
    shopt -u nullglob
    if [ "${#bins[@]}" -eq 0 ]; then
        echo "[ACTION NEEDED] No Spyro (.bin) disc file found!"
        echo ""
        echo "Put your Spyro the Dragon (USA, SCUS-94228) .bin file inside:"
        echo "  $(pwd)/discs/"
        echo ""
        echo "Then run ./build-docker.sh again."
        exit 1
    fi
fi

echo "[1/2] Preparing Docker builder (first run takes a few minutes)..."
docker build -t spyro-psx2ctr-builder .

echo "[2/2] Building Spyro for New 3DS..."
docker run --rm -v "$(pwd):/work" spyro-psx2ctr-builder --fetch-runner "$@"

echo ""
echo "============================================================"
echo "BUILD COMPLETE!"
echo "Copy everything inside: $(pwd)/build-3ds/sdmc/"
echo "to the root of your 3DS SD card, and copy your Spyro .bin"
echo "to: <SD_ROOT>/psx2ctr/spyro/disc1.bin"
echo "============================================================"
