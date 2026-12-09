#!/bin/sh
# Builds the Raspberry Pi box version (ARM64, tuned for the Pi 4) inside Docker.
set -e
cd "$(dirname "$0")/.."
docker run --rm --platform linux/arm64 -v "$PWD":/src -w /src debian:bookworm \
  sh -c "apt-get update -qq && apt-get install -y -qq gcc make libsdl2-dev >/dev/null && make clean && make MCPU=cortex-a72 pi"
echo
echo "Done: dist-pi/skiff"
