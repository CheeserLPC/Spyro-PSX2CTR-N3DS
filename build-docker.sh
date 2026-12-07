#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
if ! command -v docker >/dev/null 2>&1; then
    echo "[ERROR] Docker was not found on PATH."
    echo "Install Docker from https://www.docker.com/products/docker-desktop/"
    exit 1
fi
echo "Building Docker toolchain image (first run only)..."
docker build -t spyro-psx2ctr-builder .
echo "Running Spyro (N3DS) build inside Docker..."
docker run --rm -v "$(pwd):/work" spyro-psx2ctr-builder --fetch-runner "$@"
